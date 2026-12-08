# Terminal AI Team

用純 C17 開發的跨平臺終端機協作工具。第一個里程碑是子程序執行器，可指定工作目錄、即時轉送標準輸出與錯誤訊息，並在取消或逾時時清理受管理的子程序。測試使用模擬 AI，無需帳號。

## 建置和測試

需要 CMake 3.20 以上和能編譯 C17 的工具鏈。Windows 可用 Visual Studio 的 C 工具鏈，或用 MinGW GCC 搭配 Ninja 並在設定時加上 -G Ninja。

~~~shell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
~~~

測試會把模擬 AI 複製到含中文和空格的路徑。它會等另一個程式收到第一筆 JSON 後才送第二筆，驗證輸出確實在執行中送達。其他測試涵蓋後代程序清理、結束碼、逾時與找不到程式。

## 使用方式

~~~text
team run [--cwd DIRECTORY] [--timeout-ms N] -- PROGRAM [ARG ...]
~~~

從建置目錄執行 team。Windows 可執行檔名為 team.exe，使用 Visual Studio 時位於 build/Release。

~~~shell
./build/team run -- git --version
~~~

預設逾時為 300 秒。逾時回傳 124，啟動或執行器出錯回傳 125，Ctrl+C 取消回傳 130。其餘情況轉送子程序的結束碼。子程序的標準輸入設為 EOF，輸出原樣送回終端機。Windows 請指定原生執行檔。

Linux 和 macOS 透過 POSIX 程序群組進行清理，Windows 用 Job Object。會自行脫離群組或交給既有外部服務的工作需由該服務停止。

## 多家 AI 接力（Codex / Claude Code / agy / OpenCode）

在已登入對應官方 CLI 的環境中，準備一個有初始提交、工作區乾淨的小型 Git 測試專案。

~~~text
team relay --cwd REPO [--editor AGENT] [--reviewer AGENT] [--max-rounds N] [--timeout-ms N] --task TASK -- PATH [PATH ...]
~~~

`AGENT` 支援 `codex`、`claude`、`agy`、`opencode`（預設 `--editor codex --reviewer claude`；非法名稱回傳 `2`）。

~~~shell
./build/team relay --cwd ./isolated-demo --task "Update the greeting and keep the final newline" -- hello.txt
./build/team relay --cwd ./isolated-demo --editor agy --reviewer opencode --task "Update the greeting" -- hello.txt
~~~

1. 修改 AI（`--editor`）從標準輸入讀取任務，在目標工作區內編輯（`codex` 用 `--sandbox workspace-write`、`claude` 用 `--permission-mode acceptEdits --allowedTools Edit,Write,Read`、`agy` 用 `--mode accept-edits`、`opencode` 用 `run --format json --archived --auto`）。它回報 JSON 完成事件且程序成功結束後，程式才擷取指定 Git 路徑相對於起始提交的差異。本版審查既有追蹤路徑，差異上限 256 KiB。
2. 審查 AI（`--reviewer`）在獨立的空暫存目錄啟動，從標準輸入收到任務背景與選定差異（`claude` 強制驗證內建工具與 MCP 清單為空；`codex` 用 `--sandbox read-only --skip-git-repo-check`；`agy` 用 `--mode plan`；`opencode` 用 `run --format json --archived --agent plan`）。
3. 終端機顯示兩套 CLI 回傳的會話 ID 與審查結論。修改 AI 的變更留在測試專案供檢查。互動終端機會格式化常用 Markdown，包括標題、粗體、項目符號及程式碼。將標準輸出導向檔案時會保留原始 Markdown，方便保存 ID 與結論。
4. 每次 `team relay` 開始時會於標準錯誤印出 `team: run <run_id>`，並透過 `git rev-parse --git-dir` 將任務紀錄以原子寫入保存於 `<git-dir>/team/runs/<run_id>.json`（含 `editor`、`reviewer`、`editor_session_id`、`reviewer_session_id`）與 `<git-dir>/team/latest`，不汙染 `git status`，同時相容一般儲存庫、`git worktree` 與舊版僅含 `codex_session_id`/`claude_session_id` 的紀錄。

### 多輪修正與補充指示

~~~shell
team relay --cwd ./demo --max-rounds 3 --task "修正摘要的換行" -- summary.txt
team status --cwd ./demo
team send --cwd ./demo --editor opencode --max-rounds 2 --message "也請處理空白摘要"
~~~

