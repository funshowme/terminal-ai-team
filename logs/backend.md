# 後端工作紀錄

## 2026-12-07

- 從 `main@5212d7a` 建立獨立工作區與 `wip/backend`。純 C17 新增 `team relay --cwd REPO [--timeout-ms N] --task TASK -- PATH [PATH ...]`，保留原有 `team run`。
- 由 Codex `thread.started` 記錄會話 ID，等 `turn.completed` 與退出碼 0，再擷取相對起始提交的指定 Git 差異。Claude Code 在空暫存目錄接收任務與差異，驗證 `system/init` 的工具與 MCP 伺服器清單皆為空，取得 `result` 後印出會話 ID 與審查。兩家 CLI 的任務與差異由標準輸入傳遞。
- Windows MinGW CMake／CTest 14 項通過。WSL Ubuntu CMake／CTest 15 項通過，含 SIGINT 取消。測試涵蓋差異範圍、會話 ID、審查輸出、啟動、登入、用量、逾時、缺完成事件、空差異與工具清單拒絕。macOS 留待 CI。
- Windows 隔離 Git 專案完成一輪實測。原生 Codex 的預設模型與第一次覆寫皆被帳號拒絕，兩次皆停在 Codex。以 `codex debug models` 查目前 CLI 的模型清單，單次指定 `TEAM_CODEX_MODEL=gpt-5.6-sol` 後，Codex 更新 `hello.txt`，Claude Code 在無工具模式回報無需修正，接力以 0 結束。測試專案與建置工具留在受 Git 忽略的 `build-*` 目錄。
- 重現方式與退出碼見 README。Git、Codex 與 Claude Code 須安裝於執行環境，實際試跑請使用有初始提交且乾淨的隔離測試專案。
- 首次 GitHub Actions 在 macOS 編譯時發現 Apple SDK 需要 `_DARWIN_C_SOURCE` 才會宣告 `mkdtemp`，已在 CMake 補上 macOS 專用設定。
