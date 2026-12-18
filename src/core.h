// Clipboard History's logic that needs no Windows: settings.txt, the history file (items.txt), the
// history's rules (the same content moves to the top, pins stay, the oldest go), DIB pictures to
// pixels and back, the clipboard formats that say "don't record this", shortcut names, and the
// JSON the page gets. tests/core_test.cpp checks it; keep anything testable here, away from
// main.cpp and clip.h.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace core {

inline bool IsWs(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

inline std::string_view Trim(std::string_view s) {
  while (!s.empty() && IsWs(s.front())) s.remove_prefix(1);
  while (!s.empty() && IsWs(s.back())) s.remove_suffix(1);
  return s;
}

inline std::vector<std::string_view> Lines(std::string_view s) {
  std::vector<std::string_view> v;
  while (!s.empty()) {
    const size_t nl = s.find('\n');
    v.push_back(s.substr(0, nl));
    if (nl == std::string_view::npos) break;
    s.remove_prefix(nl + 1);
  }
  return v;
}

// Appends `s` as a JSON string. Bytes that aren't UTF-8 pass as they are; control characters
// are escaped.
inline void Json(std::string& o, std::string_view s) {
  static const char hex[] = "0123456789abcdef";
  o += '"';
  for (const char ch : s) {
    const unsigned char c = (unsigned char)ch;
    if (c == '"' || c == '\\') {
      o += '\\';
      o += ch;
    } else if (c == '\n') {
      o += "\\n";
    } else if (c == '\r') {
      o += "\\r";
    } else if (c == '\t') {
      o += "\\t";
    } else if (c < 0x20) {
      o += "\\u00";
      o += hex[c >> 4];
      o += hex[c & 15];
    } else {
      o += ch;
    }
  }
  o += '"';
}

inline std::string Lower(std::string_view s) {
  std::string o(s);
  for (char& c : o)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return o;
}

// The digits of `s` as a number; false for anything else (no sign, no spaces, at most 18 digits).
inline bool ParseNum(std::string_view s, long long& out) {
  if (s.empty() || s.size() > 18) return false;
  long long v = 0;
  for (const char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
  }
  out = v;
  return true;
}

inline std::string Hex64(uint64_t v) {
  static const char hex[] = "0123456789abcdef";
  std::string s(16, '0');
  for (int i = 15; i >= 0; i--, v >>= 4) s[i] = hex[v & 15];
  return s;
}

inline bool ParseHex64(std::string_view s, uint64_t& out) {
  if (s.empty() || s.size() > 16) return false;
  uint64_t v = 0;
  for (const char c : s) {
    const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (d < 0) return false;
    v = v << 4 | (uint64_t)d;
  }
  out = v;
  return true;
}

// `s` cut to at most `n` bytes without splitting a UTF-8 sequence.
inline std::string_view CutUtf8(std::string_view s, size_t n) {
  if (s.size() <= n) return s;
  while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
  return s.substr(0, n);
}

// Characters (code points) in UTF-8 text.
inline size_t CountChars(std::string_view s) {
  size_t n = 0;
  for (const char c : s)
    if (((unsigned char)c & 0xC0) != 0x80) n++;
  return n;
}

// ---------- limits ----------
constexpr int kMinItems = 10, kMaxItems = 5000, kDefaultItems = 200;
constexpr size_t kMaxText = 1 << 20;          // longer text (bytes of UTF-8) isn't recorded
constexpr size_t kMaxRich = 1 << 20;          // HTML or RTF longer than this is dropped; the text stays
constexpr long long kMaxBytes = 300ll << 20;  // all items together, picture files included
constexpr size_t kPreview = 6000;             // bytes of each text the page gets (and searches)
constexpr long long kMaxPixels = 40000000;    // bigger pictures aren't recorded

// ---------- shortcut ----------
// The modifier bits of RegisterHotKey (MOD_ALT, MOD_CONTROL, MOD_SHIFT, MOD_WIN).
constexpr unsigned kAlt = 1, kCtrl = 2, kShift = 4, kWin = 8;

inline bool IsModifierKey(unsigned vk) {
  return (vk >= 0x10 && vk <= 0x12) || vk == 0x5B || vk == 0x5C || (vk >= 0xA0 && vk <= 0xA5);
}

// A shortcut for all of Windows: a key with Ctrl, Alt or Win (Shift alone would take a letter
// away from typing), or F1-F24 with anything.
inline bool ValidHotkey(unsigned mods, unsigned vk) {
  if (mods > 15 || vk < 0x08 || vk > 0xFE || IsModifierKey(vk)) return false;
  return (mods & (kCtrl | kAlt | kWin)) != 0 || (vk >= 0x70 && vk <= 0x87);
}

inline std::string KeyName(unsigned vk) {
  if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, (char)vk);
  if (vk >= 0x70 && vk <= 0x87) return "F" + std::to_string(vk - 0x6F);
  if (vk >= 0x60 && vk <= 0x69) return "Num " + std::to_string(vk - 0x60);
  switch (vk) {
    case 0x08: return "Backspace";
    case 0x09: return "Tab";
    case 0x0D: return "Enter";
    case 0x13: return "Pause";
    case 0x1B: return "Esc";
    case 0x20: return "Space";
    case 0x21: return "Page Up";
    case 0x22: return "Page Down";
    case 0x23: return "End";
    case 0x24: return "Home";
    case 0x25: return "Left";
    case 0x26: return "Up";
    case 0x27: return "Right";
    case 0x28: return "Down";
    case 0x2C: return "Print Screen";
    case 0x2D: return "Insert";
    case 0x2E: return "Delete";
    case 0xBA: return ";";
    case 0xBB: return "=";
    case 0xBC: return ",";
    case 0xBD: return "-";
    case 0xBE: return ".";
    case 0xBF: return "/";
    case 0xC0: return "`";
    case 0xDB: return "[";
    case 0xDC: return "\\";
    case 0xDD: return "]";
    case 0xDE: return "'";
  }
  static const char hex[] = "0123456789ABCDEF";
  return std::string("Key 0x") + hex[(vk >> 4) & 15] + hex[vk & 15];
}

