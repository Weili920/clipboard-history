# clipboard-history — plan

Clipboard History records what is copied on Windows (text with its formatting, pictures, files)
and puts it back from a list called up with a shortcut. Windows' own Win+V keeps 25 items and has
no search; this keeps hundreds, searches them, pins favorites and pastes as plain text. Everything
stays on the PC.

## v0.1 (2026-12-17)

### Running
- One copy at a time: starting it again shows the running copy's window.
- The first start shows the window; the close button hides it to the tray (the first time, a
  notification says it is still recording and names the shortcut). `--tray` (used by start with
  Windows) starts with the tray icon only.
- Tray icon: a click opens the window; its menu has Open, Pause / Resume recording, Quit. The
  tooltip shows the shortcut, or that recording is paused.
- Start with Windows: `HKCU\...\Run\ClipboardHistory` = `"<exe>" --tray`, set in Settings; it
  follows the exe if it was moved.
- The WebView2 is made at start and kept while the window is hidden, so the shortcut shows the
  list at once.

### Recording
- `AddClipboardFormatListener`; 40 ms after a change the clipboard is read (an app may set it in
  steps). If another app has it open, it is tried again every 100 ms, 10 times.
- What it keeps, in order: files (`CF_HDROP`, as their paths), else text (`CF_UNICODETEXT`, with
  `HTML Format` and `Rich Text Format` when there, each up to 1 MB), else a picture (`CF_DIBV5`,
  else `CF_DIB`: 1/4/8/16/24/32 bits, `BI_RGB` or `BI_BITFIELDS`; saved as `images\<id>.png` and a
  thumbnail `images\<id>.t.png` of at most 560×280).
- Not recorded:
  - content with the registered formats `ExcludeClipboardContentFromMonitorProcessing` or
    `Clipboard Viewer Ignore`, or `CanIncludeInClipboardHistory` holding 0 (password managers);
  - copies made by an excluded app: the exe of the clipboard's owner window (or of the window in
    front when there is no owner) is in the list (default `KeePass.exe`, `KeePassXC.exe`,
    `1Password.exe`, `Bitwarden.exe`; names without `.exe` get it);
  - whitespace-only text, text over 1 MB, pictures over 40 megapixels, pictures when Keep pictures
    is off;
  - what was on the clipboard when the app started or while recording was paused;
  - the app's own puts (by clipboard sequence number).
- The same content again (the same text, the same files, or a picture with the same size and
  pixels) moves the existing item to the top with the new time, app and formatting; its pin stays.
