// Clipboard History (剪貼簿歷史): remembers what was copied (text, pictures, files) and puts it back
// from a list called up with a shortcut. The interface is src/ui.html in WebView2; this file does
// the window, the tray icon, the shortcut, listening to the clipboard, pasting, and the files.
// Rules that can be tested without Windows are in core.h; the clipboard itself is in clip.h.
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>

#include "WebView2.h"
#include "clip.h"
#include "core.h"
#include "version.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

using clip::Utf8;
using clip::Wide;

constexpr wchar_t kClass[] = L"Weili920.ClipboardHistory";
constexpr wchar_t kMutex[] = L"Local\\Weili920.ClipboardHistory";
constexpr wchar_t kDataName[] = L"ClipboardHistory";  // %LOCALAPPDATA%\ClipboardHistory
constexpr wchar_t kImgHost[] = L"https://img.clipboard-history.example/";  // the page's pictures: images\<id>.t.png
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"ClipboardHistory";
constexpr COLORREF kBg = RGB(14, 16, 20);  // the page's background (--bg): no white flash
constexpr int kUiResource = 2;             // res/app.rc
// Client sizes in CSS pixels: on first opening, and the smallest the page lays out well in.
constexpr int kStartW = 460, kStartH = 640, kMinW = 360, kMinH = 400;
constexpr int kThumbW = 560, kThumbH = 280;  // the list's pictures (twice their CSS size, for sharp screens)

constexpr UINT WM_APP_RUN = WM_APP + 1;   // lParam: a std::function<void()>* to run on the UI thread
constexpr UINT WM_APP_SHOW = WM_APP + 2;  // another copy was started: show this one instead
constexpr UINT WM_APP_TRAY = WM_APP + 3;  // the tray icon's events
constexpr UINT kTrayId = 1, kHotkeyId = 1;
constexpr UINT_PTR kCaptureTimer = 1, kSaveTimer = 2, kPasteTimer = 3;
enum { kMenuOpen = 1, kMenuRecord, kMenuQuit };

// What this file says itself, in each UI language (src/ui.html's WORDS has the page's).
struct Words {
  const char* lang;  // as the page names it
  const wchar_t *appName, *needRuntime, *noWebView, *menuOpen, *menuPause, *menuResume, *menuQuit, *paused, *hereTitle,
      *hereText;  // {1}: the shortcut
};
constexpr Words kEnglish{
    "en",
    L"Clipboard History",
    L"Clipboard History needs the Microsoft Edge WebView2 Runtime (built into Windows 11). Install it, then open Clipboard History again.",
    L"WebView2 couldn't start.",
    L"Open",
    L"Pause recording",
    L"Resume recording",
    L"Quit",
    L"paused",
    L"Still recording",
    L"Clipboard History keeps recording in the tray. Press {1} to open the list."};
constexpr Words kChinese{"zh-TW",
                         L"剪貼簿歷史",
                         L"這個程式需要 Microsoft Edge WebView2 Runtime（Windows 11 已內建）。請先安裝，再重新開啟。",
                         L"WebView2 無法啟動。",
                         L"開啟",
                         L"暫停記錄",
                         L"繼續記錄",
                         L"結束",
                         L"已暫停",
                         L"仍在記錄",
                         L"剪貼簿歷史會在系統匣繼續記錄。按 {1} 叫出清單。"};

HWND g_hwnd = nullptr;
HICON g_iconBig = nullptr, g_iconSmall = nullptr;
NOTIFYICONDATAW g_nid{};
std::wstring g_dir;  // DataDir(), or --data
core::Settings g_cfg;
std::vector<core::Item> g_items;  // newest first
const Words* g_words = &kEnglish;
ComPtr<ICoreWebView2Environment> g_env;
ComPtr<ICoreWebView2Controller> g_ctl;
ComPtr<ICoreWebView2> g_view;
bool g_pageReady = false, g_focusPending = false, g_showMax = false;
bool g_test = false;     // --data or --no-capture: the Run key and the real shortcut are left alone
bool g_capture = true;   // listening to the clipboard; --no-capture: off, and nothing is put on it
bool g_hotkeyOk = false; // the shortcut is registered
bool g_dirty = false;    // g_items changed since items.txt was written
bool g_picker = false;   // shown by the shortcut: hides when it loses focus, picking pastes
HWND g_prev = nullptr;   // the window in front when the shortcut was pressed
HWND g_pasteTo = nullptr;
int g_pasteWait = 0, g_captureTries = 0;
long long g_lastId = 0;             // the newest item id given out since start (see core::NextId)
DWORD g_ownSeq = 0, g_lastSeq = 0;  // clipboard sequence numbers: our own last put, the last one read
std::string g_lastPut;              // --no-capture: what would have been put ("<id>" or "<id> plain")

void Fatal(const wchar_t* msg) { MessageBoxW(g_hwnd, msg, g_words->appName, MB_ICONERROR); }

int Scale(int css, UINT dpi) { return MulDiv(css, dpi, 96); }

