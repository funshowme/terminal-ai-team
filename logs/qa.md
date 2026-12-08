# QA 工作紀錄

## 2026-12-07｜Terminal AI Team 接力驗收準備

- ✅ 完成。在基準 `5212d7a` 的獨立 worktree、`wip/qa` 分支交付 `tests/qa/` 方案、一次性 Git 測資、離線模擬與參數化腳本。本次只改 `tests/qa/` 與本紀錄。
- Windows 原生與 WSL Ubuntu 各 10/10 離線自驗通過。另在 Windows 驗證四個反例均被攔下，涵蓋 diff 多一行、錯誤會話 ID、審查程序寫檔，以及 Codex 失敗後仍派 Claude。
- 確認基準 GitHub Actions 三平台共三個工作完成且成功。本地 WSL 未安裝 CMake，原有 CTest 未在本次本機重跑；共用 CI 未修改。
- 尚待後端交付 CLI／事件／權限契約與 mock 注入方法。收到後依 `tests/qa/README.md` 實作薄轉接器，驗證 Terminal 實際輸出、唯讀權限、逾時與取消，再跑三平台整合及一次真正的雙 CLI 接力。離線自驗目前只涵蓋測試工具和模擬程序。

## 2026-12-07｜獨立接力整合驗收

- 🟠 部分通過。受驗後端 `37bfc66` 在獨立工作樹建置，QA 僅更新 `tests/qa/` 與本紀錄。
- Windows MinGW 與 WSL Ubuntu 各跑 10/10 案獨立離線整合。兩階段逾時均回傳 124，實際送 CTRL_BREAK_EVENT／SIGINT 均回傳 130，並確認已啟動的後代未寫下存活標記。比對 Claude 收到的 diff 位元組、空工作目錄與清理、無工具設定、Git 狀態與兩個 ID；也覆蓋登入／額度失敗及 Codex 失敗時不派 Claude。
- 本機 Windows 使用兩套真實 CLI 與 Codex 模型 `gpt-5.6-sol`，Terminal 回傳 0，顯示兩家不同的會話 ID（已脫敏）與非空審查。只有中文測資的指定列有變更，Git 提交與索引未變。當次 smoke patch SHA-256 為 `18deb3f7ab51e076103eaf4ff0a42d2f3af7bc04d73aca3c5f48a3926cbe67ae`。
- [受驗後端 CI](https://github.com/funshowme/terminal-ai-team/actions/runs/47817052297) 確認 Windows 14/14、Linux 15/15、macOS 15/15，均包含原有 `team run` 的 5 案。自建的 10 案未在 macOS 執行，預設 Codex 模型也未重跑。
- **P1｜Windows CLI 覆寫路徑含中文時無法啟動。** 同一原生 mock 在英文含空格路徑通過。只換成 `中文 路徑/模擬 CLI.exe`，以 `TEAM_CODEX` 指定時停在 Codex，以 `TEAM_CLAUDE` 指定時停在 Claude，均為 125。中文測試 repo 與檔名通過。重現命令見 `tests/qa/README.md`；請查 `src/relay.c` 讀取環境變數後傳給 Windows UTF-8 程序啟動器的編碼，再複測兩個階段。

## 2026-12-07｜Windows 中文執行檔回歸與三平台 QA

- ✅ 完成。獨立複測後端 `31a1136`。前輪 Windows 中文 CLI 執行檔路徑 P1 已確認修復。兩個反例各自改用同一個 `中文 路徑/模擬 CLI.exe`，都完成接力並通過 Claude 空目錄及無工具檢查。
- Windows 本機 MinGW 建置通過，離線 10/10，兩個中文路徑回歸各 1/1。GitHub Actions 矩陣三平台各 10/10，並確認 Codex 與 Claude 的取消測試實際執行。Windows 另通過兩個中文路徑回歸。
- 受驗版本既有 CTest 在 Windows 16/16、Ubuntu 17/17、macOS 17/17，三平台皆包含原本的 5 個 `team run` 測試。[獨立 QA CI](https://github.com/funshowme/terminal-ai-team/actions/runs/47819668996)、[後端官方 CI](https://github.com/funshowme/terminal-ai-team/actions/runs/47819034921)。
- QA workflow 提交 `170d465`，固定檢出受驗版本，僅在 `wip/qa` 的 QA 檔案變更時啟動。這輪使用離線 mock，真實 CLI 結果沿用前一輪。

## 2026-12-07｜里程碑 2-1 獨立驗收（任務紀錄、`team status` 與 `team retry`）

- 🟠 部分通過（未發現程式缺陷，外部環境缺口見下）。受驗後端 `wip/backend-status-retry @ 5b8b04b` 於獨立 detached worktree 建置與驗證，未改動桌面主工作樹、`main` 或後端分支。
- **Windows 本機建置與 CTest**：MinGW GCC 15.1.0 + Ninja 建置通過，完整 CTest **23/23 全過**（涵蓋 `review_output`、`process_*`、`relay_*` 與 `status_*`）。
- **WSL Ubuntu 離線驗證**：本地 WSL 未安裝 CMake，無法執行 `ctest`，但已以 `gcc -std=c17 -Wall -Wextra -Wpedantic` 零警告編譯通過，並通過 `review_output_test`。官方 CI `47854912976` 中 `test (ubuntu-latest)` 與 `test (windows-latest)` 均已通過。
- **獨立離線核心與回歸驗收（Windows + WSL Ubuntu）**：
  - 既有接力回歸 `tests/qa/relay_check.py`：Windows **10/10**、WSL Ubuntu **10/10**。
  - 新增里程碑 2-1 獨立驗收 `tests/qa/status_retry_check.py`：Windows **5/5**、WSL Ubuntu **5/5**。實測涵蓋含中文與空格路徑之 repo 與目標檔；Claude 審查失敗（auth 126／quota 127／error 1）後確認 `git status` 未被任務紀錄污染、`<git-dir>/team/` 檔案落盤、`team status` 正確顯示 `review_failed`／路徑／`codex_session_id`；`team retry` 驗證完全不再次呼叫 Codex、保留 Codex 修改、僅以無工具空目錄隔離重跑 Claude 並收到確切 diff 位元組；重試後 `team status` 與 `--run ID` 顯示 `succeeded`、`retry_count: 1`、兩家會話 ID 與審查內容；並驗證拒絕重試 `succeeded`、`edit_failed`、未知 `--run ID` 與 `HEAD` 變動。
- **Windows 真實 CLI 隔離實測**：
  - 真實 Codex 階段受限於帳號／模型狀態：`TEAM_CODEX_MODEL=gpt-5.6-sol` 回傳 `127`（`Codex reached a usage or rate limit`），未指定模型回傳 `1`（預設模型遭 CLI 設定拒絕），故完整「真實 Codex → 真實 Claude」未完成。
  - 改以模擬 Codex 修改 + 失敗 stub 觸發 `review_failed`（exit 126）→ `team status` 確認紀錄 → 禁止呼叫 Codex 並改由**真實 Claude Code** 執行 `team retry`：成功通過（exit 0，無重跑 Codex、保留修改、Git 中繼資料未變、`status --run` 更新為 `succeeded`、`retry_count: 1`、`claude_session_id` 已脫敏、`review_len=1477`、patch SHA-256 `d80ff770ac741230e1ec153a2230523f931e908ce3ee8303ef1c74f10925aef2`）。
- **macOS CI 狀態（run `47854912976`）**：本機 `gh` 受 TLS 憑證檢查攔截（未繞過），改以瀏覽器檢視公開頁面確認：`test (ubuntu-latest)` 成功（15s）、`test (windows-latest)` 成功（47s），但 `test (macos-latest)` 因 GitHub 託管機台配額問題遭取消（`The job was not acquired by Runner of type hosted even after multiple attempts` / `Internal server error`，15m 2s），尚未通過，需於 GitHub Actions 重跑確認。

## 2026-12-08｜里程碑 2-2 獨立驗收（四家 AI 可插拔接力：`codex` / `claude` / `agy` / `opencode`）

- ✅ 完成。受驗後端 `wip/backend-multi-cli @ f30795a`（基於 `main @ 32abb10`）於獨立 detached worktree 建置與驗收，未發現程式缺陷，未改動桌面主工作樹、`main` 或後端分支。
- **Windows 離線建置與全套回歸**：MinGW GCC 15.1.0 + Ninja 零警告建置通過，完整 CTest **29/29 全過**（涵蓋 `review_output`、`process_*`、`relay_*`、`status_*` 與 6 案 `multi_*`）。獨立離線套件 `relay_check.py` **10/10**、`status_retry_check.py` **5/5**、`multi_cli_check.py` **6/6** 全過。
- **WSL Ubuntu 離線建置與全套回歸**：`gcc -std=c17 -Wall -Wextra -Wpedantic` 零警告建置通過，`review_output_test` PASS；獨立離線套件 `relay_check.py` **10/10**、`status_retry_check.py` **5/5**、`multi_cli_check.py` **5/5** 全過（本機 WSL 未安裝 CMake，官方 Ubuntu CI 已綠燈）。
- **里程碑 2-2 獨立驗收項目（`tests/qa/multi_cli_check.py`）**：
  - 跨組合接力：`--editor agy --reviewer opencode`、`--editor opencode --reviewer claude`、`--editor claude --reviewer codex` 皆正確驗證對應 CLI 參數與唯讀／空目錄隔離，並落盤 `editor`、`reviewer`、`editor_session_id`、`reviewer_session_id`。
  - 重試更換審查 AI：原審查（`claude`）遇額度失敗（exit 127）後執行 `team retry --reviewer opencode`，確認完全不重跑 editor（呼叫次數維持 1）、保留修改與 `editor_session_id`、由 `opencode` 在空目錄完成審查並將 `team status` 更新為 `reviewer=opencode`、`retry_count=1`、`status=succeeded`。
  - 邊界與相容性：非法 `--editor`／`--reviewer` 均回傳 `2`；舊版僅含 `codex_session_id`/`claude_session_id` 紀錄可由 `team status` 正確讀取；Windows 上 `TEAM_AGY` 與 `TEAM_OPENCODE` 指向 `中文 路徑/模擬 AGY.exe` 與 `中文 路徑/模擬 OpenCode.exe` 均正常啟動。
- **Windows 真實 `opencode` 隔離實測**：模擬 editor 修改 → 失敗 stub 觸發 `review_failed`（exit 127）→ `team status` 確認紀錄 → 不設 `TEAM_OPENCODE` 且禁止重跑 editor，改由本機真實 `opencode`（自動解析 `C:\Users\user\AppData\Roaming\npm\opencode.cmd` 至原生執行檔）執行 `team retry --reviewer opencode`：成功通過（`run_id=20261207T165037-326496200-000`、exit 0、不重跑 editor、保留修改、Git 中繼資料未變、`status --run` 更新為 `succeeded`、`reviewer=opencode`、`retry_count=1`、`reviewer_session_id=[REDACTED]` len=30、`review_len=573`、patch SHA-256 `9995f41cf6b4eb775d28bc06396b9ba749c56c667914f6a08a8573526a212b41`）。本輪依派工未測真實 `agy`。
- **官方三平台 CI（run `47869302985`）**：透過瀏覽器檢視公開頁面確認全數 `completed successfully`：`test (ubuntu-latest)` 17s、`test (windows-latest)` 53s、`test (macos-latest)` 28s（總時長 5m 33s）。

## 2026-12-08｜里程碑 3-1 獨立驗收（AI 主動點名交接 `--max-rounds`／`HANDOFF` 與 `team send` 補充指示）

- ✅ 完成。受驗後端 `wip/backend-handoff-send @ fb050fb`（基於 `main @ 2402037`）於獨立 detached worktree 建置與驗收，未發現程式缺陷，未改動桌面主工作樹、`main` 或後端分支。
- **Windows 離線建置與全套回歸**：MinGW GCC 15.1.0 + Ninja 零警告建置通過，完整 CTest **35/35 全過**（涵蓋 `review_output`、`process_*`、`relay_*`、`status_*`、`multi_*` 與 6 案 `rounds_*`）。獨立離線套件 `handoff_send_check.py` **4/4** 全過。
- **WSL Ubuntu 離線建置與全套回歸**：`gcc -std=c17 -Wall -Wextra -Wpedantic` 零警告建置通過，`review_output_test` PASS；獨立離線套件 `relay_check.py` **10/10**、`status_retry_check.py` **5/5**、`multi_cli_check.py` **5/5**、`handoff_send_check.py` **4/4** 全過（本機 WSL 未安裝 CMake）。
- **里程碑 3-1 獨立驗收項目（`tests/qa/handoff_send_check.py`）**：
  - 多輪主動交接：`--max-rounds 3` 時第 1 輪審查輸出 `HANDOFF: @opencode <指示>`，自動派給 `opencode` 修改並交回 reviewer 審查通過（共 2 輪 4 筆 turn），`team status` 完整顯示輪次與 `HANDOFF: @opencode` 時間軸，磁碟紀錄含 `handoff_to: opencode`。
  - 輪數上限保護：`--max-rounds 2` 時若第 2 輪仍持續輸出 `HANDOFF:`，安全停在上限不進入無限迴圈，回傳退出碼 `1`、狀態 `handoff_limit`、`round: 2 / 2`。
  - `team send` 補充指示：對既有任務執行 `team send --run ID --editor opencode --reviewer agy --message "..."`，於同一筆 `run_id` 追加 `user_followup` 與後續編輯／審查輪次（共 5 筆 turn），並正確更新 `team status`。
  - 邊界與相容性：非法 `--max-rounds`（`0`、`99`、`abc`）與空 `--message` 皆回傳 `2`；`HEAD` 變動時 `team send` 安全拒絕；無 `turns`／`max_rounds` 舊版紀錄可由 `team status` 正確讀取；含中文與空格路徑均通過。
- **Windows 真實 `opencode` 審查 `team send` 隔離實測**：模擬第 1 輪編輯與審查通過後，對同筆 `run_id=20261207T172535-177525100-000` 執行 `team send --reviewer opencode --message "..."`（模擬 editor＋未設 `TEAM_OPENCODE` 直接自動解析本機真實 `opencode`）：退出碼 `0`、修改結果與 Git 中繼資料驗證無誤、`team status --run` 顯示 `status: succeeded`、`round=2`、`turns=5`（含 `user_followup`）、`reviewer: opencode`、`reviewer_session_id=[REDACTED]`（len=30）、`review_len=1026`。
- **備註**：官方 CI run `47874728984` 的 `macos-latest` 尚待 GitHub 分配主機重跑確認（由 PM 追蹤）。

## 2026-12-08｜里程碑 3-2 獨立驗收（純 C17 終端機左右分欄互動工作台 `team ui`）

- ✅ 完成。受驗後端 `origin/wip/backend-tui @ 91c7c32` 於獨立 detached worktree 建置與驗收，未發現程式缺陷，未改動桌面主工作樹、`main` 或後端分支。
- **Windows 離線建置與全套回歸**：MinGW GCC 15.1.0 + Ninja 零警告建置通過，完整 CTest **40/40 全過**（涵蓋 `review_output`、`process_*`、`relay_*`、`status_*`、`multi_*`、`rounds_*` 與 5 案 `ui_*`）。既有 QA 回歸 `relay_check.py` **10/10**、`status_retry_check.py` **5/5**、`multi_cli_check.py` **6/6**、`handoff_send_check.py` **4/4** 全過。
- **Windows `team ui` 專項驗收（`tests/qa/ui_check.py` 3/3）**：
  - 非 TTY 管線與空任務庫：依 `README.md` 與 `src/ui.c` 設計，非 TTY 管線輸入輸出時不阻擋卡住，而是安全降級輸出單幀純文字（0 個 ANSI 控制碼）並回傳 `0`；空庫正確顯示 `Runs: 0` 與 `No runs yet. Press [n] to start a task.` 且不建立 `.git/team`；非法 `--width`/`--height` 與缺少 `--cwd` 回傳 `2`，未知 `--run` 回傳 `1`。
  - 中文與空格路徑＋時間軸渲染：在 `工作台 測試/中文 路徑` 驗證 `--render-once` 左右分欄、時間軸、最新審查與目標專案 `git status` 零污染。
  - Windows ConPTY 互動操作：透過 Win32 `CreatePseudoConsole` 實測在 `team ui` 內按 `n` 新建任務（`codex` 改檔＋`claude` 額度失敗 `127`）→ 按 `r` 切換 `opencode` 重試審查（不重跑 `codex`、`status: succeeded`、`retry_count: 1`）→ 按 `s` 送出中文補充指示（`round: 2`、`user_followup`）→ 按 `q` 正常結束（exit `0`），全程 run store 正確落盤且目標專案 `git status` 無污染。
- **WSL Ubuntu 離線建置、回歸與 PTY 互動驗收**：`gcc -std=c17 -Wall -Wextra -Wpedantic` 零警告建置通過，`review_output_test` PASS；既有回歸 `relay_check.py` **10/10**、`status_retry_check.py` **5/5**、`multi_cli_check.py` **5/5**、`handoff_send_check.py` **4/4** 全過。`tests/qa/ui_check.py` **5/5** 全過：以 POSIX `pty` 實測方向鍵／`j`/`k` 切換任務、右欄 `d`/`u` 捲動長審查、`R` 重載外部新增任務、窄視窗（`50×12`）保護提示、互動式 `n`/`r`/`s` 操作，以及 `q`/`Esc`/`SIGINT`/`SIGTERM` 離開後皆確實輸出 `\033[?25h\033[?1049l` 並還原 `termios` 終端機狀態。
- **官方三平台 CI（[run 47975068137](https://github.com/funshowme/terminal-ai-team/actions/runs/47975068137)）**：透過瀏覽器確認全數 `completed successfully`：`test (ubuntu-latest)` 19s、`test (windows-latest)` 1m 13s、`test (macos-latest)` 40s（總時長 1m 15s）。
