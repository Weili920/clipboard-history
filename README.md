# clipboard-history

A small Windows app that remembers what you copy (text, pictures and files) and puts any of it back
from a list you open with a shortcut. Search it, pin what you use often, and paste without the
formatting when you only want the text. The interface is in English or Traditional Chinese
(剪貼簿歷史), following Windows.

- **One exe, nothing installed.** About 330 KB, using the WebView2 that ships with Windows 11. It
  waits in the tray and records as you copy.
- **A list where you are.** Press **Win+Alt+V** in any app: the list opens by the mouse pointer,
  ready to search, and Enter pastes your pick into the app you were in.
- **Search and pins.** Type to filter by the text, a file name or the app it came from. Pinned
  items stay at the top and are never pushed out.
- **Paste as plain text.** Shift+Enter pastes text from a web page or Word without its fonts and
  colors.
- **Keeps secrets out.** Copies that password managers mark as private (the marks Windows' own
  clipboard history honors) are never recorded, and you can name apps whose copies are skipped.
- **Only on your PC.** The history is a file in your profile. Nothing is sent anywhere.

## Use

1. Download `clipboard-history.exe` from [Releases](../../releases) and run it. Its window opens
   the first time; closed, it keeps recording from the tray.
2. Copy as usual. Press **Win+Alt+V** wherever you want to paste, type a few letters, and press
   **Enter**. The window closes and the item is pasted where you were.

In the list: **↑ ↓** move, **Enter** pastes, **Shift+Enter** pastes as plain text, **Ctrl+1–9**
pastes one of the first nine, **Ctrl+P** pins, **Ctrl+D** deletes, **Esc** closes. A click pastes
too, and the buttons on an item pin, delete or paste it as plain text. **Clear** at the bottom
deletes everything that isn't pinned.

The pause button at the top (or the tray icon's menu) stops recording for a while. The gear opens
the settings: the shortcut, whether a pick is pasted right away or only put on the clipboard,
pictures on or off, how many items to keep (200; pinned ones aren't counted), the apps whose
copies are skipped (KeePass, KeePassXC, 1Password and Bitwarden at first), starting with Windows,
and the language.

- Copying the same thing again moves it to the top instead of adding it twice.
- Text over 1 MB and pictures over 40 megapixels aren't recorded.
- Windows doesn't let an app type into one running as administrator: there the item is put on the
  clipboard and you press Ctrl+V yourself.

Windows SmartScreen may warn about an unknown publisher the first time, because the exe isn't
signed. Click "More info", then "Run anyway".

The history, pictures and settings are in `%LOCALAPPDATA%\ClipboardHistory`. To uninstall, turn
off starting with Windows, quit from the tray icon, then delete the exe and that folder.

**Requirements:** Windows 10 or 11 (x64) with the
[Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/).
Windows 11 already has it.

## How it works

Windows tells the app each time the clipboard changes. It keeps files (as their paths), else text
with its HTML and RTF formatting, else a picture (saved as a PNG file). It skips content marked
`ExcludeClipboardContentFromMonitorProcessing`, `Clipboard Viewer Ignore` or
`CanIncludeInClipboardHistory` = 0, and copies made by the apps you listed. Picking an item puts
its formats back on the clipboard; after the shortcut, the app you were in gets the focus back and
a Ctrl+V. More in [docs/PLAN.md](docs/PLAN.md).

## Build

You need Visual Studio 2022 or later, or just the Build Tools, with the
**Desktop development with C++** workload. Then run:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1        # out\clipboard-history.exe
powershell -ExecutionPolicy Bypass -File build.ps1 -Test  # tests of src\core.h and src\clip.h
out\clip_test.exe --app out\clipboard-history.exe         # the built app recording, end to end
node tests/core.test.js                                   # tests of the page's logic
```

The clipboard tests run in a window station of their own, which has a clipboard of its own: they
never touch yours. The script downloads the WebView2 SDK from nuget.org into `third_party\` the
first time. The icon is drawn by `tools\make-icon.ps1`.
