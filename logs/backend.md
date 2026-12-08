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

### 里程碑 2-2：接入 `agy` 與 `opencode`，支援自由指定修改與審查 AI

- 從 `main@32abb10` 建立獨立工作區 `wt-terminal-multi-cli` 與分支 `wip/backend-multi-cli`，維持純 C17 零外部相依。
- 新增可插拔轉接器模組 `src/agent.{h,c}`，統一管理四家 AI（`codex`、`claude`、`agy`、`opencode`）的參數建構、JSON 串流解析、會話 ID 擷取、錯誤分類與環境變數覆寫（`TEAM_CODEX`/`TEAM_CLAUDE`/`TEAM_AGY`/`TEAM_OPENCODE` 及其 `*_MODEL`）。
  - `codex`：editor 沿用 `--sandbox workspace-write -`；reviewer 用 `--sandbox read-only --skip-git-repo-check -`，從 `item.completed`（`agent_message`）擷取審查文字。
  - `claude`：reviewer 沿用空暫存目錄與無工具／無 MCP 安全旗標；editor 用 `-p --output-format stream-json --verbose --permission-mode acceptEdits --allowedTools Edit,Write,Read`。
  - `agy`：實測確認 `-p` 若置於 `--output-format` 前會誤吞旗標，改採 `--output-format stream-json --disable-slash-commands --mode <accept-edits|plan> [--model M] -p -`，相容解析 `session_id`／`conversation_id`、`result`／`text` 與 `error` 事件。
  - `opencode`：實測確認 `opencode run --format json --archived`（editor 加 `--auto`，reviewer 加 `--agent plan`）可由 stdin 讀入並輸出 `step_start`／`text`／`step_finish` 與 `sessionID`。Windows 端於 `src/process_windows.c` 補上 npm 版 `opencode.cmd` 自動解析至原生 `node_modules/@opencode/cli/bin/opencode.exe`（零 `cmd.exe` 拼接）。
- 升級 `src/run_store.{h,c}`、`src/relay.{h,c}`、`src/main.c` 與 `src/review_output.{h,c}`：
  - `team relay` 新增 `--editor AGENT`／`--reviewer AGENT`（預設 `codex`／`claude`，非法名稱回傳 2）。
  - `team retry` 新增 `--reviewer AGENT`，可於不重跑 editor 的情況下更換審查 AI 接手。
  - 紀錄寫入 `editor`、`reviewer`、`editor_session_id`、`reviewer_session_id`，同時向下相容讀取僅含 `codex_session_id`／`claude_session_id` 的舊版 JSON 紀錄。
- 擴充 `tests/mock_relay.c` 並新增 `tests/multi_cli.cmake`（6 組跨組合、更換 reviewer 重試、非法名稱、舊版紀錄相容、中文含空格覆寫測試），同步更新 `README.md`（OpenCC 0 簡體字）。
- 本機驗證：Windows MinGW CTest **29/29 全過（0 警告）**，WSL Ubuntu CTest **31/31 全過（0 警告）**。
- 真實 CLI 隔離實測：在隔離暫存專案以 mock editor + 真實本機 `opencode`（未設 `TEAM_OPENCODE`，驗證自動解析原生 `opencode.exe`）完成 `--reviewer opencode` 審查，退出碼 0，正確擷取會話 ID（脫敏：`ses_daea...`）與完整審查結論並落盤至 `team status`。本機 `agy` 尚未登入（回報 `Authentication required`），未執行真實 `agy` 呼叫。

## 2026-12-08｜里程碑 3-1

- 從 2402037 建立獨立分支 wip/backend-handoff-send。接力支援 1 至 10 輪，審查者可點名下一位修改者。用盡輪數仍要求修正時保存 handoff_limit 並回傳 1。
- team send 在相同任務補充指示、指定修改者及審查者。每次接續都檢查工作區鎖與起始提交。審查重試保留同一輪次，新的交接才遞增輪次。
- 任務 JSON 保存各輪角色、會話、交接對象、摘要與退出碼。team status 顯示時間軸。舊紀錄預設為第一輪。
- 六組新增的 CTest 使用模擬 CLI，涵蓋跨 AI 修改後再審、輪數上限、無效點名、同編號補充與換人、參數與提交檢查、失敗後只重審再交接。Windows 35/35、WSL 37/37；本輪未使用真實模型。

## 2026-12-08｜里程碑 3-2

- 從 origin/main 6f8667b 建立獨立分支 wip/backend-tui。新增 team ui，純 C17、零外部相依，不用 ncurses。
- 新增 src/ui.{h,c}（狀態與按鍵）、src/ui_view.{h,c}（分欄繪製、UTF-8 邊界截斷與 CJK 全形寬度）、src/ui_terminal.{h,c}（Windows Console API 與 POSIX termios、TIOCGWINSZ，離開、Ctrl+C、SIGTERM 時還原終端機）。
- 左欄依時間新到舊列出任務與狀態徽章，選取以 > 加反白標示；右欄顯示摘要、交接時間軸與最新審查全文，可捲動。n、s、r 暫離分欄後呼叫既有 run_relay、run_send、run_retry，完成後按 Enter 返回並選中新任務。
- --render-once 或非 TTY 輸出單幀純文字；寬 60–300、高 14–120，非法回傳 2；未知 --run 回傳 1；無法取得尺寸時用 100x28。
- 新增 tests/ui.cmake 五組（空狀態、非法參數、多輪時間軸、指定任務、中文與空格路徑 UTF-8）。Windows 40/40、WSL 42/42。另以虛擬終端機實測：Windows 新增任務、重試與補充流程；WSL 方向鍵、捲動、重新載入及 q、Esc、SIGINT、SIGTERM 離開後終端機還原。本輪未使用真實模型。
- MSVC 修正：補齊 `src/ui_terminal.c` 的 Windows 10 主控臺旗標防呆定義，並將 `src/ui.c` 的 `small` 改名為 `too_small` 以避開 Windows `<rpcndr.h>` 的 `#define small char` 巨集衝突；掃描 `src/` 全檔確認無 `small`、`near`、`far`、`interface`、`pascal` 碰撞，雙平台 CTest 複測全過。