long long NowMs() {  // ms since 1970, as the page's Date.now()
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  const unsigned long long t = (unsigned long long)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
  return (long long)(t / 10000 - 11644473600000ull);
}

std::wstring Fill(const wchar_t* pattern, const std::wstring& arg) {
  std::wstring s = pattern;
  const size_t at = s.find(L"{1}");
  if (at != std::wstring::npos) s.replace(at, 3, arg);
  return s;
}

std::wstring HotkeyText() { return Wide(core::HotkeyName(g_cfg.hotMods, g_cfg.hotVk)); }

// Runs `f` on the UI thread after the current message (a WebView2 event) returns: dialogs and
// ShellExecute inside a WebView2 callback can hang.
void Defer(std::function<void()> f) {
  auto* p = new std::function<void()>(std::move(f));
  if (!PostMessageW(g_hwnd, WM_APP_RUN, 0, reinterpret_cast<LPARAM>(p))) delete p;
}

// The UI language Windows asks for: the top of the user's preferred languages (not the display
// language). Traditional Chinese for zh-Hant, zh-TW, zh-HK and zh-MO; English for anything else.
const Words& WindowsWords() {
  constexpr wchar_t kKey[] = L"Control Panel\\International\\User Profile";
  std::wstring top;
  DWORD size = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS &&
      size) {
    std::wstring list(size / sizeof(wchar_t) + 1, L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, list.data(), &size) ==
        ERROR_SUCCESS)
      top = list.c_str();  // the first of the list
  }
  if (top.empty()) {
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0)) top = name;
  }
  const auto has = [&](const wchar_t* part) { return top.find(part) != std::wstring::npos; };
  const bool zh = top.rfind(L"zh", 0) == 0 && (top.size() == 2 || top[2] == L'-');
  return zh && !has(L"Hans") && (has(L"Hant") || has(L"-TW") || has(L"-HK") || has(L"-MO")) ? kChinese : kEnglish;
}

const Words& WordsFor(const std::string& setting) {
  if (setting == kEnglish.lang) return kEnglish;
  if (setting == kChinese.lang) return kChinese;
  return WindowsWords();
}

// ---------- files ----------
std::wstring DataDir() {
  PWSTR base = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) dir = std::wstring(base) + L"\\" + kDataName;
  CoTaskMemFree(base);
  return dir;
}

// A whole file; empty when it isn't there or can't be read. One that another program (a backup, a
// virus scanner) holds open is tried again for 3 s: an items.txt taken as empty loses the history.
std::string ReadAll(const std::wstring& path, long long max = 1 << 24) {
  HANDLE f = INVALID_HANDLE_VALUE;
  for (int i = 0; i < 30; i++) {
    f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0,
                    nullptr);
    if (f != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION) break;
    Sleep(100);
  }
  if (f == INVALID_HANDLE_VALUE) return {};
  std::string s;
  LARGE_INTEGER size;
  if (GetFileSizeEx(f, &size) && size.QuadPart <= max) {
    s.resize((size_t)size.QuadPart);
    DWORD got = 0;
    if (!ReadFile(f, s.data(), (DWORD)s.size(), &got, nullptr) || got != s.size()) s.clear();
  }
  CloseHandle(f);
  return s;
}

// Writes through a temporary file, so the old file stays whole if this fails halfway.
// COPY_ALLOWED: started from inside an MSIX app (such as the Claude app), %LOCALAPPDATA% is
// redirected and a plain move fails with ERROR_NOT_SAME_DEVICE.
bool WriteAll(const std::wstring& path, const void* data, size_t n) {
  const std::wstring tmp = path + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD put = 0;
  const bool ok = WriteFile(f, data, (DWORD)n, &put, nullptr) && put == n;
  CloseHandle(f);
  if (ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) return true;
  DeleteFileW(tmp.c_str());
  return false;
}

bool SaveData(const wchar_t* name, const void* data, size_t n) {
  if (g_dir.empty()) return false;
  CreateDirectoryW(g_dir.c_str(), nullptr);
  return WriteAll(g_dir + L"\\" + name, data, n);
}

void SaveCfg() {
  const std::string s = core::SaveSettings(g_cfg);
  SaveData(L"settings.txt", s.data(), s.size());
}

std::wstring ImagePath(long long id, bool thumb) {
  return g_dir + L"\\images\\" + std::to_wstring(id) + (thumb ? L".t.png" : L".png");
}

void DeleteImages(long long id) {
  DeleteFileW(ImagePath(id, false).c_str());
  DeleteFileW(ImagePath(id, true).c_str());
}

void SaveItemsNow() {
  if (!g_dirty) return;
  const std::string s = core::SaveItems(g_items);
  if (SaveData(L"items.txt", s.data(), s.size())) g_dirty = false;
}

