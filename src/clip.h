// The Windows clipboard for Clipboard History: reading what was copied (a core::Item, plus the
// pixels of a picture), putting an item back, and PNG files through WIC. main.cpp and
// tests/clip_test.cpp use it; the rules it follows are in core.h. Needs COM initialized and
// user32, shell32, ole32 and windowscodecs.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <string>
#include <string_view>
#include <vector>

#include "core.h"

namespace clip {

using Microsoft::WRL::ComPtr;

inline std::wstring Wide(std::string_view s) {
  const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(len, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), len);
  return w;
}

inline std::string Utf8(std::wstring_view w) {
  const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(len, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), len, nullptr, nullptr);
  return s;
}

inline UINT HtmlFormat() {
  static const UINT f = RegisterClipboardFormatW(L"HTML Format");
  return f;
}
inline UINT RtfFormat() {
  static const UINT f = RegisterClipboardFormatW(L"Rich Text Format");
  return f;
}
inline UINT PngFormat() {
  static const UINT f = RegisterClipboardFormatW(L"PNG");
  return f;
}
inline UINT DropEffectFormat() {
  static const UINT f = RegisterClipboardFormatW(L"Preferred DropEffect");
  return f;
}
inline UINT HistoryFormat() {
  static const UINT f = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
  return f;
}

// OpenClipboard, tried for a moment: another app may have it open.
inline bool Open(HWND h) {
  for (int i = 0; i < 8; i++) {
    if (OpenClipboard(h)) return true;
    Sleep(15);
  }
  return false;
}

// The bytes of a format on the open clipboard; false when it isn't there or is over `max`.
inline bool Bytes(UINT fmt, size_t max, std::string& out) {
  HANDLE d = GetClipboardData(fmt);
  const size_t n = d ? GlobalSize(d) : 0;
  if (!n || n > max) return false;
  const void* p = GlobalLock(d);
  if (!p) return false;
  out.assign(static_cast<const char*>(p), n);
  GlobalUnlock(d);
  return true;
}

// Text formats end in a zero, and GlobalSize can round up past it.
inline void DropZeros(std::string& s) {
  const size_t z = s.find('\0');
  if (z != std::string::npos) s.resize(z);
}

// The exe ("chrome.exe") of the window that owns the clipboard, or of the window in front when
// no window does.
inline std::string OwnerExe() {
  HWND w = GetClipboardOwner();
  if (!w) w = GetForegroundWindow();
  DWORD pid = 0;
  if (!w || !GetWindowThreadProcessId(w, &pid) || !pid) return {};
  HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!p) return {};
  wchar_t path[1024];
  DWORD n = 1024;
  std::string exe;
  if (QueryFullProcessImageNameW(p, 0, path, &n)) {
    const std::wstring_view s(path, n);
    const size_t slash = s.find_last_of(L"\\/");
    exe = Utf8(s.substr(slash == std::wstring_view::npos ? 0 : slash + 1));
  }
  CloseHandle(p);
  return exe;
}

struct Capture {
  std::string skip;   // why nothing is recorded (see Read), or "" when `item` holds the copy
  core::Item item;    // kind, text, html, rtf, app, and a picture's w, h, sum
  core::Image image;  // a picture's pixels
};

