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

static Item Text(long long id, std::string text, long long time = 0, bool pinned = false) {
  Item it;
  it.id = id;
  it.kind = 't';
  it.text = std::move(text);
  it.time = time;
  it.pinned = pinned;
  return it;
}

static std::string Ids(const std::vector<Item>& list) {
  std::string s;
  for (const Item& it : list) s += (s.empty() ? "" : ",") + std::to_string(it.id);
  return s;
}

// A packed DIB: a 40-byte header, then `extra` (masks or palette), then the rows.
static std::string Dib(int w, int h, int bpp, uint32_t comp, const std::string& extra, const std::string& rows,
                       uint32_t used = 0) {
  std::string o(40, '\0');
  const auto put = [&](size_t at, uint32_t v) {
    for (int i = 0; i < 4; i++) o[at + i] = (char)(v >> (8 * i));
  };
  put(0, 40);
  put(4, (uint32_t)w);
  put(8, (uint32_t)h);
  o[12] = 1;
  o[14] = (char)bpp;
  put(16, comp);
  put(32, used);
  return o + extra + rows;
}

static std::string Bytes(std::initializer_list<int> b) {
  std::string s;
  for (int v : b) s += (char)v;
  return s;
}

static bool Px(const Image& im, int x, int y, int b, int g, int r, int a) {
  const uint8_t* p = &im.px[((size_t)y * im.w + x) * 4];
  return p[0] == b && p[1] == g && p[2] == r && p[3] == a;
}

