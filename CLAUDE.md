# 剪貼簿歷史（clipboard-history）

記住複製過的文字、圖片和檔案，用快捷鍵（預設 Win+Alt+V）在滑鼠旁叫出可搜尋、可釘選的清單，選了就貼回原本的程式，也能貼成純文字。功能與規則見 [docs/PLAN.md](docs/PLAN.md)。共用規則在上層的 `CLAUDE.md`，並行開發規則在 `../.automation/README.md`；這裡只寫本專案的結構和例外。

## 結構
- `src/core.h`：不碰 Windows 的邏輯：settings.txt、`items.txt` 讀寫、歷史規則（同內容移到最上面、釘選不會被擠掉、超過數量或 300 MB 刪最舊的）、DIB ↔ 像素、縮圖、圖片雜湊、「不要記錄」的格式判斷、排除程式清單、快捷鍵名稱、`DropFiles`、給頁面的 JSON。`tests/core_test.cpp` 測
- `src/clip.h`：真正碰剪貼簿的部分：`Read`（讀現在的剪貼簿成 `core::Item`，`skip` 說明為什麼不記）、`Put`（放回去）、`OwnerExe`、WIC 的 PNG 編解碼。main.cpp 和 `tests/clip_test.cpp` 共用
- `src/main.cpp`：視窗、系統匣、快捷鍵（`RegisterHotKey`）、剪貼簿監聽（`WM_CLIPBOARDUPDATE` → 40 ms 後 `CaptureTick`）、貼上（藏視窗 → 前一個視窗拿回焦點 → 等修飾鍵放開 → `SendInput` Ctrl+V）、圖片用 `WebResourceRequested` 供給頁面（`no-store`）、開機啟動
  - WebView2 啟動時就建好、隱藏時保留（快捷鍵要立刻出現），不像 web-watch 關窗就 `StopView`
  - 自己放上剪貼簿的內容用 sequence number（`g_ownSeq`）略過，不然「貼成純文字」會把原項目的格式洗掉
  - `g_picker`：由快捷鍵叫出時為 true，失去焦點就藏起來；頁面開對話框會送 `stay` 關掉它（select 的下拉選單可能搶焦點）
- `src/ui.html`：介面。純函式區 `// ---------- core (pure: no DOM) ----------` 到 `// ---------- page ----------`，`tests/core.test.js` 測（別改這兩行）。`core.test.js` 也檢查：Toast 的鍵、頁面送的每個動詞 main.cpp 都有處理、`keyName` 和 core.h 的 `KeyName` 一致
  - 列表的 row 依 id 快取重用（`rows`），換內容才重建；不然每次 state 都會重抓縮圖（`no-store`）
  - 列上的按鈕用 `data-act`，不要用 `data-t`
- 資料在 `%LOCALAPPDATA%\ClipboardHistory`：`settings.txt`、`items.txt`、`images\<id>.png`／`<id>.t.png`、`window.bin`、`EBWebView\`

## 建置與驗證
- 建置 → `out\clipboard-history.exe`（約 330 KB）；視窗類別 `Weili920.ClipboardHistory`；連 `windowscodecs.lib`、`shlwapi.lib`
- 測試：`node tests/core.test.js`、`build.ps1 -Test`（`core_test` + `clip_test`）、建置後 `out\clip_test.exe --app out\clipboard-history.exe`；整套 `tools/verify.ps1 -Name clipboard-history`（不含 `--app`）
- **測試絕不碰使用者的剪貼簿**：`clip_test` 用 `CreateWindowStationW(nullptr, …)` 建一個私有 window station（自己有一份剪貼簿），子程序在裡面跑，開頭先核對自己所在的 station 名稱是父程序建的那個、不是 `WinSta0`，不對就直接結束
  - 有名字的 window station 會被拒（錯誤 5），一定要傳 `nullptr` 讓 Windows 取名，再用 `GetUserObjectInformationW(UOI_NAME)` 拿名字
  - `--app`：把真的 exe 以 `--data out\app-test --tray` 放進同一個 station，另一個子程序（`--feed`）在裡面複製文字、標記不記錄的內容、圖片、檔案，最後檢查 `items.txt` 和 PNG。WebView2 的程序結束後才放開資料夾，清理要重試
  - CI 上建不了 station 時印 `SKIP` 並視為通過
- 實際 exe 測介面：`--data <暫存資料夾> --no-capture --tray`（不監聽、不寫剪貼簿、不註冊快捷鍵、不動 Run 機碼），設 `WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS=--remote-debugging-port=<9300–9399>`，用 CDP 在頁面 `send('paste:<id>')` 等，讀 `S.items`、`S.lastPut`、`B`；資料夾裡的 `items.txt`／`settings.txt` 驗證有存檔。要截圖就 `PostMessage(WM_APP+2)` 叫出視窗再 `PrintWindow`，最後 `send('quit')`
  - 頁面用 `fetch` 讀不到圖片的回應（跨來源），要看狀態碼和標頭用 CDP 的 `Network.responseReceived`
- **自動貼上（SendInput Ctrl+V）、快捷鍵、點別處自動隱藏只能請使用者手動測**：測試規則不准送按鍵
- headless Edge：`--window-size=460,640` 實際 viewport 是 492×548（視窗有最小寬度，高度扣掉外框），小視窗的截圖不準。把頁面放進同尺寸的 `<iframe>`、視窗開大一點（520,780）再截
- 測完用 node `fs.rmSync` 刪測試資料夾，別留 Run 機碼

## 慣例
- 介面語言：英文和繁體中文（預設跟隨 Windows 慣用語言清單第一個，可切換）。頁面的字放 `WORDS`（兩種語言鍵要一致），HTML 用 `data-t`／`data-ph`／`data-tip`；main.cpp 自己說的字放 `Words`（`kEnglish`／`kChinese`）
- 隱私是這個程式的底線：密碼管理器的標記（`ExcludeClipboardContentFromMonitorProcessing`、`Clipboard Viewer Ignore`、`CanIncludeInClipboardHistory`=0）一律不記錄；資料只存本機，不加任何網路功能
