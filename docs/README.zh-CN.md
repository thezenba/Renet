# Renet — Vagante 本地与 PurrNet 联机模组

<p align="center">
  <a href="../README.md">English</a> |
  <a href="README.pt-BR.md">Português (BR)</a> |
  <a href="README.es.md">Español</a> |
  <b>简体中文</b> |
  <a href="README.zh-TW.md">繁體中文</a> |
  <a href="README.fr.md">Français</a> |
  <a href="README.it.md">Italiano</a> |
  <a href="README.de.md">Deutsch</a> |
  <a href="README.ja.md">日本語</a> |
  <a href="README.ko.md">한국어</a> |
  <a href="README.ru.md">Русский</a> |
  <a href="README.ar.md">العربية</a> |
  <a href="README.hi.md">हिन्दी</a>
</p>

**Renet** 是一个**开源**模组（C17 / C++17，32 位 x86），使用原生 **[PurrNet Cheetah](https://purrnet.dev)** 网络层替代 **Vagante** 的联机传输：

- **无需端口转发、无需依赖 Steam 服务器**，通过 6 位房间码连接官方 **PurrLay** 中继（包含 **`brazil`** 节点）或自建 WebRTC 中继。
- **支持局域网（LAN）/ 直连 IP / VPN**（Radmin、ZeroTier、Tailscale），自动发现局域网房间。
- **非视频串流**（Parsec / Remote Play 的直接替代方案）：每位玩家都在自己电脑上原生运行 Vagante，满帧流畅、各自使用键盘或手柄。

> **原始游戏文件完全不变：** Renet **从不**修改磁盘上的 `vagante.exe`、`data.vra` 或 `steam_api.dll`。

---

## 为什么只是一个 `version.dll`？（以及为什么可以放心使用）

当一个模组要求把 `.dll` 放入游戏目录时，保持谨慎是非常正常的。以下是它的工作原理与验证方式：

1. **为什么叫 `version.dll`？**
   原版 `vagante.exe` 会导入 Windows 的 `VERSION.dll` 读取版本信息。将 `version.dll` 放在游戏目录下后，Windows 会自动加载它——这是 Windows 模组中常见的 *DLL 代理（DLL Proxy）* 技术。`SysWOW64\version.dll` 的全部 **17 个原始导出函数**均会正常转发（见 `src/version_proxy.cpp` 和 `src/version.def`）。

2. **Renet 会做什么（以及不会做什么）**
   - ✅ 仅**在内存中**拦截 `steam_api.dll` 的联机/大厅调用（Steam 开启时，成就、创意工坊和手柄仍可正常使用）。
   - ✅ 开启本地 UDP 端口（`7777` 与局域网发现端口 `47777`）用于本地联机。
   - ✅ 仅在 `hybrid` 或 `purrnet` 模式下连接官方中继 `https://purrtransport.purrservers.com`（或你在 `Renet/renet.ini` 中配置的地址）。
   - ✅ 使用 OpenGL/GDI+ 绘制 `F9` 面板与简洁状态角标。
   - ❌ **不会**修改 `vagante.exe`、`data.vra` 或 `steam_api.dll`。
   - ❌ **不会**读取个人文件、浏览器、密码或 Discord，也不执行系统命令。
   - ❌ **不会**修改 Windows 注册表，不安装服务或开机自启。
   - ❌ **不会**下载任何外部可执行文件或 DLL。

3. **100% 开源，可自行从源码编译**
   - 完整源代码位于 [`src/`](../src/)。
   - [`third_party/purrnet/`](../third_party/purrnet/) 中的 **PurrNet Cheetah** 为官方 MIT 许可源码（来源提交见 [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)，许可见 [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)）。
   - 如果不想使用预编译文件，可以直接运行 `compile.cmd` 自行编译 `version.dll`。

4. **关于杀毒软件误报**
   小型、未购买商业代码签名证书的 DLL 有时会触发启发式误报。你可以使用以下命令校验 `v1.0.0` 发布文件的 SHA-256：

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256（`v1.0.0` — `version.dll`）：**
   ```
   210f8c3de09ef8f844e8699d202777bb04d8577dd329e4663a2c26d81c22fa0d
   ```

---

## 安装方法

1. 在 **[Releases](https://github.com/thezenba/Renet/releases)** 下载 `version.dll`（或使用 `compile.cmd` 编译）。
2. 关闭 Vagante。
3. 将 `version.dll` 放入游戏主目录，**与 `vagante.exe` 放在同一文件夹**。
   - *（可选）* 如果将仓库克隆到了游戏目录下的 `Renet\` 文件夹，直接运行 `Renet\Instalar.cmd`。
4. 正常启动 Vagante，按 **`F9`** 打开面板。

> **无需配置 `renet.ini`：** 如果不存在，Renet 会自动创建 `Renet\` 文件夹并默认使用 **`hybrid`** 模式（LAN + PurrNet）。  
> 所有联机玩家请确保使用**相同版本的 Vagante**（以及相同的玩法模组）。

---

## 如何卸载（5 秒完成，无残留）

1. **关闭 Vagante。**
2. **删除游戏目录中的 `version.dll`** *（或运行 `Renet\Desinstalar.cmd`）*。
3. *（可选）* 删除 **`Renet\`** 文件夹以清除配置文件和日志。

由于 `vagante.exe`、`data.vra` 和 `steam_api.dll` 从未被修改，游戏会立刻恢复原版状态，无需在 Steam 中验证文件完整性。

> **提示：** 如果只想临时禁用而不删除文件，可在游戏内按 **`F9`** 将模式切换为 **Steam Original**。

---

## 使用说明

- **互联网联机（6 位房间码，无需端口转发）：** 房主按 **`F9`** → **Hospedar Partida** → 点击 **Copiar** 复制房间码发给其他玩家。其他玩家按 **`F9`** → 点击 **Colar**（或 `Ctrl+V`）粘贴 → 点击 **Entrar na Sala**。
- **局域网 / VPN / 直连 IP：** 房间会自动出现在 **`F9`** 的局域网列表中；或在 IP 输入框填写 `IP:7777` 后点击 **Conectar IP**。
- **网络模式（`F9` 或 `Renet/renet.ini`）：** `hybrid`（默认，LAN + PurrNet）、`local`、`purrnet`、`steam`。

> **说明：** 当前游戏内 `F9` 面板文字为葡萄牙语。

---

## 配置与编译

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

命令行参数：`--renet-host`、`--renet-join <CODE>`、`--renet-ip <IP:PORT>`、`--renet-name <NAME>`、`--renet-port <PORT>`、`--renet-mode <MODE>`、`--renet-relay <URL>`、`--renet-id <N>`。  
兼容 **`VaganteContinue.dll`**、**`NGPlusTrainer`（`dinput8.dll`）** 和 **`openal32.dll`**。  
编译（Visual Studio Build Tools x86，C17/C++17，静态链接 `/MT`）：`compile.cmd`。

---

## 致谢与许可

- **PurrNet / Cheetah**（[`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)）：MIT 许可证（见 [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)，上游提交见 [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)）。