// "Win+Alt+V". src/ui.html's hotkeyName says the same.
inline std::string HotkeyName(unsigned mods, unsigned vk) {
  std::string s;
  if (mods & kWin) s += "Win+";
  if (mods & kCtrl) s += "Ctrl+";
  if (mods & kAlt) s += "Alt+";
  if (mods & kShift) s += "Shift+";
  return s + KeyName(vk);
}

// ---------- apps not recorded ----------
// The exe names in `s` (split by '|', ',' or new lines), trimmed, folders taken off, ".exe" added
// where it's missing, without repeats (case ignored), at most 50: joined by '|', which no file
// name has.
inline std::string CleanExclude(std::string_view s) {
  std::vector<std::string> seen;
  std::string out;
  size_t i = 0;
  while (i <= s.size()) {
    size_t j = s.find_first_of("|,\n", i);
    if (j == std::string_view::npos) j = s.size();
    std::string_view part = Trim(s.substr(i, j - i));
    i = j + 1;
    const size_t slash = part.find_last_of("\\/");
    if (slash != std::string_view::npos) part = Trim(part.substr(slash + 1));
    if (part.empty() || part.size() > 100) continue;
    std::string name(part), low = Lower(part);
    if (low.size() < 5 || low.compare(low.size() - 4, 4, ".exe") != 0) {
      name += ".exe";
      low += ".exe";
    }
    if (std::find(seen.begin(), seen.end(), low) != seen.end()) continue;
    if (seen.size() >= 50) break;
    seen.push_back(low);
    if (!out.empty()) out += '|';
    out += name;
  }
  return out;
}

// Whether copies made by `exe` ("KeePass.exe") aren't recorded.
inline bool ExeExcluded(std::string_view exe, std::string_view list) {
  if (exe.empty()) return false;
  const std::string e = Lower(exe), clean = CleanExclude(list);
  std::string_view rest = clean;
  while (!rest.empty()) {
    const size_t bar = rest.find('|');
    if (Lower(rest.substr(0, bar)) == e) return true;
    if (bar == std::string_view::npos) break;
    rest.remove_prefix(bar + 1);
  }
  return false;
}

// ---------- settings ----------
// settings.txt: key=value lines. Unknown keys are ignored, so an older app reads a newer file.
// A new setting: add it to Settings, ApplyPrefs or LoadSettings, SaveSettings (and the page).
struct Settings {
  std::string lang = "auto";  // auto (follow Windows), en or zh-TW
  unsigned hotMods = kWin | kAlt, hotVk = 'V';
  int maxItems = kDefaultItems;  // unpinned items kept
  bool autoPaste = true;         // picked from the shortcut's list: pasted into the app, not only copied
  bool images = true;            // pictures are recorded
  bool record = true;            // false: paused, nothing is recorded
  bool trayTip = false;          // the "still running in the tray" note was shown
  std::string exclude = "KeePass.exe|KeePassXC.exe|1Password.exe|Bitwarden.exe";
};

