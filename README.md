# Terminal AI Team

用純 C17 開發的跨平台終端機協作工具。第一個里程碑是子程序執行器，可指定工作目錄、即時轉送標準輸出與錯誤訊息，並在取消或逾時時清理受管理的子程序。測試使用模擬 AI，無需帳號。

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

預設逾時為 300 秒。逾時回傳 124，啟動或執行器出錯回傳 125，Ctrl+C 取消回傳 130。其餘情況轉送子程序的結束碼。子程序的標準輸入設為 EOF，輸出原樣送回終端機。Windows 請指定原生執行檔。目前 CLI 只提供 run。

Linux 和 macOS 透過 POSIX 程序群組進行清理，Windows 用 Job Object。會自行脫離群組或交給既有外部服務的工作需由該服務停止。

下一個里程碑是接上 Codex 和 Claude Code，解析兩家的 JSON 事件並保存對話 ID，跑通一次實作與審查交接。
