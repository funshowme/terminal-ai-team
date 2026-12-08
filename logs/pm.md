# 專案管理進度

## 2026-12-07

- 建立 C17／CMake 專案與同一套子程序介面。Windows 使用 Win32 管線和 Job Object。Linux 和 macOS 共用 POSIX 程序群組。
- 實作 `team run`，支援即時輸出、指定工作目錄、逾時與中斷取消。加入模擬 AI 和三平台 GitHub Actions 設定。
- Windows（MinGW）與 Ubuntu（WSL）各跑完 5 項測試，全部通過。兩邊也實際用 `team run` 啟動 Git。Ubuntu 額外驗證中斷訊號使執行器回傳 130。
- macOS 尚未執行測試。專案尚無遠端儲存庫。下一步接上 Codex 與 Claude Code，保存對話 ID 並驗證一次交接。
- 依 Sean 指定，將桌面的 terminal project 設為後續開發目錄。已在該路徑重建，Windows 與 Ubuntu（WSL）各通過 5 項測試。
- Sean 建立 funshowme/terminal-ai-team。已連結桌面專案到 origin，將 C17 骨架、測試與三平台工作流程納入初次提交。

### Codex 與 Claude Code 接力開工

- 首次提交已上 GitHub，Windows、Linux、macOS 建置與測試通過。
- 後端工程師負責 C17 接力實作，分支 wip/backend。驗收目標是 Codex 實作、Claude Code 唯讀審查、保留對話 ID，並處理失敗與取消。
- 測試工程師先準備隔離測資與失敗情境，分支 wip/qa。收到實作分支和命令契約後，由我安排整合驗收。
- Sean 已調整模型，兩項工作已排入各自的隊列。等待隊友交件。
- 核對 wip/qa 的 1646cc6，既有三平台 CI 通過；自行重跑 Windows 驗收工具自驗 10/10。驗收工具尚未接上產品；後端仍在實作，等接力命令與事件契約交件再接整合測試。
- 核對後端 wip/backend 37bfc66 和遠端三平台 CI 結果，皆通過。後端回報 Windows 隔離專案以模型覆寫完成一次真實接力；未自行重現該次。已交 QA 對接實際命令，獨立驗收精確差異、唯讀審查、錯誤和取消，待交件。
- 獨立 QA（wip/qa dee428e）回報 Windows 與 WSL 各 10/10 且完成 Windows 真實接力。Windows 覆寫 Codex／Claude 執行檔若含中文，對應階段回傳 125；已核對兩處仍讀窄字元環境變數，已派後端修正兩路並補回歸。修正交件後再驗兩條中文路徑與 macOS 獨立 10 案，main 保留基準。
- 後端 wip/backend 31a1136 修正 Windows 執行檔及模型覆寫的字元編碼，我已核對三平台 CI 通過。已派 QA 針對兩個中文執行檔覆寫案例與 macOS 獨立 10 案複驗。
- 獨立 QA 已確認 Windows 中文覆寫兩案修復，且 Windows、Linux、macOS 各 10 項接力通過。已核對受驗版本 31a1136、QA CI 47819668996，並建立草稿 PR #1 供 Sean 審閱。PR 以 wip/backend 對 main，獨立驗收證據附於描述，待 Sean 決定合併。
- 依 Sean 要求準備 PR #1 的 Windows 本機試玩。桌面專案的 build-preview 以固定版本 31a1136 建置，附 play-relay.cmd，每次建立隔離示範 repo。Windows CTest 16/16，另用真實 Codex 和 Claude Code 跑過啟動器，僅 hello.txt 更新為 Hello, AI team.，並取得無需修正的 Claude 審查。主工作樹仍乾淨。
- Sean 確認合併 PR #1。已把試玩確認的 Markdown／底線變更納入接力 PR，精確版 34ecc60 通過三平台 CI。已合併至 main 59dc3b1，桌面專案已快轉同步，合併後本機 Windows 建置與 17 項測試通過。

## 2026-12-07 23:03 里程碑 2-1：任務紀錄、team status 與 team retry
- Sean 確認按部就班推進第 1 步（任務紀錄與只重跑審查）。
- 已派工給後端工程師於獨立分支 wip/backend-status-retry（基於 origin/main @ 59dc3b1）以純 C17 實作 <git-dir>/team/runs/<run_id>.json 持久化紀錄、	eam status 與 	eam retry，並補齊三平台 CTest 與中文路徑測試。
- 依派工規範，待後端交件且三平台 CI 全綠後，再派測試和部屬工程師進行獨立驗收與真實 CLI 實測。

