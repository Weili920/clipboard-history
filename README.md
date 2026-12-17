# clipboard-history

Clipboard History: one or two sentences on what it does. The interface is in English or Traditional
Chinese (剪貼簿歷史), following Windows.

- **One exe, nothing installed.** About N KB, using the WebView2 that ships with Windows 11.
- **Feature.** What makes it worth using.

## Use

1. Download `clipboard-history.exe` from [Releases](../../releases) and run it.
2. How to use it.

Windows SmartScreen may warn about an unknown publisher the first time, because the exe isn't
signed. Click "More info", then "Run anyway".

Settings are in `%LOCALAPPDATA%\ClipboardHistory`. To uninstall, delete the exe and that folder.

**Requirements:** Windows 10 or 11 (x64) with the
[Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/).
Windows 11 already has it.

## Build

You need Visual Studio 2022 or later, or just the Build Tools, with the
**Desktop development with C++** workload. Then run:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1        # out\clipboard-history.exe
powershell -ExecutionPolicy Bypass -File build.ps1 -Test  # tests of src\core.h
node tests/core.test.js                                   # tests of the page's logic
```

The script downloads the WebView2 SDK from nuget.org into `third_party\` the first time. The icon
is drawn by `tools\make-icon.ps1`.