// The settings the page's settings dialog sends ("key=value" lines); others stay as they are.
inline void ApplyPrefs(Settings& s, std::string_view text) {
  for (auto line : Lines(text)) {
    line = Trim(line);
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) continue;
    const std::string_view k = Trim(line.substr(0, eq)), v = Trim(line.substr(eq + 1));
    long long n = 0;
    if (k == "maxItems" && ParseNum(v, n)) s.maxItems = (int)std::clamp<long long>(n, kMinItems, kMaxItems);
    if (k == "autoPaste") s.autoPaste = v == "1";
    if (k == "images") s.images = v == "1";
    if (k == "exclude") s.exclude = CleanExclude(v);
  }
}

inline Settings LoadSettings(std::string_view text) {
  Settings s;
  ApplyPrefs(s, text);
  for (auto line : Lines(text)) {
    line = Trim(line);
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) continue;
    const std::string_view k = Trim(line.substr(0, eq)), v = Trim(line.substr(eq + 1));
    if (k == "lang") s.lang = v == "en" || v == "zh-TW" ? std::string(v) : "auto";
    if (k == "record") s.record = v != "0";
    if (k == "trayTip") s.trayTip = v == "1";
    if (k == "hotkey") {
      const size_t comma = v.find(',');
      long long m = 0, vk = 0;
      if (comma != std::string_view::npos && ParseNum(v.substr(0, comma), m) && ParseNum(v.substr(comma + 1), vk) &&
          ValidHotkey((unsigned)m, (unsigned)vk)) {
        s.hotMods = (unsigned)m;
        s.hotVk = (unsigned)vk;
      }
    }
  }
  return s;
}

inline std::string SaveSettings(const Settings& s) {
  return "lang=" + s.lang + "\nhotkey=" + std::to_string(s.hotMods) + "," + std::to_string(s.hotVk) +
         "\nmaxItems=" + std::to_string(s.maxItems) + "\nautoPaste=" + (s.autoPaste ? "1" : "0") +
         "\nimages=" + (s.images ? "1" : "0") + "\nrecord=" + (s.record ? "1" : "0") +
         "\ntrayTip=" + (s.trayTip ? "1" : "0") + "\nexclude=" + s.exclude + "\n";
}

// ---------- the history ----------
struct Item {
  long long id = 0;
  char kind = 't';     // t text, i picture, f files
  long long time = 0;  // last copied or pasted, ms since 1970
  bool pinned = false;
  int w = 0, h = 0;       // a picture's size
  uint64_t sum = 0;       // a picture's HashImage
  long long file = 0;     // bytes of a picture's PNG files (images\<id>.png and <id>.t.png)
  std::string app;        // the exe that copied it ("chrome.exe"), or empty
  std::string text;       // the text; files: their paths, one a line; a picture: empty
  std::string html;       // "HTML Format" as it was on the clipboard (CF_HTML, header and all)
  std::string rtf;        // "Rich Text Format"
  long long Bytes() const { return (long long)(app.size() + text.size() + html.size() + rtf.size()) + file; }
};

constexpr std::string_view kItemsMagic = "clipboard-history items 1";

// items.txt, newest first: a magic line, then for each item a line of numbers
//   id kind time pinned w h sum file appBytes textBytes htmlBytes rtfBytes
// followed by those bytes (app, text, html, rtf) and a new line.
inline std::string SaveItems(const std::vector<Item>& list) {
  std::string o(kItemsMagic);
  o += '\n';
  for (const Item& it : list) {
    o += std::to_string(it.id) + ' ' + it.kind + ' ' + std::to_string(it.time) + ' ' + (it.pinned ? '1' : '0') + ' ' +
         std::to_string(it.w) + ' ' + std::to_string(it.h) + ' ' + Hex64(it.sum) + ' ' + std::to_string(it.file) + ' ' +
         std::to_string(it.app.size()) + ' ' + std::to_string(it.text.size()) + ' ' + std::to_string(it.html.size()) + ' ' +
         std::to_string(it.rtf.size()) + '\n';
    o += it.app;
    o += it.text;
    o += it.html;
    o += it.rtf;
    o += '\n';
  }
  return o;
}

