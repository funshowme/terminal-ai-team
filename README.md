# Terminal AI Team

**Terminal AI Team**（指令名稱 `team`）是一套用純 C17 開發、零外部相依套件的跨平台終端機 AI 協作工具，支援 **Windows、macOS 與 Linux（含 WSL）**。

它可以幫你把 **Codex、Claude Code、agy、OpenCode** 四家命令列 AI 串成團隊：指定一家負責改程式、另一家負責唯讀審查；審查發現問題時能自動點名隊友多輪修正；中途斷線或額度用完也能保留修改、直接換另一家繼續審查；還可以打開**終端機左右分欄互動工作台（`team ui`）**即時追蹤與操作。

### 🎬 影片教學（約 2 分鐘，中文旁白）

[![team 使用教學影片](docs/tutorial-cover.jpg)](docs/team-tutorial.mp4)

點上方圖片即可觀看：從加入 PATH 開始，實際示範 `team relay`、`status`、`retry`、`send` 與 `team ui`。

---

## 一、系統需求與前置準備

### 1. 編譯工具（必備）
- **Git**（專案操作與差異比對會用到）
- **CMake 3.20 以上**
- **支援 C17 的 C 編譯器**：
  - **Windows**：Visual Studio（MSVC）或 MSYS2 MinGW-w64（搭配 Ninja）
  - **macOS**：Xcode Command Line Tools（`xcode-select --install`）
  - **Linux / WSL**：GCC 或 Clang

### 2. AI 命令列工具（依你平常使用的安裝與登入）
`team` 會呼叫你電腦上已安裝並登入的官方 CLI，四家之中只要有安裝你想用的即可（執行自動測試則完全不需要任何帳號）：
- `codex`（OpenAI Codex CLI）
- `claude`（Anthropic Claude Code）
- `agy`（Google Antigravity CLI）
- `opencode`（OpenCode CLI）

---

## 二、安裝與編譯教學

### 步驟 1：下載專案程式碼

```shell
git clone https://github.com/funshowme/terminal-ai-team.git
cd terminal-ai-team
```

### 步驟 2：依作業系統編譯

#### Windows（Visual Studio / MSVC）
在 PowerShell 執行：
```powershell
cmake -S . -B build
cmake --build build --config Release
```
編譯完成的執行檔在 `build\Release\team.exe`。

#### Windows（MSYS2 MinGW GCC + Ninja）
在 PowerShell 執行：
```powershell
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-windows
```
編譯完成的執行檔在 `build-windows\team.exe`。

#### macOS / Linux / WSL
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```
編譯完成的執行檔在 `./build/team`。

### 步驟 3：執行自動測試確認安裝正常（選用，無需登入 AI 帳號）

```shell
# Windows（Visual Studio）
ctest --test-dir build -C Release --output-on-failure

# Windows（MinGW + Ninja）
ctest --test-dir build-windows --output-on-failure

