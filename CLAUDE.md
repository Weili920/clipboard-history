# 剪貼簿歷史（clipboard-history）

一句話講這個程式做什麼。功能與規則見 [docs/PLAN.md](docs/PLAN.md)。共用規則在上層的 `CLAUDE.md`；這裡只寫本專案的結構和例外。

## 結構
- `src/main.cpp`：視窗、WebView2、檔案；頁面訊息一律 `Defer` 後在 `OnPage` 處理
- `src/core.h`：不碰 Windows 的邏輯（settings.txt 讀寫、JSON），`tests/core_test.cpp` 測
- `src/ui.html`：介面。純函式區 `// ---------- core (pure: no DOM) ----------` 到 `// ---------- page ----------`，`tests/core.test.js` 測（別改這兩行）
- 資料在 `%LOCALAPPDATA%\ClipboardHistory`：`settings.txt`、`window.bin`、`EBWebView\`

## 建置與驗證
- 建置 → `out\clipboard-history.exe`；視窗類別 `Weili920.ClipboardHistory`
- 測試：`node tests/core.test.js`、`build.ps1 -Test`

## 慣例
- 介面語言：英文和繁體中文（預設跟隨 Windows 慣用語言清單第一個，可切換）。頁面的字放 `WORDS`（兩種語言鍵要一致），HTML 用 `data-t`；main.cpp 自己說的字放 `Words`（`kEnglish`／`kChinese`）