- Each item remembers the app it came from, shown under it.
- Kept: the newest unpinned items up to Items to keep (default 200, 10–5000), and all the items
  together at most 300 MB (pictures' files counted); the oldest unpinned go first. Pinned items
  never go on their own.

### The list
- Search box at the top: every word typed must be in the item's text (the first 6,000 bytes),
  its app, or its kind (text / picture / files, in either language); case is ignored.
- Pinned items first, then the rest, each newest first. A row shows up to 3 lines (12 when
  selected), a picture's thumbnail, or up to 3 file names; under it the app, when, and the size
  (characters, pixels or files) and "Formatted" when it has HTML or RTF.
- Keys: ↑ ↓ and Page Up/Down move, Enter pastes, Shift+Enter pastes as plain text, Ctrl+1–9 pastes
  one of the first nine shown, Ctrl+P pins or unpins, Ctrl+D deletes, Esc clears the search or
  closes the window. Typing anywhere goes into the search box.
- Mouse: a click pastes; the row's buttons paste as plain text (formatted text and files), pin,
  delete.
- Footer: how many items and pinned, the keys, and Clear (deletes every unpinned item after a
  confirmation).
- Paused: a bar says so, with Resume; the pause button at the top switches.

### The shortcut and pasting
- Default Win+Alt+V (Ctrl+Shift+V is plain-text paste in browsers and Office; Win+V is Windows').
  Settings: Win / Ctrl / Alt / Shift toggles and a key (A–Z, 0–9, F1–F12, Space, `` ` ``, Insert);
  it needs Win, Ctrl or Alt unless it's an F key. Taken by another app: the old one stays and the
  settings say so.
- Pressed: the window opens by the mouse pointer (inside that screen's work area), with an empty
  search and the first item selected. Pressed again, or Esc, closes it and gives the focus back.
  Clicking elsewhere hides it.
- Picking an item puts it on the clipboard and moves it to the top. Opened with the shortcut, the
  window hides, the app that was in front gets the focus back, and (Paste right away, on by
  default) once Shift, Ctrl, Alt and Win are up (2 s at most) the app sends Ctrl+V, only if that
  app is still in front. Opened otherwise (tray, start), it is only copied and a note says so.
- What goes back: text as `CF_UNICODETEXT` plus its HTML and RTF (plain: text only); files as
  `CF_HDROP` with `Preferred DropEffect` = copy (plain: their paths as text, one a line); a
  picture as `CF_DIB` (32 bits) and `PNG`.

### Settings
- Language (Same as Windows: the first of the preferred languages, Traditional Chinese for
  zh-Hant/TW/HK/MO, else English), the shortcut, Paste right away, Keep pictures, Items to keep,
  apps not to record (one a line), Start with Windows, Quit. Changes apply at once.

### Window
- Opens centered at 460×640 CSS px the first time, then where it was last; minimum 360×400.
- Browser behavior is off: no F5, Ctrl+F/P/R or zoom, no DevTools, dropped files are ignored,
  links never navigate the window, only text fields get a context menu.

### Files
- `%LOCALAPPDATA%\ClipboardHistory`: `settings.txt` (`key=value` lines), `items.txt` (the
  history), `images\` (pictures), `window.bin` (the window's place) and WebView2's cache.
  Nothing is written next to the exe. Files are written through a temporary file.
- `items.txt`: the line `clipboard-history items 1`, then for each item, newest first, a line
  `id kind time pinned w h sum file appBytes textBytes htmlBytes rtfBytes` (kind `t`, `i` or `f`;
  time in ms since 1970; sum a picture's hash in hex; file the bytes of its PNG files) followed by
  those bytes and a new line. Reading stops at the first record that isn't whole.
- A file that another program holds open is tried again for up to 3 s.
- At start, pictures whose files are gone are dropped and files of no item are deleted.
- The page gets the thumbnails from `https://img.clipboard-history.example/<id>.t.png`, served by
  the app from `images\` with `Cache-Control: no-store` (a deleted item leaves no copy in the
  WebView2 cache). Other names get 404.
- A new item's id is above every id given out since the app started: a deleted item's id isn't used
  again while the page is open, where an `<img>` would show the image it already loaded from that
  address (the deleted picture).

### For tests
- `--data <folder>`: everything in that folder; the shortcut isn't registered, the Run key isn't
  touched, there's no tray notification, and a second copy may run.
- `--no-capture`: no clipboard listener, and picking puts nothing on the clipboard; the page's
  state says what would have gone (`lastPut`: `<id>` or `<id> plain`).

### Page ↔ app messages
- Page to app (strings): `ready`, `lang:<auto|en|zh-TW>`, `paste:<id>`, `plain:<id>`, `pin:<id>`
  (switches), `delete:<id>`, `clear`, `record:<0|1>`, `prefs:<lines: maxItems, autoPaste, images,
  exclude>`, `hotkey:<mods>,<vk>` (mods: Alt 1, Ctrl 2, Shift 4, Win 8), `autostart:<0|1>`,
  `hide`, `stay` (a dialog opened: don't hide when a popup takes the focus), `quit`.
- App to page (JSON, field `t`):
  - `boot`: `lang`, `ui`, `version`, `autostart`, `hotMods`, `hotVk`, `hotOk`, `maxItems`,
    `autoPaste`, `images`, `exclude` (names joined by `|`), `test`;
  - `state`: `record`, `lastPut`, `items` (`id`, `k` kind, `t` time, `p` pinned, `a` app, `x` text
    (first 6,000 bytes), `n` characters, `r` formatted, `w`, `h`);
  - `focus`: `picker` (shown by the shortcut);
  - `toast`: `key` (`copied`, `putFail`, `hotkeyFail`, `autostartFail`).