## 2026-12-07 23:45 後端交付 5b8b04b，轉交 QA 獨立驗收
- 後端工程師交付 wip/backend-status-retry @ 5b8b04b（Windows CTest 23/23、WSL 25/25、GitHub Actions Ubuntu 與 Windows 皆綠燈，macOS 排隊中）。
- 已確認桌面 main (59dc3b1) 未變動，並派測試和部屬工程師獨立驗證離線測試、中文路徑、真實 Codex 修改後只重跑真實 Claude 審查的完整流程，以及追蹤 macOS CI。
- 註：管理員此終端機查詢 GitHub API／push 仍遇 TLS 憑證檢查（SEC_E_UNTRUSTED_ROOT），未繞過，本紀錄暫存本機 wip/pm。

## 2026-12-08 00:00 獨立驗收完成，已開草稿 PR #2
- 測試和部屬工程師完成 wip/backend-status-retry @ 5b8b04b 獨立驗收（未發現程式缺陷）：Windows CTest 23/23、Windows/WSL 獨立接力 10/10 + status/retry 5/5 全過，並跑通 Windows 真實 Claude Code team retry（不重跑 Codex、保留修改、retry_count=1）。
- 外部環境項目：真實 Codex 目前觸及用量上限 (exit 127)；run 47854912976 的 macOS CI 因 GitHub 託管機台配額遭取消；本機 git push 遇 TLS 憑證檢查（wip/qa @ 1348276 與 wip/pm 暫存本機）。
- 已透過 GitHub MCP 建立草稿 PR #2 (https://github.com/funshowme/terminal-ai-team/pull/2) 並重觸發三平台 CI，待 Sean 決定是否合併或先本機試玩。

## 2026-12-08 00:12 PR #2 已合併至 GitHub main
- Sean 確認合併，已將草稿 PR #2 轉為正式並合併進 GitHub origin/main (32abb10ef3df2ba514bdd712c33143f001cbc843)。
- 本機桌面專案 (C:\Users\user\Desktop\terminal project) 執行 git pull 仍遇 Windows schannel 憑證檢查錯誤 (SEC_E_UNTRUSTED_ROOT)，未繞過，故本機桌面 main 暫時仍停在 59dc3b1，待憑證問題排除後再 git pull 即可無衝突同步。

## 2026-12-08 00:30 里程碑 2-2 開工：接入 agy 與 OpenCode
- 已實測確認本機 agy (-p --output-format stream-json --disable-slash-commands --mode accept-edits/plan) 與 opencode (run --format json --archived --auto/--agent plan) 的實際 CLI 旗標。
- 已派工給後端工程師於獨立分支 wip/backend-multi-cli（基於 main @ 32abb10）實作 codex / claude / agy / opencode 四家可插拔轉接器：新增 --editor / --reviewer（預設仍為 codex / claude）、支援 team retry --reviewer 換審查 AI，並補齊跨組合與中文路徑測試。
- 依派工規範，待後端交件後再派測試和部屬工程師進行獨立驗收。

## 2026-12-08 00:46 後端交付 f30795a（四家 AI 接力），轉交 QA 獨立驗收
- 後端工程師交付 wip/backend-multi-cli @ f30795a：支援 codex/claude/agy/opencode 四家可插拔 --editor/--reviewer 與 team retry --reviewer 換審查 AI，Windows CTest 29/29、WSL 31/31、三平台 GitHub Actions CI (47869302985) 全綠，並實測通過本機真實 opencode 隔離審查（本機 agy 尚未登入）。
- 已核對桌面 main (32abb10) 未變動，並派測試和部屬工程師進行獨立離線驗收、跨組合與中文路徑檢查、真實 opencode 換手重試實測與三平台 CI 複查。

## 2026-12-08 00:52 里程碑 2-2 獨立驗收通過，已開草稿 PR #3
- 測試和部屬工程師完成 wip/backend-multi-cli @ f30795a 獨立驗收（Status: done，0 缺陷）：Windows CTest 29/29、Windows/WSL 獨立接力 10/10 + status/retry 5/5 + multi_cli (Win 6/6, WSL 5/5) 全過；跑通 Windows 真實 opencode 換手重試（自動解析 opencode.cmd）；三平台官方 CI (47869302985) 全綠（Ubuntu 17s、Windows 53s、macOS 28s）。
- 已建立草稿 PR #3 (https://github.com/funshowme/terminal-ai-team/pull/3)，待 Sean 決定是否合併或先試玩。

## 2026-12-08 00:57 PR #3 已合併至 GitHub main
- Sean 確認合併，已將草稿 PR #3 轉正式並合併至 GitHub origin/main (2402037c58b1d140137ffcfbc5c61d15e78ca624)。
- 本機桌面同步結果：git pull 退出碼 1。

## 2026-12-08 01:00 里程碑 3-1 開工：AI 主動點名交接與 team send
- 已確認桌面主線同步至 main @ 2402037。
- 依步驟拆分為 3-1（AI 主動交接引擎與補充指示）與 3-2（終端機分欄工作台）。
- 已派工給後端工程師於獨立分支 wip/backend-handoff-send 實作 --max-rounds N 與 HANDOFF: @<agent> 多輪交接循環、team send 補充指示、多輪時間軸持久化與 team status 時間軸顯示。