每輪包含一次修改與一次審查。預設只跑一輪。指定 2 到 10 輪時，審查者可在獨立一行寫下 `HANDOFF: @opencode 補上結尾換行`，程式會採用第一條有效指示，讓指定的 AI 修改原路徑，再將相對於初始提交的差異交回同一位審查者。每輪都套用原有的差異大小限制與審查隔離。最後一輪仍有交接時，程式保存審查內容，以 `handoff_limit` 結束並回傳 `1`。

~~~text
team send --cwd REPO [--run ID] [--editor AGENT] [--reviewer AGENT] [--max-rounds N] [--timeout-ms N] --message TEXT
~~~

`team send` 預設延續最新任務及上一輪的兩位 AI。工作區須位於原始提交，且任務已停止。每次補充指示都有獨立的輪數額度，預設一輪。任務編號與指定路徑沿用原紀錄，輪次接續累計。`team status` 顯示累計輪次與本次可達的最後輪次，時間軸列出使用者補充、修改者、審查者與交接對象。磁碟紀錄另含每次執行的會話 ID、退出碼與摘要。

### 互動工作臺

~~~shell
team ui --cwd ./demo
team ui --cwd ./demo --run ID --render-once --width 100 --height 28
~~~

左欄依時間列出任務，右欄顯示選中任務的路徑、指示、錯誤、交接時間軸與最新審查全文。

| 按鍵 | 操作 |
| --- | --- |
| ↑、↓ 或 k、j | 切換任務，回到該任務的第一頁 |
| PgUp、PgDn 或 u、d | 上下捲動右欄 |
| n 或 s | 建立任務或對選中任務補充指示。路徑以空白分隔，含空格的路徑用引號括住 |
| r | 重試失敗或已取消的審查，可更換審查者 |
| R、q 或 Esc | R 重新載入磁碟紀錄，q 或 Esc 離開 |

執行任務時可直接查看進度，完成後按 Enter 回到分欄。指定 `--render-once`，或將輸入、輸出接至管線時，程式會輸出單幀純文字。可指定寬度 60 至 300 欄與高度 14 至 120 列。無法取得終端機尺寸時採用 100 × 28。

### 查詢狀態與只重跑審查

~~~text
team status --cwd REPO [--run ID]
team retry --cwd REPO [--run ID] [--reviewer AGENT] [--timeout-ms N]
~~~

- `team status --cwd REPO`：讀取磁碟紀錄，顯示最新一筆任務的狀態摘要（`run_id`、`status`、`stage`、`editor`、`reviewer`、`paths`、`task`、`editor_session_id`、`reviewer_session_id`、`exit_code`、`retry_count`、`error`、是否可重試）與近期任務清單；尚無紀錄時回傳 `0`。
- `team status --cwd REPO --run ID`：顯示指定任務完整紀錄；若任務已成功，會以相同終端機 Markdown 規則印出已保存的審查結論。查無該編號時回傳 `1`。
- `team retry --cwd REPO [--run ID] [--reviewer AGENT] [--timeout-ms N]`：當修改已完成但審查失敗（`review_failed`）或於審查階段被取消（`canceled` 且 `stage=review`）時，可在**不重跑修改 AI** 的情況下只重跑審查。加上 `--reviewer AGENT` 可在重試時更換審查 AI（例如原審查 AI 額度耗盡時改由 `opencode` 接手）。重試前會核對目前 `HEAD` 仍與紀錄一致、重新擷取選定路徑差異，並沿用獨立空暫存目錄與唯讀／無工具限制。對 `succeeded`、`edit_failed`、`running` 或 `HEAD` 已變動的任務會拒絕並回傳非 `0`。

`--timeout-ms` 以單次子程序計，預設 300000 毫秒。退出碼 `0` 表示已取得審查結論，`1` 表示接力或審查失敗，`2` 表示用法錯誤，`124` 表示逾時，`125` 表示程序無法啟動或通訊失敗，`126` 表示登入失敗，`127` 表示觸及用量或速率限制，`130` 表示已取消。

如需指定執行檔，將 `TEAM_CODEX`、`TEAM_CLAUDE`、`TEAM_AGY`、`TEAM_OPENCODE` 設為受信任的絕對路徑（Windows 端支援寬字元 UTF-8 路徑，並會自動解析 npm 版 `opencode.cmd` 對應的原生 `opencode.exe`）。個別執行可用 `TEAM_CODEX_MODEL`、`TEAM_CLAUDE_MODEL`、`TEAM_AGY_MODEL`、`TEAM_OPENCODE_MODEL` 指定支援的模型。未設定時由各 CLI 選擇模型。

CLI 契約請見 [Codex JSON 事件](https://developers.openai.com/blog/eval-skills) 與 [Claude Code 指令參考](https://code.claude.com/docs/en/cli-reference)。