// Reads items.txt up to the first record that isn't whole (a file cut short keeps what came
// before). A repeated id is skipped.
inline std::vector<Item> LoadItems(std::string_view s) {
  std::vector<Item> list;
  const size_t nl = s.find('\n');
  if (nl == std::string_view::npos || Trim(s.substr(0, nl)) != kItemsMagic) return list;
  size_t pos = nl + 1;
  while (pos < s.size()) {
    const size_t end = s.find('\n', pos);
    if (end == std::string_view::npos) break;
    std::string_view head = s.substr(pos, end - pos), f[12];
    int n = 0;
    while (!head.empty() && n < 13) {
      const size_t sp = head.find(' ');
      if (n == 12) {
        n++;
        break;
      }
      f[n++] = head.substr(0, sp);
      head = sp == std::string_view::npos ? std::string_view() : head.substr(sp + 1);
    }
    if (n != 12) break;
    long long id, time, w, h, file, len[4];
    uint64_t sum;
    bool ok = ParseNum(f[0], id) && id > 0 && f[1].size() == 1 && std::string_view("tif").find(f[1][0]) != std::string_view::npos &&
              ParseNum(f[2], time) && (f[3] == "0" || f[3] == "1") && ParseNum(f[4], w) && w <= 100000 && ParseNum(f[5], h) &&
              h <= 100000 && ParseHex64(f[6], sum) && ParseNum(f[7], file);
    long long total = 0;
    for (int i = 0; ok && i < 4; i++) {
      ok = ParseNum(f[8 + i], len[i]) && len[i] <= (long long)s.size();
      total += ok ? len[i] : 0;
    }
    const size_t data = end + 1;
    if (!ok || data + (size_t)total >= s.size() || s[data + (size_t)total] != '\n') break;
    Item it;
    it.id = id;
    it.kind = f[1][0];
    it.time = time;
    it.pinned = f[3] == "1";
    it.w = (int)w;
    it.h = (int)h;
    it.sum = sum;
    it.file = file;
    size_t at = data;
    std::string* parts[4] = {&it.app, &it.text, &it.html, &it.rtf};
    for (int i = 0; i < 4; i++) {
      parts[i]->assign(s.substr(at, (size_t)len[i]));
      at += (size_t)len[i];
    }
    pos = at + 1;
    const bool repeat = std::any_of(list.begin(), list.end(), [&](const Item& o) { return o.id == id; });
    if (!repeat) list.push_back(std::move(it));
  }
  return list;
}

inline bool SameContent(const Item& a, const Item& b) {
  if (a.kind != b.kind) return false;
  if (a.kind == 'i') return a.sum == b.sum && a.w == b.w && a.h == b.h;
  return a.text == b.text;
}

// The id for a new item: above every item's and above `last`, the newest id given out since the
// app started. A deleted item's id isn't used again while the page is open: the page would show
// the deleted picture for the new one, as "<id>.t.png" is an image it has loaded already.
inline long long NextId(const std::vector<Item>& list, long long last = 0) {
  long long id = last;
  for (const Item& it : list) id = std::max(id, it.id);
  return id + 1;
}

inline Item* FindItem(std::vector<Item>& list, long long id) {
  for (Item& it : list)
    if (it.id == id) return &it;
  return nullptr;
}

// Puts a new copy at the top (index 0 is the newest). When the same content is there already,
// that item moves to the top instead, taking the new copy's time, app and formatting; its id,
// pin and picture files stay. True when `it` was added as a new item.
inline bool AddItem(std::vector<Item>& list, Item it) {
  for (size_t i = 0; i < list.size(); i++) {
    if (!SameContent(list[i], it)) continue;
    Item old = std::move(list[i]);
    list.erase(list.begin() + (ptrdiff_t)i);
    old.time = it.time;
    old.app = std::move(it.app);
    if (old.kind == 't') {
      old.html = std::move(it.html);
      old.rtf = std::move(it.rtf);
    }
    list.insert(list.begin(), std::move(old));
    return false;
  }
  list.insert(list.begin(), std::move(it));
  return true;
}

// Moves an item to the top with a new time: it was just put back on the clipboard.
inline bool Touch(std::vector<Item>& list, long long id, long long time) {
  for (size_t i = 0; i < list.size(); i++) {
    if (list[i].id != id) continue;
    Item it = std::move(list[i]);
    it.time = time;
    list.erase(list.begin() + (ptrdiff_t)i);
    list.insert(list.begin(), std::move(it));
    return true;
  }
  return false;
}

