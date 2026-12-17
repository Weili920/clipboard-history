# clipboard-history — plan

Clipboard History: what it is, in a paragraph.

## v0.1 (2026-12-17)

### Window
- Opens centered at 1000×680 CSS px the first time, then where it was last closed (maximized
  too). Minimum 640×440. Starting it again shows the running copy's window.
- Browser behavior is off: no F5, Ctrl+F/P or zoom, no DevTools, dropped files are ignored, links
  never navigate the window, only text fields get a context menu.

### Language
- Same as Windows (the first of the preferred languages: Traditional Chinese for
  zh-Hant/TW/HK/MO, else English), English or 繁體中文, chosen at the top right.

### Files
- `%LOCALAPPDATA%\ClipboardHistory`: `settings.txt` (`key=value` lines), `window.bin` (the window's
  place) and WebView2's cache. Nothing is written next to the exe.

### Page ↔ app messages
- Page to app (strings): `ready`, `lang:<auto|en|zh-TW>`, `quit`.
- App to page (JSON, field `t`): `boot` (the language setting, the language in use, the version).
