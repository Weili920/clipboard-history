// Checks the pure functions of src/ui.html: the code between its "core" and "page" marker lines,
// and that the page, main.cpp and core.h agree (words, toast keys, key names).
// Run: node tests/core.test.js
'use strict';
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert/strict');

const src = name => fs.readFileSync(path.join(__dirname, '..', 'src', name), 'utf8');
const html = src('ui.html'), mainCpp = src('main.cpp'), coreH = src('core.h');
const from = html.indexOf('// ---------- core (pure: no DOM) ----------');
const to = html.indexOf('// ---------- page ----------');
assert.ok(from > 0 && to > from, 'marker lines not found in src/ui.html');
const ctx = vm.createContext({});
vm.runInContext(html.slice(from, to), ctx);
const get = name => vm.runInContext(name, ctx);

let failed = 0, passed = 0;
function test(name, fn) {
  try {
    fn();
    passed++;
  } catch (e) {
    failed++;
    console.log(`FAIL ${name}\n  ${e.message.split('\n').join('\n  ')}`);
  }
}

const WORDS = get('WORDS'), setLanguage = get('setLanguage'), tr = get('tr');
const plain = v => JSON.parse(JSON.stringify(v));  // objects from the vm context, for deepEqual

test('both languages have the same words', () => {
  assert.deepEqual(Object.keys(WORDS['zh-TW']).sort(), Object.keys(WORDS.en).sort());
});

test('every data-t, data-ph and data-tip key exists', () => {
  for (const m of html.matchAll(/data-(?:t|ph|tip)="([^"]+)"/g)) assert.ok(WORDS.en[m[1]] !== undefined, m[1]);
});

