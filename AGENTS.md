# AGENTS.md

Project notes for coding agents. The full notes (in Traditional Chinese) are in [CLAUDE.md](CLAUDE.md);
the shared rules for every project here are in the parent folder's `CLAUDE.md`.

- A C++ Win32 + WebView2 app: `build.ps1` -> `out\clipboard-history.exe`; `build.ps1 -Test` runs `tests/core_test.cpp`.
- `src/ui.html` is the whole window; its pure section is tested by `node tests/core.test.js`.
- Every word is in `WORDS.en` and `WORDS['zh-TW']` (page) and `kEnglish` / `kChinese` (main.cpp).
- UI language: English and Traditional Chinese, following Windows, switchable.
