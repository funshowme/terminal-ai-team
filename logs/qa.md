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
