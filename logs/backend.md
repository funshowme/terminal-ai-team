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

### 里程碑 2-1：任務紀錄、`team status` 與 `team retry`

- 從 `origin/main@59dc3b1` 建立獨立工作區 `wt-terminal-status` 與分支 `wip/backend-status-retry`，維持純 C17 零外部相依。
- 新增 `src/buffer.{h,c}`、`src/run_files.h`、`src/run_files_windows.c`、`src/run_files_posix.c`、`src/run_store.{h,c}`、`src/win_utf.h`，並擴充 `src/json.{h,c}`、`src/main.c`、`src/relay.{h,c}`、`src/process_windows.c`。
- 透過 `git rev-parse --path-format=absolute --git-dir` 將任務紀錄原子寫入 `<git-dir>/team/runs/<run_id>.json` 與 `<git-dir>/team/latest`，搭配 `<git-dir>/team/active.lock` 防止同工作樹併發衝突，不污染 `git status` 且相容 `git worktree`。Windows 端全面使用寬字元 Win32 API（含 `GetSystemTimeAsFileTime`／`FileTimeToSystemTime`），避免 MinGW／MSVC 時間 API 與中文路徑編碼差異。
- `team relay` 開始時於標準錯誤印出 `team: run <run_id>` 並落盤初始紀錄；Codex 完成且 diff 驗證通過後立即落盤 `stage=review` 與 `codex_session_id`；Claude 結束後寫入最終狀態（`succeeded`、`review_failed` 或 `canceled`）。
- 新增 `team status --cwd REPO [--run ID]`（摘要、近期清單、完整紀錄與審查輸出）與 `team retry --cwd REPO [--run ID] [--timeout-ms N]`（僅允許 `review_failed` 或 `canceled` 且 `stage=review`，驗證 `HEAD` 未變動並重新擷取 diff，絕不重跑 Codex，沿用相同無工具隔離審查）。
- 新增 `tests/status_retry.cmake` 與擴充 `tests/mock_relay.c`，覆蓋空紀錄、成功後查詢、審查失敗多次重試（將 `TEAM_CODEX` 指向無效路徑驗證零呼叫）、拒絕 `succeeded`/`edit_failed`/無效 ID/`HEAD` 變動、中文含空格儲存庫、`git worktree` 與 POSIX 審查階段 `SIGINT` 取消後重試。同步更新 `README.md`。
- 本機驗證：Windows MinGW CMake／CTest 23/23 全過（0 警告），WSL Ubuntu CMake／CTest 25/25 全過（0 警告）；OpenCC 檢查 0 簡體字。macOS 與 MSVC 留待 GitHub Actions 三平台 CI 驗證。
