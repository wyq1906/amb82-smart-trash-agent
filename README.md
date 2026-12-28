# AI 智慧垃圾分類小幫手（AMB82-mini × Android × Gemma 4）

電機工程學系 3年A班｜01353029 吳淵棋  
期末專題網頁（GitHub Pages）：`https://wyq1906.github.io/amb82-smart-trash-agent/`

## 專案概述
以 Realtek AMB82-mini（JX-F37 鏡頭、ILI9341 TFT 螢幕、GPIO 2 實體按鍵、GPIO 3 喇叭擴大機）為邊緣端，於 Port 8080 內嵌操作網頁與 RESTful API；串接 Android 個人熱點（`free bURke`）與 Chrome，將鏡頭 JPEG 轉為 Base64 後呼叫 Google AI Studio 的 Gemma 4 多模態模型（`gemma-4-31b-it` / `gemma-4-26b-a4b-it`）進行台灣垃圾分類並同步硬體聲光回饋。

## 檔案說明
- `index.html`：期末專題完整報告網頁（含系統方塊圖、流程圖、除錯紀錄、驗證結果與四組實物測試展示）。
- `SmartTrashAgent.ino`：AMB82-mini 韌體，包含內嵌 Web UI、`/capture`、`/trigger`、`/category/*`、`/play/*` 與硬體狀態機。

## 快速使用
1. Android 開啟 2.4GHz 個人熱點，AMB82-mini 連網後於 ILI9341 螢幕查看 IP（例：`10.240.38.202:8080`）。
2. 手機 Chrome 開啟 `http://<IP>:8080`，貼上 Google AI Studio API Key（自動存於 `localStorage`）。
3. 點擊網頁按鈕或按麵包板黃色實體按鈕觸發拍照分類，螢幕與喇叭會同步顯示對應類別。

## 備註與安全提醒
- 本專案為課程專題紀錄；若長期公開，建議將韌體內的 Wi-Fi `ssid[]` / `pass[]` 改為佔位值或本機設定。
- 前端比對 `replyText.includes(...)` 在模型附帶思考過程時可能誤判，後續可改以解析最後三行類別欄位提升同步精準度。
```[cite: 1, 2, 3, 5, 6]