// The content of the open clipboard: files, else text (with its HTML and RTF), else a picture.
inline std::string ReadContent(Capture& c, const core::Settings& cfg) {
  core::Item& it = c.item;
  if (IsClipboardFormatAvailable(CF_HDROP)) {
    HDROP d = static_cast<HDROP>(GetClipboardData(CF_HDROP));
    const UINT count = d ? DragQueryFileW(d, 0xFFFFFFFF, nullptr, 0) : 0;
    for (UINT i = 0; i < count; i++) {
      const UINT len = DragQueryFileW(d, i, nullptr, 0);
      std::wstring path(len + 1, L'\0');
      path.resize(DragQueryFileW(d, i, path.data(), len + 1));
      if (path.empty()) continue;
      if (!it.text.empty()) it.text += '\n';
      it.text += Utf8(path);
      if (it.text.size() > core::kMaxText) return "big";
    }
    if (!it.text.empty()) {
      it.kind = 'f';
      return "";
    }
  }
  if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
    HANDLE d = GetClipboardData(CF_UNICODETEXT);
    const size_t n = d ? GlobalSize(d) / sizeof(wchar_t) : 0;
    if (n > core::kMaxText) return "big";  // UTF-16 units: no UTF-8 under kMaxText has more
    if (const wchar_t* p = d ? static_cast<const wchar_t*>(GlobalLock(d)) : nullptr) {
      it.text = Utf8(std::wstring_view(p, wcsnlen(p, n)));
      GlobalUnlock(d);
    }
    if (it.text.size() > core::kMaxText) return "big";
    if (!core::Trim(it.text).empty()) {
      it.kind = 't';
      if (Bytes(HtmlFormat(), core::kMaxRich, it.html)) DropZeros(it.html);
      if (Bytes(RtfFormat(), core::kMaxRich, it.rtf)) DropZeros(it.rtf);
      return "";
    }
    it.text.clear();
  }
  const bool v5 = IsClipboardFormatAvailable(CF_DIBV5) != 0;
  if (v5 || IsClipboardFormatAvailable(CF_DIB)) {
    if (!cfg.images) return "images";
    HANDLE d = GetClipboardData(v5 ? CF_DIBV5 : CF_DIB);
    const size_t n = d ? GlobalSize(d) : 0;
    const uint8_t* p = d ? static_cast<const uint8_t*>(GlobalLock(d)) : nullptr;
    const bool ok = p && core::DibToImage(p, n, c.image);
    if (p) GlobalUnlock(d);
    if (!ok) return "picture";
    it.kind = 'i';
    it.w = c.image.w;
    it.h = c.image.h;
    it.sum = core::HashImage(c.image);
    return "";
  }
  return "empty";
}

// What is on the clipboard now, as an item to record. When nothing is, `skip` says why: app (an
// excluded app copied it), exclude / ignore / history (marked not to be recorded), busy (another
// app has the clipboard open), big (text over core::kMaxText), images (pictures are off),
// picture (a picture it can't read), empty (no files, text or picture).
inline Capture Read(HWND h, const core::Settings& cfg) {
  Capture c;
  c.item.app = OwnerExe();
  if (core::ExeExcluded(c.item.app, cfg.exclude)) {
    c.skip = "app";
    return c;
  }
  if (!Open(h)) {
    c.skip = "busy";
    return c;
  }
  std::vector<std::string> names;
  for (UINT f = EnumClipboardFormats(0); f; f = EnumClipboardFormats(f)) {
    if (f < 0xC000) continue;
    wchar_t name[256];
    const int len = GetClipboardFormatNameW(f, name, 256);
    if (len > 0) names.push_back(Utf8(std::wstring_view(name, (size_t)len)));
  }
  c.skip = core::SkipFormats(names);
  std::string flag;
  if (c.skip.empty() && IsClipboardFormatAvailable(HistoryFormat()) && Bytes(HistoryFormat(), 64, flag) &&
      core::HistoryRefused(reinterpret_cast<const uint8_t*>(flag.data()), flag.size()))
    c.skip = "history";
  if (c.skip.empty()) c.skip = ReadContent(c, cfg);
  CloseClipboard();
  return c;
}

// SetClipboardData with a copy of these bytes.
inline bool SetBytes(UINT fmt, const void* p, size_t n) {
  HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n ? n : 1);
  if (!g) return false;
  void* d = GlobalLock(g);
  if (!d) {
    GlobalFree(g);
    return false;
  }
  if (n) std::memcpy(d, p, n);
  GlobalUnlock(g);
  if (SetClipboardData(fmt, g)) return true;
  GlobalFree(g);
  return false;
}