// Drops the oldest unpinned items: those past `maxUnpinned`, then more while all items together
// are over `maxBytes`. Returns the ids dropped (their picture files go too).
inline std::vector<long long> TrimItems(std::vector<Item>& list, int maxUnpinned, long long maxBytes) {
  std::vector<bool> drop(list.size());
  long long total = 0;
  int unpinned = 0;
  for (size_t i = 0; i < list.size(); i++) {
    if (!list[i].pinned && ++unpinned > maxUnpinned)
      drop[i] = true;
    else
      total += list[i].Bytes();
  }
  for (size_t i = list.size(); i-- > 0 && total > maxBytes;)
    if (!list[i].pinned && !drop[i]) {
      drop[i] = true;
      total -= list[i].Bytes();
    }
  std::vector<long long> gone;
  std::vector<Item> keep;
  for (size_t i = 0; i < list.size(); i++) {
    if (drop[i])
      gone.push_back(list[i].id);
    else
      keep.push_back(std::move(list[i]));
  }
  list.swap(keep);
  return gone;
}

inline bool RemoveItem(std::vector<Item>& list, long long id) {
  const auto it = std::find_if(list.begin(), list.end(), [&](const Item& o) { return o.id == id; });
  if (it == list.end()) return false;
  list.erase(it);
  return true;
}

// Removes every unpinned item; returns their ids.
inline std::vector<long long> ClearUnpinned(std::vector<Item>& list) {
  std::vector<long long> gone;
  for (const Item& it : list)
    if (!it.pinned) gone.push_back(it.id);
  list.erase(std::remove_if(list.begin(), list.end(), [](const Item& o) { return !o.pinned; }), list.end());
  return gone;
}

// The list for the page: [{id, k (kind), t (time), p (pinned), a (app), x (text, at most
// `preview` bytes), n (characters in all the text), r (has formatting), w, h}].
inline std::string ItemsJson(const std::vector<Item>& list, size_t preview = kPreview) {
  std::string o = "[";
  for (const Item& it : list) {
    if (o.size() > 1) o += ',';
    o += "{\"id\":" + std::to_string(it.id) + ",\"k\":\"" + it.kind + "\",\"t\":" + std::to_string(it.time) +
         ",\"p\":" + (it.pinned ? "1" : "0") + ",\"a\":";
    Json(o, it.app);
    o += ",\"x\":";
    Json(o, CutUtf8(it.text, preview));
    o += ",\"n\":" + std::to_string(CountChars(it.text)) + ",\"r\":" + (it.html.empty() && it.rtf.empty() ? "0" : "1") +
         ",\"w\":" + std::to_string(it.w) + ",\"h\":" + std::to_string(it.h) + "}";
  }
  return o + "]";
}

// ---------- pictures ----------
// Pixels as BGRA bytes, the top row first, with straight (not premultiplied) alpha.
struct Image {
  int w = 0, h = 0;
  std::vector<uint8_t> px;  // 4 * w * h
};

inline uint16_t U16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
inline uint32_t U32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// One channel of a pixel by its bit mask, scaled to 0-255.
struct Mask {
  uint32_t mask = 0, max = 0;
  int shift = 0;
};

inline Mask MakeMask(uint32_t m) {
  Mask r;
  r.mask = m;
  if (!m) return r;
  while (!((m >> r.shift) & 1)) r.shift++;
  r.max = m >> r.shift;
  return r;
}

inline uint8_t Channel(uint32_t v, const Mask& m) {
  if (!m.max) return 0;
  return (uint8_t)((uint64_t)((v & m.mask) >> m.shift) * 255 / m.max);
}

