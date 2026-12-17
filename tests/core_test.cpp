// Tests of src/core.h. Run from the repo root: powershell -ExecutionPolicy Bypass -File build.ps1 -Test
#include <cstdio>

#include "core.h"

static int g_fail = 0, g_pass = 0;

#define CHECK(...)                                                      \
  do {                                                                  \
    if (__VA_ARGS__) {                                                  \
      g_pass++;                                                         \
    } else {                                                            \
      g_fail++;                                                         \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
    }                                                                   \
  } while (0)

using namespace core;

static std::string J(std::string_view s) {
  std::string o;
  Json(o, s);
  return o;
}

int main() {
  CHECK(J("a\"b\\c\n\x01") == "\"a\\\"b\\\\c\\n\\u0001\"");
  CHECK(J("中文") == "\"中文\"");
  CHECK(Trim("  x \r\n") == "x");
  CHECK(Lines("a\nb").size() == 2 && Lines("").empty());

  CHECK(LoadSettings("").lang == "auto");
  CHECK(LoadSettings("lang=zh-TW\r\n").lang == "zh-TW");
  CHECK(LoadSettings("lang=fr").lang == "auto");
  CHECK(LoadSettings(SaveSettings({"en"})).lang == "en");
  CHECK(LoadSettings("junk\nother=1\nlang = en").lang == "en");

  std::printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
