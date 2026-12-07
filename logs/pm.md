# 專案管理進度

## 2026-12-07

- 建立 C17／CMake 專案與同一套子程序介面。Windows 使用 Win32 管線和 Job Object。Linux 和 macOS 共用 POSIX 程序群組。
- 實作 `team run`，支援即時輸出、指定工作目錄、逾時與中斷取消。加入模擬 AI 和三平台 GitHub Actions 設定。
- Windows（MinGW）與 Ubuntu（WSL）各跑完 5 項測試，全部通過。兩邊也實際用 `team run` 啟動 Git。Ubuntu 額外驗證中斷訊號使執行器回傳 130。
- macOS 尚未執行測試。專案尚無遠端儲存庫。下一步接上 Codex 與 Claude Code，保存對話 ID 並驗證一次交接。
- 依 Sean 指定，將桌面的 terminal project 設為後續開發目錄。已在該路徑重建，Windows 與 Ubuntu（WSL）各通過 5 項測試。
- Sean 建立 funshowme/terminal-ai-team。已連結桌面專案到 origin，將 C17 骨架、測試與三平台工作流程納入初次提交。
- 依 Sean 的試玩畫面修正接力審查輸出。互動終端機顯示常用 Markdown 格式，重導向保留原文，模型送出的終端控制碼會過濾。Windows 17/17、WSL Ubuntu 18/18，並用 Windows 偽終端核對實際粗體、項目符號及程式碼顏色。
- 依試玩回饋，審查標題和 Markdown 粗體加底線，不指定強調色。Windows 17/17、WSL Ubuntu 18/18，Windows 偽終端確認同時輸出粗體與底線。