// A packed DIB (CF_DIB or CF_DIBV5: a BITMAPINFOHEADER, V4 or V5 header, masks, palette, then the
// rows) as pixels. Handles 1, 4, 8, 16, 24 and 32 bits a pixel, BI_RGB and BI_BITFIELDS, rows
// bottom-up and top-down. False for anything else (compressed, too big, cut short). A 32-bit
// picture whose alpha is zero everywhere is taken as opaque: that byte is often unused.
inline bool DibToImage(const uint8_t* p, size_t n, Image& out) {
  if (!p || n < 40) return false;
  const uint32_t hs = U32(p);
  if (hs < 40 || hs > n) return false;
  const int32_t w = (int32_t)U32(p + 4), h0 = (int32_t)U32(p + 8);
  const unsigned bpp = U16(p + 14);
  const uint32_t comp = U32(p + 16), used = U32(p + 32);
  if (w <= 0 || h0 == 0 || h0 == INT32_MIN) return false;
  const long long h = h0 < 0 ? -(long long)h0 : h0;
  if (w > 65535 || h > 65535 || (long long)w * h > kMaxPixels) return false;
  const bool fields = comp == 3 || comp == 6;  // BI_BITFIELDS, BI_ALPHABITFIELDS
  if (comp != 0 && !fields) return false;
  if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) return false;
  if (fields && bpp != 16 && bpp != 32) return false;
  size_t off = hs;
  uint32_t rm = 0, gm = 0, bm = 0, am = 0;
  if (fields) {
    if (hs >= 52) {
      rm = U32(p + 40), gm = U32(p + 44), bm = U32(p + 48);
      if (hs >= 56) am = U32(p + 52);
    } else {
      const size_t k = comp == 6 ? 16 : 12;
      if (n < off + k) return false;
      rm = U32(p + off), gm = U32(p + off + 4), bm = U32(p + off + 8);
      if (comp == 6) am = U32(p + off + 12);
      off += k;
    }
  } else if (bpp == 16) {
    rm = 0x7C00, gm = 0x03E0, bm = 0x001F;
  } else if (bpp == 32) {
    rm = 0xFF0000, gm = 0xFF00, bm = 0xFF, am = 0xFF000000;
  }
  const size_t stride = (((size_t)w * bpp + 31) / 32) * 4, data = stride * (size_t)h;
  const size_t pal = bpp <= 8 ? (used ? std::min<size_t>(used, 256) : (size_t)1 << bpp) : (used <= 256 ? used : 0);
  const uint8_t* palette = p + off;
  if (n < off + pal * 4) return false;
  off += pal * 4;
  // A V4 or V5 header with BI_BITFIELDS sometimes has its three masks again after it.
  if (fields && hs > 40 && n >= off + data + 12 && n - off - data == 12) off += 12;
  if (n < off + data) return false;
  out.w = w;
  out.h = (int)h;
  out.px.assign((size_t)w * (size_t)h * 4, 0);
  const Mask R = MakeMask(rm), G = MakeMask(gm), B = MakeMask(bm), A = MakeMask(am);
  const bool plain32 = bpp == 32 && rm == 0xFF0000 && gm == 0xFF00 && bm == 0xFF && (am == 0 || am == 0xFF000000);
  for (long long y = 0; y < h; y++) {
    const uint8_t* row = p + off + stride * (size_t)(h0 > 0 ? h - 1 - y : y);
    uint8_t* d = &out.px[(size_t)y * (size_t)w * 4];
    for (int x = 0; x < w; x++, d += 4) {
      if (plain32) {
        d[0] = row[x * 4], d[1] = row[x * 4 + 1], d[2] = row[x * 4 + 2];
        d[3] = am ? row[x * 4 + 3] : 255;
      } else if (bpp == 24) {
        d[0] = row[x * 3], d[1] = row[x * 3 + 1], d[2] = row[x * 3 + 2], d[3] = 255;
      } else if (bpp >= 16) {
        const uint32_t v = bpp == 16 ? U16(row + x * 2) : U32(row + x * 4);
        d[0] = Channel(v, B), d[1] = Channel(v, G), d[2] = Channel(v, R);
        d[3] = A.max ? Channel(v, A) : 255;
      } else {
        const unsigned i = bpp == 8 ? row[x] : bpp == 4 ? (row[x / 2] >> (x & 1 ? 0 : 4)) & 15 : (row[x / 8] >> (7 - x % 8)) & 1;
        if (i < pal) d[0] = palette[i * 4], d[1] = palette[i * 4 + 1], d[2] = palette[i * 4 + 2];
        d[3] = 255;
      }
    }
  }
  if (bpp == 32 && A.max) {
    bool any = false;
    for (size_t i = 3; i < out.px.size() && !any; i += 4) any = out.px[i] != 0;
    if (!any)
      for (size_t i = 3; i < out.px.size(); i += 4) out.px[i] = 255;
  }
  return true;
}

