Fixes in this version:

- A picture copied after deleting the newest picture (or after Clear) no longer shows the deleted picture's thumbnail in the list. New items now never reuse the number of an item deleted since the app started.
- The history and its pictures are no longer lost when another program (a backup, a virus scanner) has the history file open for a moment while Clipboard History starts.
- With a single item, the English list says "1 item · 1 pinned" and "1 unpinned item will be deleted".

**To update:** quit the running copy (tray icon → Quit), then replace `clipboard-history.exe` with this one. Your history and settings in `%LOCALAPPDATA%\ClipboardHistory` are kept.

**To run:** download `clipboard-history.exe` and open it; nothing to install. Windows SmartScreen may warn about an unknown publisher because the exe isn't signed: click "More info", then "Run anyway".
