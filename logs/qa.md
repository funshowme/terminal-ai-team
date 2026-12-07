# QA 工作紀錄

## 2026-12-07｜Terminal AI Team 接力驗收準備

- ✅ 完成。在基準 `5212d7a` 的獨立 worktree、`wip/qa` 分支交付 `tests/qa/` 方案、一次性 Git 測資、離線模擬與參數化腳本。本次只改 `tests/qa/` 與本紀錄。
- Windows 原生與 WSL Ubuntu 各 10/10 離線自驗通過。另在 Windows 驗證四個反例均被攔下，涵蓋 diff 多一行、錯誤會話 ID、審查程序寫檔，以及 Codex 失敗後仍派 Claude。
- 確認基準 GitHub Actions 三平台共三個工作完成且成功。本地 WSL 未安裝 CMake，原有 CTest 未在本次本機重跑；共用 CI 未修改。
- 尚待後端交付 CLI／事件／權限契約與 mock 注入方法。收到後依 `tests/qa/README.md` 實作薄轉接器，驗證 Terminal 實際輸出、唯讀權限、逾時與取消，再跑三平台整合及一次真正的雙 CLI 接力。離線自驗目前只涵蓋測試工具和模擬程序。