int main() {
  // ---------- basics ----------
  CHECK(J("a\"b\\c\n\x01") == "\"a\\\"b\\\\c\\n\\u0001\"");
  CHECK(J("中文") == "\"中文\"");
  CHECK(Trim("  x \r\n") == "x");
  CHECK(Lines("a\nb").size() == 2 && Lines("").empty());
  CHECK(CutUtf8("ab中", 4) == "ab" && CutUtf8("ab中", 5) == "ab中" && CutUtf8("abc", 9) == "abc");
  CHECK(CountChars("a中b") == 3);
  long long n = 0;
  CHECK(ParseNum("123", n) && n == 123 && !ParseNum("-1", n) && !ParseNum("", n) && !ParseNum("1 ", n));
  uint64_t h = 0;
  CHECK(Hex64(0xabc) == "0000000000000abc" && ParseHex64(Hex64(0xfedcba9876543210ull), h) && h == 0xfedcba9876543210ull);
  CHECK(!ParseHex64("xyz", h) && !ParseHex64("", h));

  // ---------- shortcut ----------
  CHECK(ValidHotkey(kWin | kAlt, 'V') && ValidHotkey(kCtrl | kShift, 'V') && ValidHotkey(0, 0x78 /* F9 */));
  CHECK(!ValidHotkey(kShift, 'V') && !ValidHotkey(0, 'V') && !ValidHotkey(kCtrl, 0x11) && !ValidHotkey(16, 'V'));
  CHECK(HotkeyName(kWin | kAlt, 'V') == "Win+Alt+V");
  CHECK(HotkeyName(kCtrl | kShift | kAlt | kWin, 0xC0) == "Win+Ctrl+Alt+Shift+`");
  CHECK(HotkeyName(kCtrl, 0x70) == "Ctrl+F1" && HotkeyName(kCtrl, 0x20) == "Ctrl+Space" && HotkeyName(kAlt, 0xFE) == "Alt+Key 0xFE");

  // ---------- apps not recorded ----------
  CHECK(CleanExclude(" KeePass.exe ,keepass.EXE\n1Password\r\n\nC:\\Apps\\bw.exe|") == "KeePass.exe|1Password.exe|bw.exe");
  CHECK(CleanExclude("") == "" && CleanExclude("|,\n") == "");
  CHECK(ExeExcluded("keepass.exe", "KeePass") && ExeExcluded("KEEPASS.EXE", "a.exe|keepass.exe"));
  CHECK(!ExeExcluded("keepassxc.exe", "KeePass") && !ExeExcluded("", "KeePass") && !ExeExcluded("x.exe", ""));

  // ---------- settings ----------
  const Settings d = LoadSettings("");
  CHECK(d.lang == "auto" && d.hotMods == (kWin | kAlt) && d.hotVk == 'V' && d.maxItems == 200 && d.autoPaste && d.images &&
        d.record && !d.trayTip && ExeExcluded("KeePassXC.exe", d.exclude));
  CHECK(LoadSettings("lang=zh-TW\r\n").lang == "zh-TW" && LoadSettings("lang=fr").lang == "auto");
  CHECK(LoadSettings("hotkey=6,86").hotMods == 6 && LoadSettings("hotkey=6,86").hotVk == 86);
  CHECK(LoadSettings("hotkey=4,86").hotMods == (kWin | kAlt));  // Shift+V alone: refused, default kept
  CHECK(LoadSettings("maxItems=3").maxItems == kMinItems && LoadSettings("maxItems=99999").maxItems == kMaxItems &&
        LoadSettings("maxItems=x").maxItems == 200);
  CHECK(LoadSettings("exclude=").exclude.empty());  // the user cleared the list: it stays empty
  {
    Settings s;
    s.lang = "en";
    s.hotMods = kCtrl | kShift;
    s.hotVk = 'H';
    s.maxItems = 50;
    s.autoPaste = false;
    s.images = false;
    s.record = false;
    s.trayTip = true;
    s.exclude = "a.exe|b.exe";
    const Settings t = LoadSettings(SaveSettings(s));
    CHECK(t.lang == "en" && t.hotMods == s.hotMods && t.hotVk == 'H' && t.maxItems == 50 && !t.autoPaste && !t.images &&
          !t.record && t.trayTip && t.exclude == "a.exe|b.exe");
    Settings p = s;
    ApplyPrefs(p, "maxItems=300\nautoPaste=1\nimages=1\nexclude=c\nlang=zh-TW\nrecord=1\nhotkey=8,65");
    CHECK(p.maxItems == 300 && p.autoPaste && p.images && p.exclude == "c.exe");
    CHECK(p.lang == "en" && !p.record && p.hotVk == 'H');  // the dialog doesn't change these this way
  }

  // ---------- items.txt ----------
  {
    std::vector<Item> list;
    Item a = Text(3, "hello\nworld", 1000, true);
    a.app = "notepad.exe";
    a.html = "Version:0.9\r\nStartHTML:1\r\n<b>x</b>";
    a.rtf = "{\\rtf1 x}";
    Item b;
    b.id = 7, b.kind = 'i', b.time = 2000, b.w = 640, b.h = 480, b.sum = 0x1234abcdull, b.file = 5555;
    Item c = Text(9, "C:\\a b.txt\nD:\\中文.png", 3000);
    c.kind = 'f';
    Item e = Text(10, "", 4000);  // empty text survives too
    list = {a, b, c, e};
    const std::string saved = SaveItems(list);
    const std::vector<Item> back = LoadItems(saved);
    CHECK(back.size() == 4 && Ids(back) == "3,7,9,10");
    if (back.size() == 4) {
      CHECK(back[0].text == a.text && back[0].html == a.html && back[0].rtf == a.rtf && back[0].app == "notepad.exe" &&
            back[0].pinned && back[0].time == 1000 && back[0].kind == 't');
      CHECK(back[1].kind == 'i' && back[1].w == 640 && back[1].h == 480 && back[1].sum == 0x1234abcdull && back[1].file == 5555);
      CHECK(back[2].kind == 'f' && back[2].text == c.text && !back[2].pinned);
      CHECK(back[3].text.empty());
    }
    // cut short: what came before stays
    CHECK(Ids(LoadItems(saved.substr(0, saved.size() - 3))) == "3,7,9");
    CHECK(LoadItems("other file\n").empty() && LoadItems("").empty());
    // a broken record stops the reading
    CHECK(Ids(LoadItems(std::string(kItemsMagic) + "\n1 t 0 0 0 0 0 0 0 1 0 0\nx\n2 q 0 0 0 0 0 0 0 1 0 0\ny\n")) == "1");
    // a repeated id is skipped
    CHECK(Ids(LoadItems(std::string(kItemsMagic) + "\n1 t 0 0 0 0 0 0 0 1 0 0\nx\n1 t 0 0 0 0 0 0 0 1 0 0\ny\n")) == "1");
    // a length past the end
    CHECK(LoadItems(std::string(kItemsMagic) + "\n1 t 0 0 0 0 0 0 0 99 0 0\nx\n").empty());
    // Windows line end on the magic line is fine
    CHECK(Ids(LoadItems(std::string(kItemsMagic) + "\r\n1 t 0 0 0 0 0 0 0 1 0 0\nx\n")) == "1");
  }

  // ---------- the history's rules ----------
  {
    std::vector<Item> list;
    CHECK(AddItem(list, Text(1, "a", 10)));
    CHECK(AddItem(list, Text(2, "b", 20)));
    CHECK(Ids(list) == "2,1" && NextId(list) == 3);
    // the same text again: the old item moves up, keeps its id and pin, takes the new time and formatting
    list[1].pinned = true;
    Item again = Text(3, "a", 30);
    again.html = "<b>a</b>";
    again.app = "word.exe";
    CHECK(!AddItem(list, again));
    CHECK(Ids(list) == "1,2" && list[0].time == 30 && list[0].pinned && list[0].html == "<b>a</b>" && list[0].app == "word.exe");
    // "a " is different text
    CHECK(AddItem(list, Text(4, "a ", 40)) && Ids(list) == "4,1,2");
    // pictures are the same by size and pixels
    Item p1;
    p1.id = 5, p1.kind = 'i', p1.w = 2, p1.h = 2, p1.sum = 99, p1.file = 100;
    CHECK(AddItem(list, p1));
    Item p2 = p1;
    p2.id = 6, p2.file = 0, p2.time = 60;
    CHECK(!AddItem(list, p2) && list[0].id == 5 && list[0].file == 100 && list[0].time == 60);
    p2.w = 4;
    CHECK(AddItem(list, p2));
    // text and files with the same text are different
    Item f = Text(7, "a", 70);
    f.kind = 'f';
    CHECK(AddItem(list, f));
    CHECK(Touch(list, 4, 80) && list[0].id == 4 && list[0].time == 80 && !Touch(list, 99, 1));
    CHECK(FindItem(list, 2) && !FindItem(list, 42));
    CHECK(RemoveItem(list, 2) && !RemoveItem(list, 2));
  }
  {
    // a deleted item's id isn't given out again while the app runs: the page would show the
    // deleted picture for the new one ("<id>.t.png" is an image it has loaded already)
    std::vector<Item> list{Text(2, "b", 20), Text(1, "a", 10)};
    CHECK(NextId(list, 0) == 3 && NextId(list, 2) == 3);
    CHECK(RemoveItem(list, 2) && NextId(list, 2) == 3);
    CHECK(ClearUnpinned(list).size() == 1 && NextId(list, 2) == 3 && NextId(list, 7) == 8);
    CHECK(NextId({}, 0) == 1);
  }
  {
    // trimming: the oldest unpinned go first; pins never
    std::vector<Item> list;
    for (int i = 1; i <= 6; i++) AddItem(list, Text(i, std::string(1, (char)('a' + i)), i, i == 1 || i == 4));
    CHECK(Ids(list) == "6,5,4,3,2,1");
    const std::vector<long long> gone = TrimItems(list, 2, 1 << 30);
    CHECK(Ids(list) == "6,5,4,1" && gone.size() == 2 && gone[0] == 3 && gone[1] == 2);
    CHECK(TrimItems(list, 2, 1 << 30).empty());
    // by size: 4 one-byte items, 3 bytes allowed: the oldest unpinned (5) goes
    const std::vector<long long> big = TrimItems(list, 100, 3);
    CHECK(Ids(list) == "6,4,1" && big.size() == 1 && big[0] == 5);
    // all pinned: nothing can go, even over the size
    list[0].pinned = true;
    CHECK(TrimItems(list, 0, 0).empty() && list.size() == 3);
    list[0].pinned = false;
    const std::vector<long long> cleared = ClearUnpinned(list);
    CHECK(Ids(list) == "4,1" && cleared.size() == 1 && cleared[0] == 6);
  }
  {
    // the page's JSON
    std::vector<Item> list{Text(1, "a\"b", 5, true)};
    list[0].app = "x.exe";
    list[0].html = "h";
    CHECK(ItemsJson(list) == "[{\"id\":1,\"k\":\"t\",\"t\":5,\"p\":1,\"a\":\"x.exe\",\"x\":\"a\\\"b\",\"n\":3,\"r\":1,\"w\":0,\"h\":0}]");
    list[0].text = "中文字";
    CHECK(ItemsJson(list, 4).find("\"x\":\"中\",\"n\":3") != std::string::npos);
    CHECK(ItemsJson({}) == "[]");
  }

  // ---------- pictures ----------
  {
    Image im;
    // 32 bits, BI_RGB, bottom-up, alpha all zero: opaque
    const std::string rows32 = Bytes({1, 2, 3, 0, 4, 5, 6, 0,  /* bottom row */ 7, 8, 9, 0, 10, 11, 12, 0});
    std::string dib = Dib(2, 2, 32, 0, "", rows32);
    CHECK(DibToImage((const uint8_t*)dib.data(), dib.size(), im) && im.w == 2 && im.h == 2);
    CHECK(Px(im, 0, 0, 7, 8, 9, 255) && Px(im, 1, 1, 4, 5, 6, 255));
    // with alpha somewhere it is kept
    const std::string rowsA = Bytes({1, 2, 3, 128, 4, 5, 6, 0, 7, 8, 9, 255, 10, 11, 12, 0});
    dib = Dib(2, 2, 32, 0, "", rowsA);
    CHECK(DibToImage((const uint8_t*)dib.data(), dib.size(), im) && Px(im, 0, 1, 1, 2, 3, 128) && Px(im, 1, 0, 10, 11, 12, 0));
    // top-down (negative height)
    dib = Dib(2, -2, 32, 0, "", rows32);
    CHECK(DibToImage((const uint8_t*)dib.data(), dib.size(), im) && Px(im, 0, 0, 1, 2, 3, 255));
    // 24 bits: rows padded to 4 bytes
    dib = Dib(1, 2, 24, 0, "", Bytes({10, 20, 30, 0, 40, 50, 60, 0}));
    CHECK(DibToImage((const uint8_t*)dib.data(), dib.size(), im) && Px(im, 0, 0, 40, 50, 60, 255) && Px(im, 0, 1, 10, 20, 30, 255));
    // 16 bits 565 with BI_BITFIELDS masks after the 40-byte header
    const std::string masks565 = Bytes({0, 0xF8, 0, 0, 0xE0, 0x07, 0, 0, 0x1F, 0, 0, 0});
    dib = Dib(2, 1, 16, 3, masks565, Bytes({0x00, 0xF8, 0x1F, 0x00}));  // red, blue
    CHECK(DibToImage((const uint8_t*)dib.data(), dib.size(), im) && Px(im, 0, 0, 0, 0, 255, 255) && Px(im, 1, 0, 255, 0, 0, 255));
    // 16 bits BI_RGB: 555
    dib = Dib(1, 1, 16, 0, "", Bytes({0xE0, 0x03, 0, 0}));  // green
    CHECK(DibToImage((const uint8_t*)dib.data(), dib.size(), im) && Px(im, 0, 0, 0, 255, 0, 255));
    // 8 bits with a palette of 2
    dib = Dib(3, 1, 8, 0, Bytes({1, 2, 3, 0, 9, 8, 7, 0}), Bytes({1, 0, 5, 0}), 2);
    CHECK(DibToImage((const uint8_t*)dib.data(), dib.size(), im) && Px(im, 0, 0, 9, 8, 7, 255) && Px(im, 1, 0, 1, 2, 3, 255) &&
          Px(im, 2, 0, 0, 0, 0, 255));  // index past the palette: black
    // 1 bit
    dib = Dib(3, 1, 1, 0, Bytes({0, 0, 0, 0, 255, 255, 255, 0}), Bytes({0xA0, 0, 0, 0}));
    CHECK(DibToImage((const uint8_t*)dib.data(), dib.size(), im) && Px(im, 0, 0, 255, 255, 255, 255) &&
          Px(im, 1, 0, 0, 0, 0, 255) && Px(im, 2, 0, 255, 255, 255, 255));
    // 4 bits
    dib = Dib(2, 1, 4, 0, Bytes({0, 0, 0, 0, 1, 1, 1, 0, 2, 2, 2, 0}), Bytes({0x21, 0, 0, 0}), 3);
    CHECK(DibToImage((const uint8_t*)dib.data(), dib.size(), im) && Px(im, 0, 0, 2, 2, 2, 255) && Px(im, 1, 0, 1, 1, 1, 255));
    // a V5 header (124 bytes) with BI_BITFIELDS and an alpha mask; masks repeated after it
    std::string v5(124, '\0');
    const auto put = [&](size_t at, uint32_t v) {
      for (int i = 0; i < 4; i++) v5[at + i] = (char)(v >> (8 * i));
    };
    put(0, 124), put(4, 1), put(8, 1), v5[12] = 1, v5[14] = 32, put(16, 3);
    put(40, 0x00FF0000), put(44, 0x0000FF00), put(48, 0x000000FF), put(52, 0xFF000000);
    std::string withV5 = v5 + Bytes({10, 20, 30, 40});
    CHECK(DibToImage((const uint8_t*)withV5.data(), withV5.size(), im) && Px(im, 0, 0, 10, 20, 30, 40));
    withV5 = v5 + Bytes({0, 0, 0xFF, 0, 0, 0xFF, 0, 0, 0xFF, 0, 0, 0}) + Bytes({10, 20, 30, 40});
    CHECK(DibToImage((const uint8_t*)withV5.data(), withV5.size(), im) && Px(im, 0, 0, 10, 20, 30, 40));
    // refused: cut short, compressed, zero size, too big, a header that isn't one
    dib = Dib(2, 2, 32, 0, "", rows32);
    CHECK(!DibToImage((const uint8_t*)dib.data(), dib.size() - 1, im));
    dib = Dib(2, 2, 32, 1 /* BI_RLE8 */, "", rows32);
    CHECK(!DibToImage((const uint8_t*)dib.data(), dib.size(), im));
    dib = Dib(0, 2, 32, 0, "", rows32);
    CHECK(!DibToImage((const uint8_t*)dib.data(), dib.size(), im));
    dib = Dib(20000, 20000, 32, 0, "", rows32);
    CHECK(!DibToImage((const uint8_t*)dib.data(), dib.size(), im));
    CHECK(!DibToImage((const uint8_t*)"abc", 3, im) && !DibToImage(nullptr, 0, im));

    // back to a DIB and in again
    Image src;
    src.w = 3, src.h = 2;
    for (int i = 0; i < 24; i++) src.px.push_back((uint8_t)(i * 10 + 1));
    const std::string out = ImageToDib(src);
    CHECK(out.size() == 40 + 24);
    Image round;
    CHECK(DibToImage((const uint8_t*)out.data(), out.size(), round) && round.w == 3 && round.h == 2 && round.px == src.px);
    CHECK(ImageToDib(Image{}).empty());

    // shrinking
    Image big;
    big.w = 4, big.h = 2;
    big.px.assign(32, 0);
    for (int x = 0; x < 4; x++)
      for (int y = 0; y < 2; y++) big.px[((size_t)y * 4 + x) * 4] = (uint8_t)(x < 2 ? 100 : 200), big.px[((size_t)y * 4 + x) * 4 + 3] = 255;
    const Image half = Shrink(big, 2, 2);
    CHECK(half.w == 2 && half.h == 1 && half.px[0] == 100 && half.px[4] == 200 && half.px[3] == 255);
    CHECK(Shrink(big, 10, 10).px == big.px);
    Image tall;
    tall.w = 1, tall.h = 1000;
    tall.px.assign(4000, 7);
    const Image t = Shrink(tall, 100, 100);
    CHECK(t.w == 1 && t.h == 100 && t.px[0] == 7);

    // hashing: same pixels same sum; a size or a pixel changes it
    Image other = src;
    CHECK(HashImage(other) == HashImage(src));
    other.px[5]++;
    CHECK(HashImage(other) != HashImage(src));
    other = src;
    other.w = 2, other.h = 3;
    CHECK(HashImage(other) != HashImage(src));
  }

  // ---------- clipboard formats ----------
  CHECK(SkipFormats({"HTML Format", "ExcludeClipboardContentFromMonitorProcessing"}) == "exclude");
  CHECK(SkipFormats({"clipboard viewer ignore"}) == "ignore");
  CHECK(SkipFormats({"HTML Format", "CanIncludeInClipboardHistory"}).empty() && SkipFormats({}).empty());
  const uint8_t zero[4] = {0, 0, 0, 0}, one[4] = {1, 0, 0, 0};
  CHECK(HistoryRefused(zero, 4) && !HistoryRefused(one, 4) && !HistoryRefused(zero, 2) && !HistoryRefused(nullptr, 4));
  {
    const std::string drop = DropFiles({L"C:\\a", L"中"});
    CHECK(drop.size() == 20 + (4 + 1 + 1 + 1 + 1) * sizeof(wchar_t));
    CHECK(drop[0] == 20 && drop[16] == 1);
    const wchar_t* names = reinterpret_cast<const wchar_t*>(drop.data() + 20);
    CHECK(std::wstring(names) == L"C:\\a" && std::wstring(names + 5) == L"中" && names[6] == 0 && names[7] == 0);
  }

  std::printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
