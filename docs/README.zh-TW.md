# Renet — Vagante 本機與 PurrNet 連線模組

<p align="center">
  <a href="../README.md">English</a> |
  <a href="README.pt-BR.md">Português (BR)</a> |
  <a href="README.es.md">Español</a> |
  <a href="README.zh-CN.md">简体中文</a> |
  <b>繁體中文</b> |
  <a href="README.fr.md">Français</a> |
  <a href="README.it.md">Italiano</a> |
  <a href="README.de.md">Deutsch</a> |
  <a href="README.ja.md">日本語</a> |
  <a href="README.ko.md">한국어</a> |
  <a href="README.ru.md">Русский</a> |
  <a href="README.ar.md">العربية</a> |
  <a href="README.hi.md">हिन्दी</a>
</p>

**Renet** 是一個**開源**模組（C17 / C++17，32 位元 x86），使用原生 **[PurrNet Cheetah](https://purrnet.dev)** 網路層取代 **Vagante** 的連線傳輸：

- **免開通訊埠、免依賴 Steam 伺服器**，透過 6 碼房間代碼連接官方 **PurrLay** 中繼（包含 **`brazil`** 節點）或自架 WebRTC 中繼。
- **支援區域網路（LAN）/ 直連 IP / VPN**（Radmin、ZeroTier、Tailscale），自動搜尋區網房間。
- **非畫面串流**（Parsec / Remote Play 的直接替代方案）：每位玩家皆在本機原生執行 Vagante，流暢滿幀、各自使用鍵盤或手把。

> **原始遊戲檔案完全不變：** Renet **從不**修改硬碟上的 `vagante.exe`、`data.vra` 或 `steam_api.dll`。

---

## 為什麼只是一個 `version.dll`？（以及為什麼值得信任）

當模組要求將 `.dll` 放進遊戲資料夾時，保持謹慎是很正常的。以下說明它的運作原理與驗證方法：

1. **為什麼叫做 `version.dll`？**
   原版 `vagante.exe` 會匯入 Windows 的 `VERSION.dll` 讀取版本資訊。把 `version.dll` 放在遊戲資料夾內後，Windows 會自動載入它——這是常見的 *DLL 代理（DLL Proxy）* 技術。`SysWOW64\version.dll` 的全部 **17 個原始匯出函式**都會正常轉發（見 `src/version_proxy.cpp` 與 `src/version.def`）。

2. **Renet 會做什麼（以及不會做什麼）**
   - ✅ 僅**在記憶體中**攔截 `steam_api.dll` 的連線／大廳呼叫（Steam 開啟時，成就、工作坊與手把仍正常運作）。
   - ✅ 開啟本機 UDP 連接埠（`7777` 與區網探索 `47777`）供本機連線使用。
   - ✅ 僅在 `hybrid` 或 `purrnet` 模式下連線至 `https://purrtransport.purrservers.com`（或你在 `Renet/renet.ini` 中設定的中繼）。
   - ✅ 透過 OpenGL/GDI+ 繪製 `F9` 面板與精簡狀態徽章。
   - ❌ **不會**修改 `vagante.exe`、`data.vra` 或 `steam_api.dll`。
   - ❌ **不會**存取個人檔案、瀏覽器、密碼或 Discord，也不執行系統指令。
   - ❌ **不會**修改 Windows 登錄檔，不安裝服務或開機自動啟動。
   - ❌ **不會**下載任何外部執行檔或 DLL。

3. **100% 開源，可自行從原始碼編譯**
   - 完整原始碼位於 [`src/`](../src/)。
   - [`third_party/purrnet/`](../third_party/purrnet/) 中的 **PurrNet Cheetah** 為官方 MIT 授權原始碼（來源提交見 [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)，授權見 [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)）。
   - 你也可以直接執行 `compile.cmd` 自行編譯 `version.dll`。

4. **關於防毒軟體誤報**
   體積小且未購買商業程式碼簽章憑證的 DLL，有時會觸發啟發式誤報。可使用以下命令比對 `v1.0.0` 釋出檔的 SHA-256：

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256（`v1.0.0` — `version.dll`）：**
   ```
   210f8c3de09ef8f844e8699d202777bb04d8577dd329e4663a2c26d81c22fa0d
   ```

---

## 安裝方式

1. 從 **[Releases](https://github.com/thezenba/Renet/releases)** 下載 `version.dll`（或透過 `compile.cmd` 編譯）。
2. 關閉 Vagante。
3. 將 `version.dll` 放進遊戲主資料夾，**與 `vagante.exe` 同層**。
   - *（選用）* 若將本儲存庫複製至遊戲目錄內的 `Renet\`，可直接執行 `Renet\Instalar.cmd`。
4. 啟動 Vagante 並按下 **`F9`**。

> 不需要額外放置 `renet.ini`：Renet 會自動建立 `Renet\` 資料夾並預設啟用 **`hybrid`** 模式（LAN + PurrNet）。  
> 所有玩家請使用**相同版本的 Vagante**（以及相同的玩法模組）。

---

## 如何解除安裝（5 秒完成，無殘留）

1. **關閉 Vagante。**
2. **刪除遊戲資料夾中的 `version.dll`** *（或執行 `Renet\Desinstalar.cmd`）*。
3. *（選用）* 刪除 **`Renet\`** 資料夾以清除設定與記錄檔。

因為 `vagante.exe`、`data.vra` 與 `steam_api.dll` 從未被修改，遊戲會立即恢復原版狀態，無需在 Steam 驗證檔案完整性。

> **小提示：** 若只想暫時停用而不刪檔，可在遊戲內按 **`F9`** 將模式切換為 **Steam Original**。

---

## 使用說明

- **網際網路連線（6 碼房間代碼，免開通訊埠）：** 房主按 **`F9`** → **Hospedar Partida** → 點擊 **Copiar** 分享代碼。其他玩家按 **`F9`** → **Colar**（或 `Ctrl+V`）貼上 → **Entrar na Sala**。
- **區網 / VPN / 直連 IP：** 房間會自動出現在 **`F9`** 的區網清單；或輸入 `IP:7777` 後點擊 **Conectar IP**。
- **網路模式（`F9` 或 `Renet/renet.ini`）：** `hybrid`（預設，LAN + PurrNet）、`local`、`purrnet`、`steam`。

> **備註：** 目前遊戲內 `F9` 面板介面文字為葡萄牙文。

---

## 設定與編譯

```ini
[renet]
mode=hybrid
player_name=
udp_port=7777
discovery_port=47777
relay_url=https://purrtransport.purrservers.com
project_key=
pass_through_steam=1
show_hud=1
```

命令列參數：`--renet-host`、`--renet-join <CODE>`、`--renet-ip <IP:PORT>`、`--renet-name <NAME>`、`--renet-port <PORT>`、`--renet-mode <MODE>`、`--renet-relay <URL>`、`--renet-id <N>`。  
相容 **`VaganteContinue.dll`**、**`NGPlusTrainer`（`dinput8.dll`）** 與 **`openal32.dll`**。  
編譯（Visual Studio Build Tools x86，C17/C++17，靜態連結 `/MT`）：`compile.cmd`。

---

## 致謝與授權

- **PurrNet / Cheetah**（[`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)）：MIT 授權（見 [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)，上游提交見 [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)）。
