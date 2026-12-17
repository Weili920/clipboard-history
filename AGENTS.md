# AGENTS.md

Project notes for coding agents. The full notes (in Traditional Chinese) are in [CLAUDE.md](CLAUDE.md);
the shared rules for every project here are in the parent folder's `CLAUDE.md`, and the parallel-work
rules in `../.automation/README.md`.

- A C++ Win32 + WebView2 tray app: `build.ps1` -> `out\clipboard-history.exe`.
- `src/core.h` is the logic without Windows (settings, `items.txt`, history rules, DIB pixels,
  skip formats, shortcut names), tested by `tests/core_test.cpp` (`build.ps1 -Test`).
- `src/clip.h` reads and puts the clipboard and encodes PNG with WIC. `tests/clip_test.cpp` tests it
  against a real clipboard in a window station of its own (made with a null name; a named one is
  refused), and `out\clip_test.exe --app out\clipboard-history.exe` runs the built app there.
  **Never read or write the user's clipboard in a test.**
- `src/main.cpp`: window, tray, `RegisterHotKey`, `WM_CLIPBOARDUPDATE`, paste via `SendInput`
  (can't be tested automatically), pictures served to the page through `WebResourceRequested`.
- `src/ui.html` is the whole window. Its pure section (between the `core` and `page` marker lines)
  is tested by `node tests/core.test.js`. Every word is in `WORDS.en` and `WORDS['zh-TW']`.
- Test the real exe with `--data <dir> --no-capture --tray` and remote debugging.
- Started from inside an MSIX app, `%LOCALAPPDATA%` is redirected and a plain `MoveFileExW` fails
  with error 17: `WriteAll` uses `MOVEFILE_COPY_ALLOWED`.
- Release: `tools/verify.ps1 -Name clipboard-history -Tag vX.Y.Z`, then push the tag; the workflow
  publishes `docs/RELEASE.md` with the tested exe.
- UI language: English and Traditional Chinese, following Windows, switchable in Settings.
