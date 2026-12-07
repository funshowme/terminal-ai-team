# 後端工作紀錄

## 2026-12-07

- 從 `main@5212d7a` 建立獨立工作區與 `wip/backend`。純 C17 新增 `team relay --cwd REPO [--timeout-ms N] --task TASK -- PATH [PATH ...]`，保留原有 `team run`。
- 由 Codex `thread.started` 記錄會話 ID，等 `turn.completed` 與退出碼 0，再擷取相對起始提交的指定 Git 差異。Claude Code 在空暫存目錄接收任務與差異，驗證 `system/init` 的工具與 MCP 伺服器清單皆為空，取得 `result` 後印出會話 ID 與審查。兩家 CLI 的任務與差異由標準輸入傳遞。
- Windows MinGW CMake／CTest 14 項通過。WSL Ubuntu CMake／CTest 15 項通過，含 SIGINT 取消。測試涵蓋差異範圍、會話 ID、審查輸出、啟動、登入、用量、逾時、缺完成事件、空差異與工具清單拒絕。macOS 留待 CI。
- Windows 隔離 Git 專案完成一輪實測。原生 Codex 的預設模型與第一次覆寫皆被帳號拒絕，兩次皆停在 Codex。以 `codex debug models` 查目前 CLI 的模型清單，單次指定 `TEAM_CODEX_MODEL=gpt-5.6-sol` 後，Codex 更新 `hello.txt`，Claude Code 在無工具模式回報無需修正，接力以 0 結束。測試專案與建置工具留在受 Git 忽略的 `build-*` 目錄。
- 重現方式與退出碼見 README。Git、Codex 與 Claude Code 須安裝於執行環境，實際試跑請使用有初始提交且乾淨的隔離測試專案。
- 首次 GitHub Actions 在 macOS 編譯時發現 Apple SDK 需要 `_DARWIN_C_SOURCE` 才會宣告 `mkdtemp`，已在 CMake 補上 macOS 專用設定。

### Windows 中文路徑覆寫

- 在 `37bfc66` 上新增兩條重現案例。當 Codex 或 Claude Code 個別使用 `中文 路徑/模擬 CLI.exe`，原本都在對應階段以 125 離開。Windows 現用 `GetEnvironmentVariableW` 讀取 UTF-16，轉成啟動器使用的 UTF-8，兩家的執行檔與模型覆寫共用此路徑。Linux 與 macOS 保留環境變數原始位元組。
- 兩條回歸案例分別以含中文及空格的路徑和模型參數跑完整接力，核對修改、兩家會話 ID 與無工具審查。Windows CTest 16/16，WSL Ubuntu 17/17，原有 `team run`、逾時和無工具測試皆通過。獨立 QA 轉接器的兩種中文路徑配置也各自通過。此次使用模擬 CLI。
