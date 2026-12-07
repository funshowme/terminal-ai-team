# Terminal AI Team 接力驗收

基準為 main **5212d7a**。本目錄需要 Python 3.9+ 和 Git。驗收腳本每案例建立新的 Git repo，路徑與檔名均含中文和空格，離開後自動清除。自驗使用獨立的模擬程序，無需帳號或金鑰。

## 現在可跑

~~~text
python -B tests/qa/relay_check.py --self-test
python -B tests/qa/relay_check.py --self-test --case success
~~~

共 10 案。成功案將獨立 Git repo 產生的預期 patch 與 Claude 收到的原始位元組逐一比對，檢查 Codex 的修改範圍、Claude 前後的工作目錄與 Git 狀態，並從終端輸出核對審查文字和兩家 session ID（會話識別碼）。

另外驗證 Codex 一般失敗時不派 Claude，以及兩家各自的未登入、額度耗盡、逾時和取消。逾時和取消案先確認程序已啟動，再確認它沒活到寫入延遲標記。Windows／Linux／macOS 都可用同一條命令。自驗通過代表測試工具與測資可跑。

## 串接與發版門檻

1. 對齊接力命令、兩家 CLI 注入方法、事件格式、diff 範圍、session ID、退出碼／錯誤格式，以及 timeout／取消作用範圍。以下介面供 QA 串接，產品 CLI 可有自己的介面。
2. 加入薄轉接器，實際呼叫 Terminal，讓產品以測試設定啟動模擬 CLI。由模擬 CLI 記錄實際收到的 diff 和啟動資料。轉接器保留 Terminal 原始 stdout／stderr，並依產品事件轉出結果。遇到未知或缺少的事件應直接失敗。離線測試不得啟動真正的 CLI；若無注入介面，記錄為整合缺口。
3. 對已建置的 Terminal 跑 10 案，另跑原有 5 案 CTest。請 CI 維護者將驗收命令納入 Windows、Linux、macOS 矩陣。Linux／macOS 透過 SIGINT 觸發取消，Windows 用支援主控台事件的程序群組傳 CTRL_BREAK_EVENT，確認實際退出碼和子程序結束。若 Windows 執行環境無可用主控台，記錄取消案未驗。
4. 在已登入、獲准使用的環境用真正 Codex 和 Claude Code 跑一次小型接力，核對 Codex 的變更、Claude 的審查及兩家 session ID。若帳號或額度不可用，保留離線結果，回報實機接力未驗。登入和額度錯誤以離線模擬重現，不更動帳號。

## QA 轉接介面

~~~text
python -B tests/qa/relay_check.py --adapter <Python或轉接器的絕對路徑> <其餘參數>
~~~

腳本在 argv 尾端加上絕對路徑的 UTF-8 JSON 清單，並把 stdin 關閉。轉接器必須用參數陣列啟動 Terminal，支援含空格路徑。清單欄位如下。

| 欄位 | 用法 |
| --- | --- |
| case | 把該案例指定給模擬 CLI。案例名稱可用 `--help` 查看。 |
| repo | 可修改的一次性 repo，初始只有一個提交。Codex 成功時只改 `資料/接力 樣本.txt` 的 `status = draft` 為 `status = ready`，保留 UTF-8、LF 與其餘文字。 |
| evidence | 寫入下表證據的目錄，位於 repo 外。 |
| timeout_ms | 逾時案的階段上限，單位為毫秒。若產品只提供整體逾時，確認開始階段後對齊預期再跑。 |
| cancel_request | 腳本確認目標程序啟動後建立的檔案。轉接器看到後，對實際 Terminal 發出取消。 |

| 證據 | 來源與格式 |
| --- | --- |
| codex.ready、claude.ready | 各模擬程序開始處理後寫 UNIX epoch 秒數，可帶小數。Claude 應先記錄實際收到的資料。 |
| claude.diff | 模擬 Claude 從 stdin、argv 或其他正式流程取得的原始 patch 位元組。不能重新用 Git 產生來填寫期望值。 |
| claude.before.json | 模擬 Claude 寫下審查前的快照，可呼叫 `relay_check.snapshot(repo)`。 |
| codex.survived、claude.survived | 逾時或取消案的模擬程序若仍存活，啟動後 3 秒寫入供驗收檢查。 |
| result.json | 轉接器依實際產品行為輸出 `stage`、`status`、布林值 `terminal_ok`。失敗時另附已顯示的 `diagnostic`。轉接器完成取證後退出 0，產品退出碼則由轉接器依契約驗證，包括正確映射逾時與取消。 |

成功畫面應顯示模擬 Codex 的 `qa-codex-session-0021`、模擬 Claude 的 `qa-claude-session-0042` 和審查文字 `QA_REVIEW_0042：唯讀審查已完成`。可從 `mock_relay.py` 重用模擬程序的資料，在實際 CLI 格式確定後調整接線。唯讀驗收須加查 Claude 的實際權限選項，並以一次刻意寫檔的模擬確認拒絕，單靠 Git 快照只能驗證觀察到的檔案與 Git 狀態沒變。

合併門檻是三平台原有測試與整合案例全過，並有一次真實接力紀錄。保留案例結果及脫敏畫面，隱去真實 session ID、帳號與 token。

## 對後端 37bfc66 執行獨立驗收

從 Git 工作樹建置該版本的 `team`。另外在 QA 工作樹編譯 `provider_entry.c` 為原生 mock 啟動器。Windows MinGW 用 `gcc -std=c17 -municode tests/qa/provider_entry.c -o mock.exe`；Linux／macOS 用 `cc -std=c17 -D_POSIX_C_SOURCE=200809L tests/qa/provider_entry.c -o mock`。測試可執行檔建議放在工作樹外的暫存目錄。

~~~text
python -B tests/qa/relay_check.py --adapter <Python絕對路徑> -B <terminal_adapter.py絕對路徑> <team絕對路徑> <mock絕對路徑>
~~~

轉接器實際呼叫 `team relay`，比對 Git patch 位元組與退出碼。Claude 的 mock 檢查空工作目錄、空工具與 MCP 設定、停用 hooks 和過濾後的輸入，結束後確認該目錄已清除。取消案在 mock 的後代程序確定啟動後，向 Terminal 發出 Windows 主控台 CTRL_BREAK_EVENT 或 POSIX SIGINT，等到原本應寫下存活標記的時間再核對。

### Windows 中文 CLI 程式路徑重現

1. 複製同一原生 mock 到 `ASCII space/mock CLI.exe` 與 `中文 路徑/模擬 CLI.exe`。
2. 使用 `--case success` 執行上述命令。該轉接器可接受兩個不同的 mock 路徑，依序給 Codex 和 Claude。
3. 兩個都使用英文空格路徑時通過。只要其中一個使用中文路徑，該階段就以 125 退出並顯示無法啟動。預期兩種絕對路徑都能啟動。中文 repo 與中文檔名使用英文 mock 路徑時均通過。

### 真實 CLI 冒煙測試

以下命令只在已有登入及執行授權時使用。腳本在隔離 repo 跑一次接力，輸出會話 ID 皆脫敏，且只紀錄審查文字是否存在與 patch 的 SHA-256。

~~~text
python -B tests/qa/real_relay_smoke.py --team <team> --codex <codex> --claude <claude> --codex-model gpt-5.6-sol
~~~