// Reads items.txt; pictures whose files are gone are dropped, files of no item deleted.
void LoadItems() {
  g_items = core::LoadItems(ReadAll(g_dir + L"\\items.txt", 1 << 30));
  const size_t before = g_items.size();
  g_items.erase(std::remove_if(g_items.begin(), g_items.end(),
                               [](const core::Item& it) {
                                 return it.kind == 'i' && GetFileAttributesW(ImagePath(it.id, false).c_str()) == INVALID_FILE_ATTRIBUTES;
                               }),
                g_items.end());
  if (g_items.size() != before) g_dirty = true;
  WIN32_FIND_DATAW fd;
  HANDLE f = FindFirstFileW((g_dir + L"\\images\\*").c_str(), &fd);
  if (f != INVALID_HANDLE_VALUE) {
    do {
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
      const long long id = _wtoi64(fd.cFileName);
      const core::Item* it = core::FindItem(g_items, id);
      if (!it || it->kind != 'i') DeleteFileW((g_dir + L"\\images\\" + fd.cFileName).c_str());
    } while (FindNextFileW(f, &fd));
    FindClose(f);
  }
  for (const long long gone : core::TrimItems(g_items, g_cfg.maxItems, core::kMaxBytes)) {
    DeleteImages(gone);
    g_dirty = true;
  }
}

// ---------- the page ----------
void PostJson(const std::string& json) {
  if (g_view) g_view->PostWebMessageAsJson(Wide(json).c_str());
}

std::string Str(std::string_view s) {
  std::string o;
  core::Json(o, s);
  return o;
}

