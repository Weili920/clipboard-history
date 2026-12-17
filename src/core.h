// Clipboard History's logic that needs no Windows: settings.txt and the JSON the page gets.
// tests/core_test.cpp checks it; keep anything testable here, away from main.cpp.
#pragma once
#include <cstdint>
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

// settings.txt: key=value lines. Unknown keys are ignored, so an older app reads a newer file.
// A new setting: add it to Settings, LoadSettings and SaveSettings (and the page).
struct Settings {
  std::string lang = "auto";  // auto (follow Windows), en or zh-TW
};

inline Settings LoadSettings(std::string_view text) {
  Settings s;
  for (auto line : Lines(text)) {
    line = Trim(line);
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) continue;
    const std::string_view k = Trim(line.substr(0, eq)), v = Trim(line.substr(eq + 1));
    if (k == "lang") s.lang = v == "en" || v == "zh-TW" ? std::string(v) : "auto";
  }
  return s;
}

inline std::string SaveSettings(const Settings& s) { return "lang=" + s.lang + "\n"; }

}  // namespace core