## 2026-12-08 01:23 後端交付 fb050fb（3-1 主動交接與 team send），轉交 QA 獨立驗收
- 後端工程師交付 wip/backend-handoff-send @ fb050fb：實作 --max-rounds 多輪 HANDOFF: @<agent> 交接循環、達上限回傳 1、team send 補充指示與持久化時間軸；Windows CTest 35/35、WSL 37/37，遠端 Windows/Linux CI (47874728984) 通過（macOS 因 GitHub 託管機台未分配而結束）。
- 已核對桌面 main (2402037) 未變動，已派測試和部屬工程師獨立驗收（待開草稿 PR #4 時亦會自動重觸發 macOS CI）。

## 2026-12-08 01:27 里程碑 3-1 獨立驗收通過，已開草稿 PR #4
- 測試和部屬工程師完成 wip/backend-handoff-send @ fb050fb 獨立驗收（Status: done，0 缺陷，紀錄已推至 origin/wip/qa @ 3b23a8c）：Windows CTest 35/35、Windows/WSL 獨立套件全過、Windows 真實 opencode 審查 team send 實測通過。
- 已建立草稿 PR #4 (https://github.com/funshowme/terminal-ai-team/pull/4) 並重觸發三平台 CI，待 Sean 決定是否合併或先試玩。

## 2026-12-08 01:31 PR #4 已合併同步，里程碑 3-2（終端機分欄工作台）開工
- Sean 授權直接往下做並合併推送，去休息。
- PR #4 已合併至 origin/main (6f8667b5cd3976b3d0ea941ff7d59e21fc4a1ab2)，桌面專案已自動快轉同步並通過 Windows CTest 35/35。
- 已派工給後端工程師於獨立分支 wip/backend-tui 實作純 C17 終端機左右分欄工作台 team ui（零外部套件、支援鍵盤切換／捲動／新建任務／補充指示／重試審查與 --render-once 跨平台測試）。

## 2026-12-08 02:26 里程碑 3-2（team ui）待查 Windows MSVC 編譯錯誤
- 後端工程師交付 wip/backend-tui @ f079074：本機 Windows MinGW CTest 40/40、WSL 42/42 全過；透過公開 GitHub API 確認 run 47889441786 中 ubuntu-latest 與 macos-latest 皆已綠燈。
- 唯一阻擋：windows-latest (MSVC) 於 cmake --build build --config Release 失敗（job 146875343469）。因本機僅裝 MinGW、瀏覽器未登入 GitHub 且 gh 遇憑證驗證失敗（未繞過），無法讀取 Actions 詳細編譯錯誤行。
- 待 Sean 醒來貼回 job 146875343469 的錯誤訊息後，立刻交由後端修正、QA 驗收並合併。

## 2026-12-08 10:57 已定位 Windows MSVC 失敗根因並派回後端修正
- Sean 協助查出 run 47889441786 Windows MSVC 錯誤：src/ui.c 的 bool small 撞到 Windows rpcndr.h 的 #define small char 巨集 (C2632)。
- 已通知後端工程師將 small 改為 too_small，全檔清查 small/near/far/interface 等 Windows 巨集名稱，重跑本機測試並推送至 wip/backend-tui 確認 Windows CI 轉綠後交 QA 驗收。

## 2026-12-08 11:00｜里程碑 3-2 後端 MSVC 修正完成，派工 QA 獨立驗收
- 後端工程師已將 `src/ui.c` 的 `small` 改名為 `too_small` 並全掃 `src/` 避開 Windows 系統巨集，推送 `wip/backend-tui @ 91c7c32`。
- 三平台 GitHub Actions CI（run 47975068137：ubuntu-latest、windows-latest、macos-latest）已全綠。
- 已核對 `91c7c32` 改動與桌面 `main` 乾淨狀態，派交測試和部屬工程師進行獨立驗收。


## 2026-12-08 11:09｜里程碑 3-2 QA 驗收全過，PR #5 合併與桌面同步完成
- 測試和部屬工程師完成 `origin/wip/backend-tui @ 91c7c32` 獨立驗收（Windows 40/40 CTest + 回歸 + Win32 ConPTY 互動 3/3；WSL 零警告 + 回歸 + POSIX PTY 5/5；三平台 CI run 47975068137 全綠），紀錄推至 `origin/wip/qa @ 50531fe`。
- 依 Sean 事前授權建立並合併 PR #5（`main @ d3f6de7`）。
- 已自動同步桌面專案 `C:\Users\user\Desktop\terminal project` 至 `main @ d3f6de7`，重新編譯 Windows `team.exe` 零警告，本機 CTest 40/40 全數通過。三階段路線圖全部完成。

