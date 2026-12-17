// Tests of src/clip.h against a real Windows clipboard, but never the user's: the test starts
// itself again in a new window station, which has a clipboard of its own, and that child refuses
// to run anywhere else. Run from the repo root: powershell -ExecutionPolicy Bypass -File build.ps1 -Test
#include <cstdio>

#include "clip.h"

static int g_fail = 0, g_pass = 0;
static FILE* g_log = stdout;

#define CHECK(...)                                                              \
  do {                                                                          \
    if (__VA_ARGS__) {                                                          \
      g_pass++;                                                                 \
    } else {                                                                    \
      g_fail++;                                                                 \
      std::fprintf(g_log, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
    }                                                                           \
  } while (0)

static std::wstring ObjectName(HANDLE h) {
  wchar_t name[256] = {};
  DWORD n = 0;
  GetUserObjectInformationW(h, UOI_NAME, name, sizeof name, &n);
  return name;
}

static FILE* Open(const wchar_t* path, const wchar_t* mode) {
  FILE* f = nullptr;
  return _wfopen_s(&f, path, mode) == 0 ? f : nullptr;
}

// ---------- the child: runs in its own window station ----------
static bool g_updated = false;

static LRESULT CALLBACK TestProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_CLIPBOARDUPDATE) g_updated = true;
  return DefWindowProcW(h, m, w, l);
}

// Empties the clipboard and puts these formats on it.
static bool SetRaw(HWND w, std::initializer_list<std::pair<UINT, std::string>> formats) {
  if (!clip::Open(w)) return false;
  bool ok = EmptyClipboard() != 0;
  for (const auto& f : formats) ok = clip::SetBytes(f.first, f.second.data(), f.second.size()) && ok;
  CloseClipboard();
  return ok;
}

static std::string WideBytes(const wchar_t* s) {
  return std::string(reinterpret_cast<const char*>(s), (wcslen(s) + 1) * sizeof(wchar_t));
}

static std::string Dword(DWORD v) { return std::string(reinterpret_cast<const char*>(&v), 4); }