test('every tr() key in the page exists', () => {
  for (const m of html.matchAll(/\btr\('([^']+)'/g)) assert.ok(WORDS.en[m[1]] !== undefined, m[1]);
});

test("every toast main.cpp sends has words", () => {
  const keys = [...mainCpp.matchAll(/Toast\("([^"]+)"\)/g)].map(m => m[1]);
  assert.ok(keys.length >= 4, 'no Toast calls found');
  for (const k of keys) assert.ok(WORDS.en[k] !== undefined, k);
});

test('words with something in them', () => {
  assert.equal(tr('minAgo', 5), '5 min ago');
  setLanguage('zh-TW');
  assert.equal(tr('minAgo', 5), '5 分鐘前');
  assert.equal(tr('noMatchText', 'abc'), '歷史裡沒有「abc」。');
  setLanguage('fr');
  assert.equal(tr('minAgo', 5), '5 min ago');
  assert.equal(tr('nope'), 'nope');
  setLanguage('en');
});

test('key names match core.h', () => {
  const keyName = get('keyName');
  const body = coreH.slice(coreH.indexOf('inline std::string KeyName'), coreH.indexOf('inline std::string HotkeyName'));
  const cases = [...body.matchAll(/case (0x[0-9A-F]+): return "((?:[^"\\]|\\.)*)";/g)];
  assert.ok(cases.length > 20, 'KeyName cases not found');
  for (const [, vk, name] of cases) assert.equal(keyName(Number(vk)), JSON.parse(`"${name}"`), vk);
  assert.equal(keyName(0x41), 'A');
  assert.equal(keyName(0x39), '9');
  assert.equal(keyName(0x70), 'F1');
  assert.equal(keyName(0x87), 'F24');
  assert.equal(keyName(0x63), 'Num 3');
  assert.equal(keyName(0xFE), 'Key 0xFE');
});

test('shortcut names and checks', () => {
  const hotkeyName = get('hotkeyName'), validHotkey = get('validHotkey');
  assert.equal(hotkeyName(9, 86), 'Win+Alt+V');
  assert.equal(hotkeyName(15, 0xC0), 'Win+Ctrl+Alt+Shift+`');
  assert.equal(hotkeyName(6, 0x20), 'Ctrl+Shift+Space');
  assert.ok(validHotkey(9, 86) && validHotkey(2, 86) && validHotkey(0, 0x78));
  assert.ok(!validHotkey(4, 86) && !validHotkey(0, 86) && !validHotkey(2, 0x11) && !validHotkey(16, 86) && !validHotkey(2, 0x5B));
  // the default in core.h is what the page calls it
  assert.match(coreH, /unsigned hotMods = kWin \| kAlt, hotVk = 'V';/);
});

test('the shortcut keys offered are valid with Ctrl and named', () => {
  const keyChoices = get('keyChoices'), validHotkey = get('validHotkey'), keyName = get('keyName');
  const keys = keyChoices();
  assert.ok(keys.length >= 26 + 10 + 12);
  for (const [vk, name] of keys) {
    assert.ok(validHotkey(2, vk), name);
    assert.equal(keyName(vk), name);
  }
  assert.equal(new Set(keys.map(k => k[0])).size, keys.length);
});

test('times', () => {
  const ago = get('ago');
  const now = new Date(2026, 11, 17, 15, 30).getTime();
  assert.equal(ago(now - 10e3, now), 'just now');
  assert.equal(ago(now + 5e3, now), 'just now');  // a clock that moved back
  assert.equal(ago(now - 5 * 60e3, now), '5 min ago');
  assert.equal(ago(now - 3 * 3600e3, now), '3 h ago');
  assert.equal(ago(new Date(2026, 11, 16, 23, 0).getTime(), now), 'yesterday');
  assert.equal(ago(new Date(2026, 11, 16, 1, 0).getTime(), now), 'yesterday');
  assert.equal(ago(new Date(2026, 2, 4, 9, 0).getTime(), now), '3/4');
  assert.equal(ago(new Date(2025, 2, 4, 9, 0).getTime(), now), '2025/3/4');
  // 00:30 today, two hours after 22:30 yesterday: still "yesterday" for the earlier one
  const early = new Date(2026, 11, 17, 0, 30).getTime();
  assert.equal(ago(new Date(2026, 11, 16, 22, 30).getTime(), early), 'yesterday');
  setLanguage('zh-TW');
  assert.equal(ago(now - 2 * 3600e3, now), '2 小時前');
  assert.equal(ago(new Date(2026, 11, 16, 9).getTime(), now), '昨天');
  setLanguage('en');
});

const items = [
  { id: 6, k: 't', t: 6, p: 0, a: 'chrome.exe', x: 'Hello World\nsecond line', n: 24, r: 1, w: 0, h: 0 },
  { id: 5, k: 'i', t: 5, p: 1, a: 'SnippingTool.exe', x: '', n: 0, r: 0, w: 800, h: 600 },
  { id: 4, k: 'f', t: 4, p: 0, a: 'explorer.exe', x: 'C:\\Users\\me\\report.docx\nD:\\photos\\cat.png', n: 30, r: 0, w: 0, h: 0 },
  { id: 3, k: 't', t: 3, p: 1, a: '', x: '台北市信義區 110', n: 10, r: 0, w: 0, h: 0 },
  { id: 2, k: 't', t: 2, p: 0, a: 'code.exe', x: 'const x = 1;', n: 12, r: 0, w: 0, h: 0 },
];

test('search', () => {
  const matches = get('matches');
  assert.ok(matches(items[0], ''));
  assert.ok(matches(items[0], '   '));
  assert.ok(matches(items[0], 'hello'));
  assert.ok(matches(items[0], 'WORLD hello'));    // every word, any order, case ignored
  assert.ok(!matches(items[0], 'hello mars'));
  assert.ok(matches(items[0], 'chrome'));         // the app
  assert.ok(matches(items[1], 'picture'));        // the kind, in both languages
  assert.ok(matches(items[1], '圖片'));
  assert.ok(matches(items[2], 'report'));         // a path
  assert.ok(matches(items[2], '檔案'));
  assert.ok(matches(items[3], '信義'));
  assert.ok(!matches(items[3], 'picture'));
});

test('arranging: pinned first, then the rest, each newest first', () => {
  const arrange = get('arrange');
  const all = plain(arrange(items, ''));
  assert.deepEqual(all.pinned.map(i => i.id), [5, 3]);
  assert.deepEqual(all.recent.map(i => i.id), [6, 4, 2]);
  const some = plain(arrange(items, 'o'));
  assert.deepEqual(some.pinned.map(i => i.id), [5]);  // SnippingTool; 3 has no "o"
  assert.deepEqual(some.recent.map(i => i.id), [6, 4, 2]);
  assert.deepEqual(plain(arrange([], 'x')), { pinned: [], recent: [] });
});

test('moving the selection', () => {
  const moveSel = get('moveSel');
  assert.equal(moveSel(items, 6, 1), 5);
  assert.equal(moveSel(items, 6, -1), 6);
  assert.equal(moveSel(items, 2, 1), 2);
  assert.equal(moveSel(items, 5, 5), 2);
  assert.equal(moveSel(items, 99, 1), 6);
  assert.equal(moveSel([], 1, 1), null);
});

test('preview text', () => {
  const previewText = get('previewText');
  assert.equal(previewText('\r\n  \r\n\tcode\r\nmore  \r\n\r\n', 100), '\tcode\nmore');
  assert.equal(previewText('abcdef', 3), 'abc…');
  assert.equal(previewText('', 3), '');
  assert.equal(previewText(undefined, 3), '');
});

test('file lists', () => {
  const fileList = get('fileList');
  assert.deepEqual(plain(fileList('C:\\a\\b.txt\nD:\\\n\\\\server\\share\\x y.png\nrel')), [
    { name: 'b.txt', dir: 'C:\\a' },
    { name: 'D:\\', dir: '' },
    { name: 'x y.png', dir: '\\\\server\\share' },
    { name: 'rel', dir: '' },
  ]);
  assert.deepEqual(plain(fileList('')), []);
});

test('counts and labels', () => {
  const countText = get('countText'), appLabel = get('appLabel');
  assert.equal(countText(1, 0), '1 item');
  assert.equal(countText(1200, 0), '1,200 items');
  assert.equal(countText(12, 3), '12 items · 3 pinned');
  assert.equal(countText(1, 1), '1 item · 1 pinned');
  const clearText = get('clearText');
  assert.equal(clearText(1), '1 unpinned item will be deleted. Pinned items stay.');
  assert.equal(clearText(1200), '1,200 unpinned items will be deleted. Pinned items stay.');
  assert.equal(appLabel('Chrome.EXE'), 'Chrome');
  assert.equal(appLabel(''), '');
});

test('settings the dialog sends', () => {
  const excludeSetting = get('excludeSetting'), excludeLines = get('excludeLines'), clampItems = get('clampItems'), prefsText = get('prefsText');
  assert.equal(excludeSetting(' KeePass.exe \r\n\r\nbw\n'), 'KeePass.exe|bw');
  assert.equal(excludeSetting(''), '');
  assert.equal(excludeLines('a.exe|b.exe'), 'a.exe\nb.exe');
  assert.equal(excludeLines(''), '');
  assert.equal(clampItems('5'), 10);
  assert.equal(clampItems('99999'), 5000);
  assert.equal(clampItems('250.4'), 250);
  assert.equal(clampItems(''), 200);
  assert.equal(clampItems('x'), 200);
  assert.equal(prefsText({ maxItems: '300', autoPaste: true, images: false, exclude: 'a.exe\nb' }),
    'maxItems=300\nautoPaste=1\nimages=0\nexclude=a.exe|b');
  // core.h's ApplyPrefs reads every key the page sends
  for (const key of ['maxItems', 'autoPaste', 'images', 'exclude']) assert.ok(coreH.includes(`k == "${key}"`), key);
});

test('every verb the page sends is handled in main.cpp', () => {
  const page = html.slice(to);
  const verbs = new Set([...page.matchAll(/send\((?:\(e\.shiftKey \? )?'([a-z]+)[:']/g)].map(m => m[1]));
  for (const m of page.matchAll(/send\(`([a-z]+):/g)) verbs.add(m[1]);
  for (const v of ['ready', 'paste', 'plain', 'pin', 'delete', 'clear', 'record', 'prefs', 'hotkey', 'autostart', 'hide', 'stay', 'quit', 'lang'])
    assert.ok(verbs.has(v), 'page never sends ' + v);
  for (const v of verbs) assert.ok(mainCpp.includes(`verb == "${v}"`), 'main.cpp ignores ' + v);
});

console.log(`${passed} passed, ${failed} failed`);
process.exitCode = failed ? 1 : 0;