// The picture as CF_DIB: a BITMAPINFOHEADER, 32 bits a pixel, BI_RGB, rows bottom-up.
inline std::string ImageToDib(const Image& im) {
  if (im.w <= 0 || im.h <= 0 || im.px.size() != (size_t)im.w * im.h * 4) return {};
  std::string o(40 + im.px.size(), '\0');
  const auto put = [&](size_t at, uint32_t v) {
    for (int i = 0; i < 4; i++) o[at + i] = (char)(v >> (8 * i));
  };
  put(0, 40);
  put(4, (uint32_t)im.w);
  put(8, (uint32_t)im.h);
  o[12] = 1;   // planes
  o[14] = 32;  // bits a pixel
  put(20, (uint32_t)im.px.size());
  const size_t row = (size_t)im.w * 4;
  for (int y = 0; y < im.h; y++) std::memcpy(&o[40 + (size_t)(im.h - 1 - y) * row], &im.px[(size_t)y * row], row);
  return o;
}

// The picture made to fit in maxW x maxH (averaging the pixels each new one covers), or the same
// picture when it fits already.
inline Image Shrink(const Image& im, int maxW, int maxH) {
  if (im.w <= maxW && im.h <= maxH) return im;
  const double k = std::min((double)maxW / im.w, (double)maxH / im.h);
  Image o;
  o.w = std::max(1, (int)(im.w * k + 0.5));
  o.h = std::max(1, (int)(im.h * k + 0.5));
  o.px.resize((size_t)o.w * o.h * 4);
  for (int y = 0; y < o.h; y++) {
    const int y0 = (int)((long long)y * im.h / o.h), y1 = std::max(y0 + 1, (int)((long long)(y + 1) * im.h / o.h));
    for (int x = 0; x < o.w; x++) {
      const int x0 = (int)((long long)x * im.w / o.w), x1 = std::max(x0 + 1, (int)((long long)(x + 1) * im.w / o.w));
      uint64_t sum[4] = {};
      for (int sy = y0; sy < y1; sy++) {
        const uint8_t* s = &im.px[((size_t)sy * im.w + x0) * 4];
        for (int sx = x0; sx < x1; sx++, s += 4)
          for (int c = 0; c < 4; c++) sum[c] += s[c];
      }
      const uint64_t count = (uint64_t)(y1 - y0) * (x1 - x0);
      uint8_t* d = &o.px[((size_t)y * o.w + x) * 4];
      for (int c = 0; c < 4; c++) d[c] = (uint8_t)((sum[c] + count / 2) / count);
    }
  }
  return o;
}

// FNV-1a over the size and pixels: two copies of the same picture are one item.
inline uint64_t HashImage(const Image& im) {
  uint64_t h = 1469598103934665603ull;
  const auto mix = [&](uint8_t b) {
    h ^= b;
    h *= 1099511628211ull;
  };
  for (int i = 0; i < 4; i++) mix((uint8_t)(im.w >> (8 * i)));
  for (int i = 0; i < 4; i++) mix((uint8_t)(im.h >> (8 * i)));
  for (const uint8_t b : im.px) mix(b);
  return h;
}

// ---------- clipboard formats ----------
// Why a clipboard holding these registered formats isn't recorded, or "" to record it: password
// managers and other apps mark what shouldn't be kept with these.
inline std::string SkipFormats(const std::vector<std::string>& names) {
  for (const std::string& n : names) {
    const std::string l = Lower(n);
    if (l == "excludeclipboardcontentfrommonitorprocessing") return "exclude";
    if (l == "clipboard viewer ignore") return "ignore";
  }
  return "";
}

// CanIncludeInClipboardHistory holds a DWORD; 0 asks clipboard histories not to keep the content.
inline bool HistoryRefused(const uint8_t* p, size_t n) { return p && n >= 4 && U32(p) == 0; }

// CF_HDROP for these paths: a DROPFILES header (wide names), then each name ending in a zero,
// then one more zero.
inline std::string DropFiles(const std::vector<std::wstring>& paths) {
  std::string o(20, '\0');
  o[0] = 20;  // pFiles: where the names start
  o[16] = 1;  // fWide
  for (const std::wstring& p : paths) {
    o.append(reinterpret_cast<const char*>(p.data()), p.size() * sizeof(wchar_t));
    o.append(sizeof(wchar_t), '\0');
  }
  o.append(sizeof(wchar_t), '\0');
  return o;
}

}  // namespace core