static void Tests(HWND w) {
  core::Settings cfg;
  cfg.exclude = "";

  // text with its HTML and RTF, and back
  core::Item t;
  t.kind = 't';
  t.text = "hello 中文\r\nline 2";
  t.html = "Version:0.9\r\nStartHTML:0000000105\r\n<html><body><b>hi</b></body></html>";
  t.rtf = "{\\rtf1 hi}";
  const DWORD before = GetClipboardSequenceNumber();
  CHECK(clip::Put(w, t, false, {}));
  CHECK(GetClipboardSequenceNumber() != before);
  clip::Capture c = clip::Read(w, cfg);
  CHECK(c.skip.empty() && c.item.kind == 't' && c.item.text == t.text && c.item.html == t.html && c.item.rtf == t.rtf);
  CHECK(c.item.app == "clip_test.exe");  // the clipboard's owner is this test's window

  // the listener hears of it
  for (int i = 0; i < 100 && !g_updated; i++) {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    if (!g_updated) Sleep(10);
  }
  CHECK(g_updated);

  // plain text: no HTML or RTF
  CHECK(clip::Put(w, t, true, {}));
  c = clip::Read(w, cfg);
  CHECK(c.skip.empty() && c.item.text == t.text && c.item.html.empty() && c.item.rtf.empty());
  CHECK(!IsClipboardFormatAvailable(clip::HtmlFormat()));

  // an app that isn't recorded
  cfg.exclude = "Other.exe|CLIP_TEST";
  CHECK(clip::Read(w, cfg).skip == "app");
  cfg.exclude = "";

  // content marked not to be recorded
  const std::string hi = WideBytes(L"secret");
  CHECK(SetRaw(w, {{CF_UNICODETEXT, hi}, {RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"), Dword(0)}}));
  CHECK(clip::Read(w, cfg).skip == "exclude");
  CHECK(SetRaw(w, {{CF_UNICODETEXT, hi}, {RegisterClipboardFormatW(L"Clipboard Viewer Ignore"), Dword(0)}}));
  CHECK(clip::Read(w, cfg).skip == "ignore");
  CHECK(SetRaw(w, {{CF_UNICODETEXT, hi}, {clip::HistoryFormat(), Dword(0)}}));
  CHECK(clip::Read(w, cfg).skip == "history");
  CHECK(SetRaw(w, {{CF_UNICODETEXT, hi}, {clip::HistoryFormat(), Dword(1)}}));
  c = clip::Read(w, cfg);
  CHECK(c.skip.empty() && c.item.text == "secret");

  // nothing to keep, or too much
  CHECK(SetRaw(w, {}));
  CHECK(clip::Read(w, cfg).skip == "empty");
  CHECK(SetRaw(w, {{CF_UNICODETEXT, WideBytes(L"  \r\n\t")}}));
  CHECK(clip::Read(w, cfg).skip == "empty");
  core::Item big;
  big.text.assign(core::kMaxText + 1, 'a');
  CHECK(clip::Put(w, big, true, {}));
  CHECK(clip::Read(w, cfg).skip == "big");

  // a picture: a 2 x 2 DIB, 32 bits, bottom-up, the fourth byte unused (zero)
  std::string dib(40, '\0');
  dib[0] = 40, dib[4] = 2, dib[8] = 2, dib[12] = 1, dib[14] = 32;
  const unsigned char rows[] = {1, 2, 3, 0, 4, 5, 6, 0, 7, 8, 9, 0, 10, 11, 12, 0};
  dib.append(reinterpret_cast<const char*>(rows), sizeof rows);
  CHECK(SetRaw(w, {{CF_DIB, dib}}));
  c = clip::Read(w, cfg);
  CHECK(c.skip.empty() && c.item.kind == 'i' && c.item.w == 2 && c.item.h == 2);
  const std::vector<uint8_t> want = {7, 8, 9, 255, 10, 11, 12, 255, 1, 2, 3, 255, 4, 5, 6, 255};
  CHECK(c.image.px == want);
  CHECK(c.item.sum == core::HashImage(c.image) && c.item.sum != 0);
  const core::Image pixels = c.image;
  const uint64_t sum = c.item.sum;

  // pictures off
  cfg.images = false;
  CHECK(clip::Read(w, cfg).skip == "images");
  cfg.images = true;

  // PNG out and in
  const std::string png = clip::EncodePng(pixels);
  CHECK(png.size() > 8 && png.compare(0, 4, "\x89PNG") == 0);
  core::Image back;
  CHECK(clip::DecodePng(png, back) && back.w == 2 && back.h == 2 && back.px == pixels.px);
  core::Image alpha;
  alpha.w = 2, alpha.h = 1;
  alpha.px = {10, 20, 30, 128, 40, 50, 60, 255};
  core::Image alphaBack;
  CHECK(clip::DecodePng(clip::EncodePng(alpha), alphaBack) && alphaBack.px == alpha.px);
  CHECK(!clip::DecodePng("not a png", back) && clip::EncodePng(core::Image{}).empty());

  // a picture put back: CF_DIB and PNG; read again it is the same item
  core::Item pic = c.item;
  CHECK(clip::Put(w, pic, false, png));
  CHECK(IsClipboardFormatAvailable(CF_DIB) && IsClipboardFormatAvailable(clip::PngFormat()));
  c = clip::Read(w, cfg);
  CHECK(c.skip.empty() && c.item.kind == 'i' && c.image.px == pixels.px && c.item.sum == sum);
  CHECK(!clip::Put(w, pic, false, "broken"));

  // files
  core::Item files;
  files.kind = 'f';
  files.text = "C:\\a b.txt\nD:\\資料\\x.png";
  CHECK(clip::Put(w, files, false, {}));
  c = clip::Read(w, cfg);
  CHECK(c.skip.empty() && c.item.kind == 'f' && c.item.text == files.text);
  std::string effect;
  if (clip::Open(w)) {
    CHECK(clip::Bytes(clip::DropEffectFormat(), 64, effect) && effect.size() >= 4 && effect[0] == 1);
    CloseClipboard();
  }
  CHECK(clip::Put(w, files, true, {}));
  c = clip::Read(w, cfg);
  CHECK(c.skip.empty() && c.item.kind == 't' && c.item.text == "C:\\a b.txt\r\nD:\\資料\\x.png");
}

// station: the name of the window station the parent made for it.
static int Child(const wchar_t* logPath, const wchar_t* station) {
  if (FILE* f = Open(logPath, L"w")) g_log = f;
  const std::wstring here = ObjectName(GetProcessWindowStation());
  if (here.empty() || here != station || _wcsicmp(here.c_str(), L"WinSta0") == 0) {
    std::fprintf(g_log, "FAIL not in a window station of its own: the user's clipboard is left alone\n");
    return 3;
  }
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  WNDCLASSW wc{};
  wc.lpfnWndProc = TestProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"ClipboardHistoryClipTest";
  RegisterClassW(&wc);
  HWND w = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
  CHECK(w != nullptr);
  CHECK(w && AddClipboardFormatListener(w));
  if (w) Tests(w);
  std::fprintf(g_log, "clipboard: %d passed, %d failed\n", g_pass, g_fail);
  if (g_log != stdout) std::fclose(g_log);
  return g_fail ? 1 : 0;
}

// ---------- the parent: makes the window station and waits for the child ----------
static int Parent() {
  HWINSTA mine = GetProcessWindowStation();
  // No name: Windows makes one up (a named one needs rights a normal user may not have).
  HWINSTA ws = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
  const std::wstring station = ws ? ObjectName(ws) : std::wstring();
  if (!ws || station.empty()) {
    std::printf("SKIP clipboard tests: can't make a window station (error %lu)\n", GetLastError());
    return 0;
  }
  HDESK desk = nullptr;
  if (SetProcessWindowStation(ws)) {
    desk = CreateDesktopW(L"Default", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    SetProcessWindowStation(mine);
  }
  if (!desk) {
    std::printf("SKIP clipboard tests: can't make a desktop (error %lu)\n", GetLastError());
    CloseWindowStation(ws);
    return 0;
  }
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring log = exe;
  log = log.substr(0, log.find_last_of(L'\\') + 1) + L"clip_test.log";
  DeleteFileW(log.c_str());
  std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --child \"" + log + L"\" \"" + station + L"\"";
  std::wstring where = station + L"\\Default";
  STARTUPINFOW si{sizeof si};
  si.lpDesktop = where.data();
  PROCESS_INFORMATION pi{};
  int code = 1;
  if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    std::printf("FAIL can't start the test in its window station (error %lu)\n", GetLastError());
  } else {
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) {
      DWORD exit = 1;
      GetExitCodeProcess(pi.hProcess, &exit);
      code = (int)exit;
    } else {
      TerminateProcess(pi.hProcess, 1);
      std::printf("FAIL the clipboard test didn't finish in 60 s\n");
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (FILE* f = Open(log.c_str(), L"rb")) {
      char buf[4096];
      size_t n;
      while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) std::fwrite(buf, 1, n, stdout);
      std::fclose(f);
    } else {
      std::printf("FAIL the clipboard test wrote nothing (exit %d)\n", code);
      code = code ? code : 1;
    }
  }
  CloseDesktop(desk);
  CloseWindowStation(ws);
  return code;
}

int wmain(int argc, wchar_t** argv) {
  if (argc >= 4 && wcscmp(argv[1], L"--child") == 0) return Child(argv[2], argv[3]);
  return Parent();
}