# macOS / Linux / WSL
ctest --test-dir build --output-on-failure
```

測試使用內建的模擬 AI，會自動驗證中文與空格路徑、即時輸出串流、多輪交接、重試與終端機分欄介面。

### 步驟 4：加入系統 PATH，在任何資料夾直接輸入 `team`（建議）

如果不想每次都輸入完整路徑（例如 `.\build\team`），可以把執行檔所在資料夾加進 PATH：

- **Windows（PowerShell，設定給目前使用者，重開終端機生效）**：
  ```powershell
  # 請把下方路徑換成你實際編譯出 team.exe 的資料夾
  $teamDir = "C:\path\to\terminal-ai-team\build-windows"
  $current = [Environment]::GetEnvironmentVariable("Path", "User")
  if ($current -notlike "*$teamDir*") {
      [Environment]::SetEnvironmentVariable("Path", "$current;$teamDir", "User")
  }
  ```
- **macOS / Linux（zsh 或 bash）**：
  ```bash
  # 請把下方路徑換成你實際編譯出 team 的資料夾
  echo 'export PATH="/path/to/terminal-ai-team/build:$PATH"' >> ~/.zshrc
  source ~/.zshrc
  ```
  （若使用 bash，請改寫入 `~/.bashrc`。）

設定完成後，重開終端機輸入 `team --help`（或直接 `team`）看到指令說明就代表成功。

---

## 三、快速上手

> **使用前提醒**：`team relay`、`team status`、`team retry`、`team send`、`team ui` 都是以 **Git 專案**為單位運作，目標資料夾（`--cwd`）需已初始化 Git 且有至少一次初始提交（commit）。

### 方式 A：打開左右分欄互動工作台（推薦）

在終端機執行：

```shell
team ui --cwd "/path/to/your-project"
```

畫面左欄會依時間列出這個專案的任務紀錄，右欄顯示選中任務的修改路徑、多輪交接時間軸與最新審查全文。

| 按鍵 | 功能說明 |
| --- | --- |
| `↑`、`↓` 或 `k`、`j` | 切換左欄任務（並回到右欄頂部） |
| `PgUp`、`PgDn` 或 `u`、`d` | 上下捲動右欄內容 |
| `n` | 在畫面中直接建立新任務（路徑以空白分隔，含空格請加引號） |
| `s` | 對選中的任務補充新指示（可指定換一位 AI 接手） |
| `r` | 重試失敗或被取消的審查（可更換審查 AI） |
| `R` | 重新讀取磁碟上的最新任務紀錄 |
| `q` 或 `Esc` | 安全離開並還原終端機畫面 |

- 執行任務時會即時顯示進度，完成後按 `Enter` 回到分欄。
- 加上 `--render-once`，或把輸入／輸出接到管線（非互動終端機）時，會自動安全降級輸出單幀純文字（無 ANSI 控制碼），可搭配 `--width 60..300` 與 `--height 14..120`（預設 `100 × 28`）。

---

### 方式 B：使用指令操作（適合自動化或腳本）

以下指令的 `--cwd` 都是指「目標 Git 專案的資料夾路徑」。

#### 1. 派兩位 AI 接力修改與審查：`team relay`

```shell
# 預設：Codex 修改 → Claude Code 審查
team relay --cwd ./my-project --task "修好計算平均值的 bug" -- main.c

# 自由指定四家 AI（codex / claude / agy / opencode）
team relay --cwd ./my-project --editor agy --reviewer opencode --task "補上檔案結尾換行" -- hello.txt

# 開啟多輪自動交接（最多 3 輪，預設 1 輪，範圍 1–10）
team relay --cwd ./my-project --max-rounds 3 --task "重構解析函式並通過審查" -- src/parser.c
```

- `--editor AGENT`：負責修改檔案的 AI（預設 `codex`）。
- `--reviewer AGENT`：負責唯讀審查的 AI（預設 `claude`）。
- `--` 後面放允許修改與送審的既有追蹤檔案路徑（可列多個）。

#### 2. 查看任務紀錄與進度：`team status`

```shell
# 查看最新一筆任務摘要與近期任務清單
team status --cwd ./my-project

# 查看指定任務的完整時間軸與審查結論
team status --cwd ./my-project --run <RUN_ID>
```

關掉終端機重開後紀錄依然保留，隨時都能查到當時是誰改、誰審、改了哪些檔案以及能不能重試。

#### 3. 審查失敗時只重跑審查（不重改程式）：`team retry`

當修改 AI 已經改好檔案，但審查 AI 突然斷線、未登入或額度用完時：

```shell
# 保留修改結果，只重跑原本的審查 AI
team retry --cwd ./my-project

# 也可以直接換另一家 AI 接手審查
team retry --cwd ./my-project --reviewer opencode

# 指定重試某個舊任務編號
team retry --cwd ./my-project --run <RUN_ID> --reviewer claude
```

`team retry` 會先核對目前 `HEAD` 與當初一致，再把既有修改交給審查 AI；如果任務已成功、在修改階段就失敗，或 `HEAD` 已變動，則會拒絕並回傳非 `0`。

#### 4. 對同一個任務補充新指示：`team send`

```shell
# 延續最新任務與原本的兩位 AI 繼續修正
team send --cwd ./my-project --message "也請處理輸入為空字串的情況"