inline bool SetText(std::string_view utf8) {
  const std::wstring w = Wide(utf8);
  return SetBytes(CF_UNICODETEXT, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
}

inline bool SetZeroEnded(UINT fmt, const std::string& s) { return SetBytes(fmt, s.c_str(), s.size() + 1); }

inline bool DecodePng(std::string_view png, core::Image& out);

// Puts an item on the clipboard. plain: text only (no HTML or RTF; files as their paths). png: a
// picture's PNG file, which also goes on as the "PNG" format (apps that read it keep the alpha).
inline bool Put(HWND h, const core::Item& it, bool plain, std::string_view png) {
  core::Image im;
  if (it.kind == 'i' && !DecodePng(png, im)) return false;
  if (!Open(h)) return false;
  bool ok = EmptyClipboard() != 0;
  if (ok && it.kind == 't') {
    ok = SetText(it.text);
    if (ok && !plain && !it.html.empty()) SetZeroEnded(HtmlFormat(), it.html);
    if (ok && !plain && !it.rtf.empty()) SetZeroEnded(RtfFormat(), it.rtf);
  } else if (ok && it.kind == 'f') {
    std::vector<std::wstring> paths;
    std::string text;
    for (const auto line : core::Lines(it.text)) {
      if (line.empty()) continue;
      paths.push_back(Wide(line));
      if (!text.empty()) text += "\r\n";
      text += line;
    }
    if (plain) {
      ok = SetText(text);
    } else {
      const std::string drop = core::DropFiles(paths);
      const DWORD copy = 1;  // DROPEFFECT_COPY: pasting copies the files, never moves them
      ok = SetBytes(CF_HDROP, drop.data(), drop.size());
      if (ok) SetBytes(DropEffectFormat(), &copy, sizeof copy);
    }
  } else if (ok && it.kind == 'i') {
    const std::string dib = core::ImageToDib(im);
    ok = !dib.empty() && SetBytes(CF_DIB, dib.data(), dib.size());
    if (ok) SetBytes(PngFormat(), png.data(), png.size());
  }
  CloseClipboard();
  return ok;
}

// ---------- PNG (WIC) ----------
inline IWICImagingFactory* Wic() {
  static IWICImagingFactory* f = [] {
    IWICImagingFactory* p = nullptr;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&p));
    return p;
  }();
  return f;
}

// The picture as a PNG file (RGB when it's opaque, else RGBA); empty if that fails.
inline std::string EncodePng(const core::Image& im) {
  IWICImagingFactory* f = Wic();
  if (!f || im.w <= 0 || im.h <= 0 || im.px.size() != (size_t)im.w * im.h * 4) return {};
  bool opaque = true;
  for (size_t i = 3; i < im.px.size() && opaque; i += 4) opaque = im.px[i] == 255;
  ComPtr<IWICBitmap> bmp;
  ComPtr<IStream> stream;
  ComPtr<IWICBitmapEncoder> enc;
  ComPtr<IWICBitmapFrameEncode> frame;
  if (FAILED(f->CreateBitmapFromMemory((UINT)im.w, (UINT)im.h, GUID_WICPixelFormat32bppBGRA, (UINT)im.w * 4,
                                       (UINT)im.px.size(), const_cast<BYTE*>(im.px.data()), &bmp)) ||
      FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) ||
      FAILED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) ||
      FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)) || FAILED(enc->CreateNewFrame(&frame, nullptr)) ||
      FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize((UINT)im.w, (UINT)im.h)))
    return {};
  WICPixelFormatGUID want = opaque ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA, fmt = want;
  if (FAILED(frame->SetPixelFormat(&fmt))) return {};
  ComPtr<IWICBitmapSource> src;
  if (FAILED(WICConvertBitmapSource(fmt, bmp.Get(), &src)) || FAILED(frame->WriteSource(src.Get(), nullptr)) ||
      FAILED(frame->Commit()) || FAILED(enc->Commit()))
    return {};
  STATSTG st{};
  HGLOBAL g = nullptr;
  if (FAILED(stream->Stat(&st, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(stream.Get(), &g))) return {};
  std::string out;
  if (const void* p = GlobalLock(g)) {
    out.assign(static_cast<const char*>(p), (size_t)st.cbSize.QuadPart);
    GlobalUnlock(g);
  }
  return out;
}

// A PNG file's pixels.
inline bool DecodePng(std::string_view png, core::Image& out) {
  IWICImagingFactory* f = Wic();
  if (!f || png.empty() || png.size() > 0x7FFFFFFF) return false;
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapDecoder> dec;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICBitmapSource> src;
  if (FAILED(f->CreateStream(&stream)) ||
      FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(png.data())), (DWORD)png.size())) ||
      FAILED(f->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec)) ||
      FAILED(dec->GetFrame(0, &frame)) || FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, frame.Get(), &src)))
    return false;
  UINT w = 0, h = 0;
  if (FAILED(src->GetSize(&w, &h)) || !w || !h || (long long)w * h > core::kMaxPixels) return false;
  out.w = (int)w;
  out.h = (int)h;
  out.px.assign((size_t)w * h * 4, 0);
  return SUCCEEDED(src->CopyPixels(nullptr, w * 4, (UINT)out.px.size(), out.px.data()));
}

}  // namespace clip