bool Autostart() {
  return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

// Starts this exe, in the tray, when the user signs in to Windows.
bool SetAutostart(bool on) {
  if (g_test) return false;
  if (!on) {
    const LSTATUS s = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue);
    return s == ERROR_SUCCESS || s == ERROR_FILE_NOT_FOUND;
  }
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  const std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --tray";
  return RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, REG_SZ, cmd.c_str(),
                         (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

void SendBoot() {
  std::string o = "{\"t\":\"boot\",\"lang\":" + Str(g_cfg.lang) + ",\"ui\":" + Str(g_words->lang) +
                  ",\"version\":\"" APP_VERSION "\",\"autostart\":" + (!g_test && Autostart() ? "true" : "false") +
                  ",\"hotMods\":" + std::to_string(g_cfg.hotMods) + ",\"hotVk\":" + std::to_string(g_cfg.hotVk) +
                  ",\"hotOk\":" + (g_hotkeyOk ? "true" : "false") + ",\"maxItems\":" + std::to_string(g_cfg.maxItems) +
                  ",\"autoPaste\":" + (g_cfg.autoPaste ? "true" : "false") + ",\"images\":" + (g_cfg.images ? "true" : "false") +
                  ",\"exclude\":" + Str(g_cfg.exclude) + ",\"test\":" + (g_test ? "true" : "false") + "}";
  PostJson(o);
}

void PushState() {
  if (!g_pageReady) return;
  PostJson("{\"t\":\"state\",\"record\":" + std::string(g_cfg.record ? "true" : "false") + ",\"lastPut\":" + Str(g_lastPut) +
           ",\"items\":" + core::ItemsJson(g_items) + "}");
}

void Toast(const char* key) {
  if (g_pageReady) PostJson(std::string("{\"t\":\"toast\",\"key\":\"") + key + "\"}");
}

// Tells the page it was just shown: from the shortcut, it starts a new search at the top.
void SendFocus() {
  if (!g_pageReady) {
    g_focusPending = true;
    return;
  }
  g_focusPending = false;
  PostJson(std::string("{\"t\":\"focus\",\"picker\":") + (g_picker ? "true" : "false") + "}");
}

// The history changed: the page sees it now, items.txt a moment later.
void Changed() {
  g_dirty = true;
  SetTimer(g_hwnd, kSaveTimer, 800, nullptr);
  PushState();
}

// ---------- tray ----------
std::wstring TrayTip() {
  return std::wstring(g_words->appName) + L" · " + (g_cfg.record ? HotkeyText() : std::wstring(g_words->paused));
}

void TrayAdd() {
  g_nid = {sizeof g_nid};
  g_nid.hWnd = g_hwnd;
  g_nid.uID = kTrayId;
  g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  g_nid.uCallbackMessage = WM_APP_TRAY;
  g_nid.hIcon = g_iconSmall;
  wcsncpy_s(g_nid.szTip, TrayTip().c_str(), _TRUNCATE);
  Shell_NotifyIconW(NIM_ADD, &g_nid);
  g_nid.uVersion = NOTIFYICON_VERSION_4;
  Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
}

void TrayUpdate() {
  wcsncpy_s(g_nid.szTip, TrayTip().c_str(), _TRUNCATE);
  g_nid.uFlags = NIF_TIP | NIF_SHOWTIP;
  Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void Notify(const std::wstring& title, const std::wstring& text) {
  NOTIFYICONDATAW n = g_nid;
  n.uFlags = NIF_INFO;
  n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
  n.hBalloonIcon = g_iconBig;
  wcsncpy_s(n.szInfoTitle, title.c_str(), _TRUNCATE);
  wcsncpy_s(n.szInfo, text.c_str(), _TRUNCATE);
  Shell_NotifyIconW(NIM_MODIFY, &n);
}

// ---------- recording ----------
void Record(clip::Capture c) {
  core::Item it = std::move(c.item);
  it.time = NowMs();
  it.id = core::NextId(g_items, g_lastId);
  const long long id = it.id;
  const bool picture = it.kind == 'i', added = core::AddItem(g_items, std::move(it));
  if (added) g_lastId = id;
  if (added && picture) {
    const std::string png = clip::EncodePng(c.image), thumb = clip::EncodePng(core::Shrink(c.image, kThumbW, kThumbH));
    CreateDirectoryW(g_dir.c_str(), nullptr);
    CreateDirectoryW((g_dir + L"\\images").c_str(), nullptr);
    if (png.empty() || thumb.empty() || !WriteAll(ImagePath(id, false), png.data(), png.size()) ||
        !WriteAll(ImagePath(id, true), thumb.data(), thumb.size())) {
      DeleteImages(id);
      core::RemoveItem(g_items, id);
      return;
    }
    g_items[0].file = (long long)(png.size() + thumb.size());
  }
  for (const long long gone : core::TrimItems(g_items, g_cfg.maxItems, core::kMaxBytes)) DeleteImages(gone);
  Changed();
}

// A moment after the clipboard changed (an app may change it in steps): reads it, unless it was
// our own put, recording is paused, or what's on it isn't to be recorded.
void CaptureTick() {
  KillTimer(g_hwnd, kCaptureTimer);
  if (!g_cfg.record || g_dir.empty()) return;
  const DWORD seq = GetClipboardSequenceNumber();
  if (seq == g_ownSeq || seq == g_lastSeq) return;
  clip::Capture c = clip::Read(g_hwnd, g_cfg);
  if (c.skip == "busy" && ++g_captureTries < 10) {
    SetTimer(g_hwnd, kCaptureTimer, 100, nullptr);
    return;
  }
  g_lastSeq = seq;
  if (c.skip.empty()) Record(std::move(c));
}

void SetRecording(bool on) {
  g_cfg.record = on;
  SaveCfg();
  g_lastSeq = GetClipboardSequenceNumber();  // what was copied while paused stays unrecorded
  TrayUpdate();
  PushState();
}

// ---------- the shortcut ----------
bool RegisterShortcut(unsigned mods, unsigned vk) {
  return RegisterHotKey(g_hwnd, kHotkeyId, mods | MOD_NOREPEAT, vk) != 0;
}

void SetHotkey(unsigned mods, unsigned vk) {
  if (!core::ValidHotkey(mods, vk)) return;
  if (!g_test) {
    UnregisterHotKey(g_hwnd, kHotkeyId);
    if (!RegisterShortcut(mods, vk)) {  // another app has it: keep the old one
      g_hotkeyOk = RegisterShortcut(g_cfg.hotMods, g_cfg.hotVk);
      Toast("hotkeyFail");
      SendBoot();
      return;
    }
    g_hotkeyOk = true;
  }
  g_cfg.hotMods = mods;
  g_cfg.hotVk = vk;
  SaveCfg();
  TrayUpdate();
  SendBoot();
}

// ---------- the window ----------
void SavePlacement() {
  WINDOWPLACEMENT wp{sizeof wp};
  if (IsWindowVisible(g_hwnd) && GetWindowPlacement(g_hwnd, &wp)) SaveData(L"window.bin", &wp, sizeof wp);
}

void ShowMain() {
  if (!IsWindowVisible(g_hwnd)) {
    ShowWindow(g_hwnd, g_showMax ? SW_SHOWMAXIMIZED : SW_SHOW);
    g_showMax = false;
  }
  if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
  SetForegroundWindow(g_hwnd);
  if (g_ctl) {
    g_ctl->put_IsVisible(TRUE);
    g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
  }
  SendFocus();
}

// back: give the focus to the window that had it before the shortcut.
void HideMain(bool back) {
  if (!IsWindowVisible(g_hwnd)) return;
  SavePlacement();
  HWND prev = g_prev;
  g_prev = nullptr;
  g_picker = false;
  ShowWindow(g_hwnd, SW_HIDE);
  if (g_ctl) g_ctl->put_IsVisible(FALSE);
  if (back && prev && IsWindow(prev)) SetForegroundWindow(prev);
  if (!g_cfg.trayTip && !g_test) {
    g_cfg.trayTip = true;
    SaveCfg();
    Notify(g_words->hereTitle, Fill(g_words->hereText, HotkeyText()));
  }
}

// The shortcut: the list by the mouse pointer, over the app in front; pressed again, it goes.
void ShowPicker() {
  HWND fg = GetForegroundWindow();
  if (IsWindowVisible(g_hwnd) && fg == g_hwnd) {
    HideMain(true);
    return;
  }
  g_prev = fg && fg != g_hwnd ? fg : nullptr;
  if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);  // its size, not the minimized one
  if (!IsZoomed(g_hwnd)) {
    POINT pt;
    GetCursorPos(&pt);
    RECT r;
    GetWindowRect(g_hwnd, &r);
    const int w = r.right - r.left, h = r.bottom - r.top;
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT& a = mi.rcWork;
    int x = pt.x + 8, y = pt.y + 8;
    if (x + w > a.right) x = pt.x - w - 8;
    if (y + h > a.bottom) y = pt.y - h - 8;
    x = std::max<int>(a.left, std::min<int>(x, a.right - w));
    y = std::max<int>(a.top, std::min<int>(y, a.bottom - h));
    SetWindowPos(g_hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
  g_picker = true;
  ShowMain();
}

// Pasting: once the keys of the shortcut and Shift+Enter are up (for 2 s at most), Ctrl+V into the
// app the item was picked for, if it is still in front.
void PasteTick() {
  const bool held = ((GetAsyncKeyState(VK_SHIFT) | GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) |
                      GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) &
                     0x8000) != 0;
  if (held && ++g_pasteWait < 40) return;
  KillTimer(g_hwnd, kPasteTimer);
  HWND fg = GetForegroundWindow();
  if (held || !fg || !g_pasteTo || GetAncestor(fg, GA_ROOTOWNER) != GetAncestor(g_pasteTo, GA_ROOTOWNER)) return;
  INPUT in[4] = {};
  for (INPUT& i : in) i.type = INPUT_KEYBOARD;
  in[0].ki.wVk = VK_CONTROL;
  in[1].ki.wVk = 'V';
  in[2].ki.wVk = 'V';
  in[2].ki.dwFlags = KEYEVENTF_KEYUP;
  in[3].ki.wVk = VK_CONTROL;
  in[3].ki.dwFlags = KEYEVENTF_KEYUP;
  SendInput(4, in, sizeof(INPUT));
}

// An item picked in the list: on the clipboard and to the top. From the shortcut, back to that app
// (and pasted there, unless turned off); otherwise only copied.
void Choose(long long id, bool plain) {
  core::Item* it = core::FindItem(g_items, id);
  if (!it) return;
  bool ok = true;
  if (!g_capture) {
    g_lastPut = std::to_string(id) + (plain ? " plain" : "");
  } else {
    const std::string png = it->kind == 'i' ? ReadAll(ImagePath(id, false), 1 << 30) : std::string();
    ok = clip::Put(g_hwnd, *it, plain, png);
    if (ok) g_ownSeq = GetClipboardSequenceNumber();
  }
  if (!ok) {
    Toast("putFail");
    return;
  }
  core::Touch(g_items, id, NowMs());
  Changed();
  HWND target = g_picker ? g_prev : nullptr;
  if (!target || !IsWindow(target)) {
    Toast("copied");
    return;
  }
  g_picker = false;
  g_prev = nullptr;
  SavePlacement();
  ShowWindow(g_hwnd, SW_HIDE);
  if (g_ctl) g_ctl->put_IsVisible(FALSE);
  SetForegroundWindow(target);
  if (g_cfg.autoPaste && g_capture) {
    g_pasteTo = target;
    g_pasteWait = 0;
    SetTimer(g_hwnd, kPasteTimer, 50, nullptr);
  }
}

// Messages from the page, handled after the WebView2 event returns. A new verb: here and in the
// page's send() calls, and in docs/PLAN.md's message list.
void OnPage(const std::string& m) {
  const size_t colon = m.find(':');
  const std::string verb = m.substr(0, colon), arg = colon == std::string::npos ? "" : m.substr(colon + 1);
  long long id = 0;
  const bool hasId = core::ParseNum(arg, id);
  if (verb == "ready") {
    g_pageReady = true;
    SendBoot();
    PushState();
    if (g_focusPending || IsWindowVisible(g_hwnd)) SendFocus();
  } else if (verb == "lang") {
    g_cfg.lang = arg == "en" || arg == "zh-TW" ? arg : "auto";
    g_words = &WordsFor(g_cfg.lang);
    SaveCfg();
    SetWindowTextW(g_hwnd, g_words->appName);
    TrayUpdate();
    SendBoot();
  } else if ((verb == "paste" || verb == "plain") && hasId) {
    Choose(id, verb == "plain");
  } else if (verb == "pin" && hasId) {
    if (core::Item* it = core::FindItem(g_items, id)) {
      it->pinned = !it->pinned;
      if (!it->pinned)
        for (const long long gone : core::TrimItems(g_items, g_cfg.maxItems, core::kMaxBytes)) DeleteImages(gone);
      Changed();
    }
  } else if (verb == "delete" && hasId) {
    if (core::RemoveItem(g_items, id)) {
      DeleteImages(id);
      Changed();
    }
  } else if (verb == "clear") {
    for (const long long gone : core::ClearUnpinned(g_items)) DeleteImages(gone);
    Changed();
  } else if (verb == "record") {
    SetRecording(arg == "1");
  } else if (verb == "prefs") {
    core::ApplyPrefs(g_cfg, arg);
    SaveCfg();
    for (const long long gone : core::TrimItems(g_items, g_cfg.maxItems, core::kMaxBytes)) DeleteImages(gone);
    Changed();
    SendBoot();
  } else if (verb == "hotkey") {
    const size_t comma = arg.find(',');
    long long mods = 0, vk = 0;
    if (comma != std::string::npos && core::ParseNum(arg.substr(0, comma), mods) && core::ParseNum(arg.substr(comma + 1), vk))
      SetHotkey((unsigned)mods, (unsigned)vk);
  } else if (verb == "autostart") {
    if (!SetAutostart(arg == "1") && !g_test) Toast("autostartFail");
    SendBoot();
  } else if (verb == "hide") {
    HideMain(true);
  } else if (verb == "stay") {  // a dialog opened: don't hide when a popup takes the focus
    g_picker = false;
  } else if (verb == "quit") {
    DestroyWindow(g_hwnd);
  }
}

HRESULT OnPageMessage(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* e) {
  LPWSTR raw = nullptr;
  if (FAILED(e->TryGetWebMessageAsString(&raw)) || !raw) return S_OK;
  std::string m = Utf8(raw);
  CoTaskMemFree(raw);
  Defer([m = std::move(m)] { OnPage(m); });
  return S_OK;
}

// Only text fields get a context menu (cut, copy, paste), as in a native app.
HRESULT OnContextMenu(ICoreWebView2*, ICoreWebView2ContextMenuRequestedEventArgs* e) {
  ComPtr<ICoreWebView2ContextMenuTarget> target;
  BOOL editable = FALSE;
  if (SUCCEEDED(e->get_ContextMenuTarget(&target))) target->get_IsEditable(&editable);
  if (!editable) e->put_Handled(TRUE);
  return S_OK;
}

// The page stays the page: no new windows, no navigating away (a link opens nothing here).
HRESULT OnNewWindow(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* e) {
  e->put_Handled(TRUE);
  return S_OK;
}

HRESULT OnNavigationStarting(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* e) {
  LPWSTR uri = nullptr;
  if (SUCCEEDED(e->get_Uri(&uri)) && uri) {
    if (wcsncmp(uri, L"http", 4) == 0 || wcsncmp(uri, L"file:", 5) == 0) e->put_Cancel(TRUE);
    CoTaskMemFree(uri);
  }
  return S_OK;
}

// The list's pictures, kImgHost + "<id>.t.png", served from images\ and never cached: a deleted
// item leaves no copy in the WebView2 cache.
HRESULT OnResource(ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* e) {
  ComPtr<ICoreWebView2WebResourceRequest> req;
  LPWSTR raw = nullptr;
  if (!g_env || FAILED(e->get_Request(&req)) || FAILED(req->get_Uri(&raw)) || !raw) return S_OK;
  const std::wstring uri = raw;
  CoTaskMemFree(raw);
  const std::wstring host = kImgHost;
  std::wstring name = uri.rfind(host, 0) == 0 ? uri.substr(host.size()) : std::wstring();
  size_t digits = 0;
  while (digits < name.size() && name[digits] >= L'0' && name[digits] <= L'9') digits++;
  const bool valid = digits > 0 && digits <= 18 && (name.substr(digits) == L".t.png" || name.substr(digits) == L".png");
  ComPtr<IStream> stream;
  if (valid)
    SHCreateStreamOnFileEx((g_dir + L"\\images\\" + name).c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &stream);
  ComPtr<ICoreWebView2WebResourceResponse> resp;
  if (SUCCEEDED(g_env->CreateWebResourceResponse(stream.Get(), stream ? 200 : 404, stream ? L"OK" : L"Not Found",
                                                 L"Content-Type: image/png\r\nCache-Control: no-store", &resp)))
    e->put_Response(resp.Get());
  return S_OK;
}

std::wstring LoadUi() {
  HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(kUiResource), RT_RCDATA);
  HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
  const char* p = mem ? static_cast<const char*>(LockResource(mem)) : nullptr;
  if (!p) return {};
  int n = (int)SizeofResource(nullptr, res);
  if (n >= 3 && std::memcmp(p, "\xEF\xBB\xBF", 3) == 0) {
    p += 3;
    n -= 3;
  }
  return Wide(std::string_view(p, n));
}

void OnController(HRESULT hr, ICoreWebView2Controller* raw) {
  if (SUCCEEDED(hr) && raw) {
    g_ctl = raw;
    g_ctl->get_CoreWebView2(&g_view);
  }
  if (!g_view) {
    Fatal(g_words->noWebView);
    DestroyWindow(g_hwnd);
    return;
  }
  ComPtr<ICoreWebView2Controller2> c2;
  if (SUCCEEDED(g_ctl.As(&c2))) c2->put_DefaultBackgroundColor({255, GetRValue(kBg), GetGValue(kBg), GetBValue(kBg)});
  ComPtr<ICoreWebView2Controller4> c4;
  if (SUCCEEDED(g_ctl.As(&c4))) c4->put_AllowExternalDrop(FALSE);  // a dropped file would replace the page
  ComPtr<ICoreWebView2Settings> s;
  if (SUCCEEDED(g_view->get_Settings(&s))) {
    s->put_AreDevToolsEnabled(FALSE);
    s->put_IsStatusBarEnabled(FALSE);
    s->put_IsZoomControlEnabled(FALSE);
    ComPtr<ICoreWebView2Settings3> s3;  // no F5, Ctrl+F, Ctrl+P...; copy and paste still work
    if (SUCCEEDED(s.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
  }
  EventRegistrationToken token;
  ComPtr<ICoreWebView2_11> v11;
  if (SUCCEEDED(g_view.As(&v11)))
    v11->add_ContextMenuRequested(Callback<ICoreWebView2ContextMenuRequestedEventHandler>(OnContextMenu).Get(), &token);
  g_view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(OnPageMessage).Get(), &token);
  g_view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(OnNewWindow).Get(), &token);
  g_view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(OnNavigationStarting).Get(), &token);
  g_view->AddWebResourceRequestedFilter((std::wstring(kImgHost) + L"*").c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
  g_view->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(OnResource).Get(), &token);
  RECT rc;
  GetClientRect(g_hwnd, &rc);
  g_ctl->put_Bounds(rc);
  g_ctl->put_IsVisible(IsWindowVisible(g_hwnd));
  g_view->NavigateToString(LoadUi().c_str());
  if (IsWindowVisible(g_hwnd)) g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

// The WebView2 is made once and kept while the window is hidden, so the shortcut shows the list
// at once.
void StartView() {
  const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
      nullptr, g_dir.empty() ? nullptr : g_dir.c_str(), nullptr,
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (SUCCEEDED(hr) && env) {
              g_env = env;
              hr = env->CreateCoreWebView2Controller(
                  g_hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                              [](HRESULT hr, ICoreWebView2Controller* c) -> HRESULT {
                                OnController(hr, c);
                                return S_OK;
                              })
                              .Get());
            }
            if (FAILED(hr) || !env) {
              Fatal(g_words->needRuntime);
              DestroyWindow(g_hwnd);
            }
            return S_OK;
          })
          .Get());
  if (FAILED(hr)) {
    Fatal(g_words->needRuntime);
    DestroyWindow(g_hwnd);
  }
}