# 補充指示並改由 opencode 修改、最多跑 2 輪
team send --cwd ./my-project --editor opencode --max-rounds 2 --message "補上錯誤處理"
```

補充指示會延續同一個任務編號與指定檔案路徑，並把新輪次記錄到同一條時間軸裡。

---

## 四、進階功能

### AI 主動點名交接（`HANDOFF`）

當 `--max-rounds` 設為 `2` 到 `10` 時，審查 AI 若認為還需要修改，只要在回應中獨立一行寫下：

```text
HANDOFF: @opencode 請補上檔案結尾的換行符號
```

`team` 會自動讀取第一條有效的 `HANDOFF:` 指示，交給被點名的 AI（支援 `@codex`、`@claude`、`@agy`、`@opencode`）修改原路徑，再把相對於初始提交的完整差異送回同一位審查 AI。若到達最後一輪仍出現 `HANDOFF:`，系統會保存審查內容，將狀態標記為 `handoff_limit` 並回傳 `1`，避免無限迴圈消耗額度。

### 單純執行受管理的子程序：`team run`

```shell
team run [--cwd DIRECTORY] [--timeout-ms N] -- PROGRAM [ARG ...]
```

例如：

```shell
team run -- git --version
```

支援即時轉送標準輸出／錯誤、設定逾時（預設 300 秒），並在逾時或按 `Ctrl+C` 時清理整個子程序群組（Linux / macOS 使用 POSIX 程序群組；Windows 使用 Job Object）。

### 環境變數設定（自訂執行檔與模型）

- **指定執行檔路徑**：設定 `TEAM_CODEX`、`TEAM_CLAUDE`、`TEAM_AGY`、`TEAM_OPENCODE` 為受信任的絕對路徑。Windows 支援含中文與空格的 UTF-8 路徑，且會自動將 npm 版的 `opencode.cmd` 解析成原生 `opencode.exe`。
- **指定模型名稱**：設定 `TEAM_CODEX_MODEL`、`TEAM_CLAUDE_MODEL`、`TEAM_AGY_MODEL`、`TEAM_OPENCODE_MODEL`；未設定時由各 CLI 使用預設模型。

---

## 五、安全隔離與資料存放

- **審查唯讀隔離**：審查 AI 一律在獨立的空暫存目錄啟動，只會透過標準輸入收到任務背景與指定路徑的 Git 差異（差異上限 `256 KiB`），不會直接接觸你的專案目錄：
  - `claude`：強制驗證內建工具與 MCP 清單為空。
  - `codex`：`--sandbox read-only --skip-git-repo-check`。
  - `agy`：`--mode plan`。
  - `opencode`：`run --format json --archived --agent plan`。
- **修改權限範圍**：`codex` 使用 `--sandbox workspace-write`、`claude` 使用 `--permission-mode acceptEdits --allowedTools Edit,Write,Read`、`agy` 使用 `--mode accept-edits`、`opencode` 使用 `run --format json --archived --auto`。
- **紀錄不污染專案**：所有任務紀錄透過 `git rev-parse --git-dir` 以原子寫入保存在 `<git-dir>/team/runs/<run_id>.json` 與 `<git-dir>/team/latest`，不會出現在 `git status` 中，同時相容一般儲存庫與 `git worktree`。
- **輸出格式**：在互動終端機會自動美化 Markdown（標題、粗體、清單與程式碼區塊）；導向檔案或管線時保留原始 Markdown，方便存檔。

---

## 六、退出碼對照表

`--timeout-ms` 以單次子程序計算，預設為 `300000` 毫秒（5 分鐘）。

| 退出碼 | 意義說明 |
| --- | --- |
| `0` | 成功（`team relay` / `retry` / `send` 已取得審查結論；`team status` 查詢完成） |
| `1` | 接力、審查失敗、達到 `handoff_limit` 上限或查無指定任務 |
| `2` | 指令用法或參數錯誤（例如不支援的 AI 名稱、超出範圍的輪數） |
| `124` | 執行逾時 |
| `125` | 找不到程式、無法啟動或通訊失敗 |
| `126` | AI CLI 登入驗證失敗（請先登入對應 CLI） |
| `127` | 觸及用量或速率限制（可用 `team retry --reviewer <其他AI>` 換手） |
| `130` | 使用者按 `Ctrl+C` 取消 |

---

## 參考資料

- [Codex JSON 事件契約](https://developers.openai.com/blog/eval-skills)
- [Claude Code 指令參考](https://code.claude.com/docs/en/cli-reference)