void TrayMenu(int x, int y) {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, kMenuOpen, g_words->menuOpen);
  AppendMenuW(m, MF_STRING, kMenuRecord, g_cfg.record ? g_words->menuPause : g_words->menuResume);
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, kMenuQuit, g_words->menuQuit);
  SetMenuDefaultItem(m, kMenuOpen, FALSE);
  SetForegroundWindow(g_hwnd);  // so the menu closes when the user clicks elsewhere
  const UINT align = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
  const int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | align, x, y, g_hwnd, nullptr);
  PostMessageW(g_hwnd, WM_NULL, 0, 0);
  DestroyMenu(m);
  if (cmd == kMenuOpen) {
    g_picker = false;
    g_prev = nullptr;
    ShowMain();
  }
  if (cmd == kMenuRecord) SetRecording(!g_cfg.record);
  if (cmd == kMenuQuit) DestroyWindow(g_hwnd);
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  static const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
  if (m == taskbarCreated && taskbarCreated) {  // Explorer restarted: the tray icon is gone
    TrayAdd();
    return 0;
  }
  switch (m) {
    case WM_APP_RUN: {
      const std::unique_ptr<std::function<void()>> f(reinterpret_cast<std::function<void()>*>(l));
      (*f)();
      return 0;
    }
    case WM_APP_SHOW:
      g_picker = false;
      g_prev = nullptr;
      ShowMain();
      return 0;
    case WM_APP_TRAY:
      switch (LOWORD(l)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
        case NIN_BALLOONUSERCLICK:
          g_picker = false;
          g_prev = nullptr;
          ShowMain();
          break;
        case WM_CONTEXTMENU: TrayMenu((short)LOWORD(w), (short)HIWORD(w)); break;
      }
      return 0;
    case WM_HOTKEY:
      if (w == kHotkeyId) ShowPicker();
      return 0;
    case WM_CLIPBOARDUPDATE:
      if (g_capture) {
        g_captureTries = 0;
        SetTimer(h, kCaptureTimer, 40, nullptr);
      }
      return 0;
    case WM_TIMER:
      if (w == kCaptureTimer) CaptureTick();
      if (w == kSaveTimer) {
        KillTimer(h, kSaveTimer);
        SaveItemsNow();
      }
      if (w == kPasteTimer) PasteTick();
      return 0;
    case WM_ACTIVATE:  // shown by the shortcut and the user went elsewhere: out of the way
      if (LOWORD(w) == WA_INACTIVE && g_picker) Defer([] {
          if (g_picker && GetForegroundWindow() != g_hwnd) HideMain(false);
        });
      return 0;
    case WM_SIZE:
      if (g_ctl) {
        if (IsWindowVisible(h)) g_ctl->put_IsVisible(w != SIZE_MINIMIZED);
        RECT rc;
        GetClientRect(h, &rc);
        g_ctl->put_Bounds(rc);
      }
      return 0;
    case WM_MOVE:  // keeps the page's popups (a select's list) by the window
      if (g_ctl) g_ctl->NotifyParentWindowPositionChanged();
      return 0;
    case WM_SETFOCUS:
      if (g_ctl) g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
      return 0;
    case WM_GETMINMAXINFO: {
      const UINT dpi = GetDpiForWindow(h);
      RECT r{0, 0, Scale(kMinW, dpi), Scale(kMinH, dpi)};
      AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
      reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {r.right - r.left, r.bottom - r.top};
      return 0;
    }
    case WM_DPICHANGED: {
      const RECT* r = reinterpret_cast<const RECT*>(l);
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_CLOSE:  // to the tray, still recording
      HideMain(false);
      return 0;
    case WM_ENDSESSION:
      if (w) {
        SavePlacement();
        SaveItemsNow();
      }
      return 0;
    case WM_DESTROY:
      SavePlacement();
      SaveItemsNow();
      if (g_capture) RemoveClipboardFormatListener(h);
      UnregisterHotKey(h, kHotkeyId);
      Shell_NotifyIconW(NIM_DELETE, &g_nid);
      if (g_ctl) g_ctl->Close();
      g_ctl.Reset();
      g_view.Reset();
      g_env.Reset();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  // --tray: started with Windows, only the tray icon. For tests: --data <folder> keeps everything
  // there; --no-capture doesn't listen to the clipboard or put anything on it.
  bool trayOnly = false;
  int argc = 0;
  if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
    for (int i = 1; i < argc; i++) {
      if (wcscmp(argv[i], L"--tray") == 0) trayOnly = true;
      if (wcscmp(argv[i], L"--no-capture") == 0) g_capture = false, g_test = true;
      if (wcscmp(argv[i], L"--data") == 0 && i + 1 < argc) {
        wchar_t full[MAX_PATH];
        if (GetFullPathNameW(argv[++i], MAX_PATH, full, nullptr)) g_dir = full;
        g_test = true;
      }
    }
    LocalFree(argv);
  }

  // One copy at a time: a second start shows the first one's window. A test copy runs alongside.
  if (!g_test) {
    CreateMutexW(nullptr, FALSE, kMutex);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
      if (HWND other = FindWindowW(kClass, nullptr)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(other, &pid);
        AllowSetForegroundWindow(pid);
        PostMessageW(other, WM_APP_SHOW, 0, 0);
      }
      return 0;
    }
  }
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

  if (g_dir.empty()) g_dir = DataDir();
  if (!g_dir.empty()) {
    g_cfg = core::LoadSettings(ReadAll(g_dir + L"\\settings.txt"));
    LoadItems();
  }
  g_words = &WordsFor(g_cfg.lang);

  g_iconBig = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
  g_iconSmall = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                  GetSystemMetrics(SM_CYSMICON), 0);
  WNDCLASSEXW wc{sizeof wc};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hIcon = g_iconBig;
  wc.hIconSm = g_iconSmall;
  wc.hbrBackground = CreateSolidBrush(kBg);
  wc.lpszClassName = kClass;
  RegisterClassExW(&wc);

  // Centered in the primary monitor's work area, shrunk to fit it.
  const UINT dpi = GetDpiForSystem();
  RECT r{0, 0, Scale(kStartW, dpi), Scale(kStartH, dpi)};
  AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
  RECT work{0, 0, r.right - r.left, r.bottom - r.top};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  const int w = std::min<int>(r.right - r.left, work.right - work.left);
  const int h = std::min<int>(r.bottom - r.top, work.bottom - work.top);
  g_hwnd = CreateWindowExW(0, kClass, g_words->appName, WS_OVERLAPPEDWINDOW, work.left + (work.right - work.left - w) / 2,
                           work.top + (work.bottom - work.top - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
  if (!g_hwnd) return 1;
  BOOL dark = TRUE;
  DwmSetWindowAttribute(g_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
  COLORREF caption = kBg;  // Windows 11: the title bar takes the page's color
  DwmSetWindowAttribute(g_hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof caption);

  // Where it was last closed (Windows pulls it onto a screen if that one is gone), still hidden.
  const std::string place = g_dir.empty() ? std::string() : ReadAll(g_dir + L"\\window.bin");
  WINDOWPLACEMENT wp{};
  if (place.size() == sizeof wp) std::memcpy(&wp, place.data(), sizeof wp);
  if (wp.length == sizeof wp) {
    g_showMax = wp.showCmd == SW_SHOWMAXIMIZED;
    wp.showCmd = SW_HIDE;
    wp.flags = 0;
    SetWindowPlacement(g_hwnd, &wp);
  }

  TrayAdd();
  if (!g_test && Autostart()) SetAutostart(true);  // follows the exe if it was moved
  g_hotkeyOk = g_test || RegisterShortcut(g_cfg.hotMods, g_cfg.hotVk);
  TrayUpdate();
  if (g_capture) AddClipboardFormatListener(g_hwnd);
  g_lastSeq = GetClipboardSequenceNumber();  // what was there before isn't recorded
  StartView();
  if (!trayOnly) ShowMain();

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return (int)msg.wParam;
}
