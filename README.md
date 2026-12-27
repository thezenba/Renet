# Renet — Local & PurrNet Multiplayer for Vagante

<p align="center">
  <b>English</b> |
  <a href="docs/README.pt-BR.md">Português (BR)</a> |
  <a href="docs/README.es.md">Español</a> |
  <a href="docs/README.zh-CN.md">简体中文</a> |
  <a href="docs/README.zh-TW.md">繁體中文</a> |
  <a href="docs/README.fr.md">Français</a> |
  <a href="docs/README.it.md">Italiano</a> |
  <a href="docs/README.de.md">Deutsch</a> |
  <a href="docs/README.ja.md">日本語</a> |
  <a href="docs/README.ko.md">한국어</a> |
  <a href="docs/README.ru.md">Русский</a> |
  <a href="docs/README.ar.md">العربية</a> |
  <a href="docs/README.hi.md">हिन्दी</a>
</p>

**Renet** is an **open-source** mod (C17 / C++17, 32-bit x86) that replaces **Vagante**'s multiplayer transport with the native **[PurrNet Cheetah](https://purrnet.dev)** networking layer, letting you play co-op:

- **Over the internet with no port forwarding and no Steam servers**, using a 6-character room code via the official **PurrLay** relay (including a **`brazil`** region) or a self-hosted WebRTC relay.
- **Over LAN / Direct IP / VPN** (Radmin, ZeroTier, Tailscale) with automatic local network discovery.
- **Without video streaming** (a direct alternative to Parsec / Remote Play): every player runs their own native instance of Vagante at full frame rate with their own controller or keyboard.

> **Original game files stay untouched:** Renet **never** modifies `vagante.exe`, `data.vra`, or `steam_api.dll` on disk.

---

## Why is it just a `version.dll`? (and why you can trust it)

It is completely normal to be cautious when a mod asks you to drop a `.dll` into a game folder. Here is exactly how it works and how you can verify it yourself:

1. **Why is it named `version.dll`?**
   The original `vagante.exe` imports Windows' `VERSION.dll` to read version metadata. When a `version.dll` sits next to the executable, Windows loads it automatically — a standard Windows modding technique called a *DLL proxy*. All **17 original exports** from `SysWOW64\version.dll` are forwarded normally (`src/version_proxy.cpp` and `src/version.def`).

2. **What Renet does (and what it does NOT do)**
   - ✅ Intercepts **in memory** only `steam_api.dll` networking/lobby calls (achievements, Workshop, and controllers keep working when Steam is running).
   - ✅ Opens local UDP sockets (`7777` and LAN discovery beacon `47777`) for local play.
   - ✅ Connects to the public PurrNet relay (`https://purrtransport.purrservers.com`) — or the relay you set in `Renet/renet.ini` — only when using `hybrid` or `purrnet` mode.
   - ✅ Draws the `F9` panel and a compact status badge using OpenGL/GDI+.
   - ❌ Does **not** modify `vagante.exe`, `data.vra`, or `steam_api.dll`.
   - ❌ Does **not** access personal files, browsers, passwords, Discord, or run shell commands.
   - ❌ Does **not** edit the Windows Registry or install background services / startup entries.
   - ❌ Does **not** download any external executable or DLL.

3. **100% open-source and buildable from scratch**
   - The full mod source code is in [`src/`](src/).
   - The **PurrNet Cheetah** networking layer vendored in [`third_party/purrnet/`](third_party/purrnet/) is unmodified upstream MIT code (commit recorded in [`third_party/purrnet/UPSTREAM.txt`](third_party/purrnet/UPSTREAM.txt), license in [`third_party/purrnet/LICENSE`](third_party/purrnet/LICENSE)).
   - If you prefer not to use the prebuilt DLL from Releases, inspect the source and compile your own `version.dll` by running `compile.cmd`.

4. **About antivirus warnings (false positives)**
   A small, freshly compiled DLL without a paid code-signing certificate can occasionally trigger generic heuristic warnings from antivirus software — especially when using a *DLL proxy* and opening UDP sockets. You can verify the exact integrity of the `v1.0.1` release file using SHA-256:

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256 (`v1.0.1` — `version.dll`):**
   ```
   ada771d29e8ae337910cd0cadf167c7e40b504a7b9848429e3cfc821dd34e739
   ```

---

## Installation

1. Download `version.dll` from **[Releases](https://github.com/thezenba/Renet/releases)** (or build it with `compile.cmd`).
2. Close Vagante.
3. Place `version.dll` in the main game folder, **right next to `vagante.exe`**.
   - *(Optional)* If you cloned this repository into a `Renet\` folder inside the game directory, run `Renet\Instalar.cmd`.
4. Launch Vagante normally and press **`F9`**.

> **No config file required:** if `Renet/renet.ini` does not exist, Renet creates the `Renet\` folder automatically in **`hybrid`** mode (LAN + PurrNet).  
> All players should use the **same version of Vagante** (and the same gameplay mods, if any).

---

## How to Uninstall (in 5 seconds, zero leftovers)

If you want to remove the mod or immediately return to original Steam multiplayer:

1. **Close Vagante.**
2. **Delete `version.dll`** from the game folder *(or run `Renet\Desinstalar.cmd`)*.
3. *(Optional)* Delete the **`Renet\`** folder to remove generated settings and logs.

**That's it.** Because `vagante.exe`, `data.vra`, and `steam_api.dll` are never modified, the game immediately returns to its original state — you don't even need to run Steam's "Verify integrity of game files".

> **Tip:** To temporarily bypass Renet without deleting the file, press **`F9`** in-game and switch **Network Mode** to **Steam Original**.

---

## How to Play

### Over the internet (6-character room code — no port forwarding)
1. **Host:** launch the game → press **`F9`** → (optional) set your **Nickname** and click **Save** → click **Host Game** (*Hospedar Partida*).
2. Wait a few seconds for the 6-character **PurrNet Room Code** (e.g., `K7QF2M`). Click **Copy** and share it with the other players.
3. **Other players:** launch the game → press **`F9`** → (optional) set a **Nickname** → click **Paste** (or `Ctrl+V`) in the **Join by PurrNet Room Code** box → click **Join Room** (*Entrar na Sala*).

### Over LAN, same PC, or VPN (Radmin / ZeroTier / Tailscale)
- **Same network (LAN):** once the host clicks **Host Game**, the room appears automatically under **Discovered LAN Rooms** in the **`F9`** panel — click **Join** (*Entrar*).
- **Direct IP / VPN:** enter `IP:7777` in the **Direct IP** field and click **Connect IP** (*Conectar IP*).
- In **`hybrid`** mode (default), LAN discovery and PurrNet room codes work **at the same time**.

### Network modes (`F9` or `Renet/renet.ini`)
| Mode | Description |
|---|---|
| `hybrid` *(default)* | Local/LAN UDP + 6-character PurrNet Room simultaneously |
| `local` | LAN / Direct IP UDP only (no internet required) |
| `purrnet` | PurrNet Room over the internet only |
| `steam` | Bypasses Renet and forwards everything to original Steam |

> **Note:** The current in-game `F9` overlay UI labels are displayed in Portuguese (`Hospedar Partida`, `Entrar na Sala`, `Conectar IP`, `Copiar`, `Colar`, `Salvar`).

---

## Configuration (`Renet/renet.ini`)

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

- To use a **self-hosted PurrNet Cheetah WebRTC P2P relay**, set `relay_url` to `ws://IP:PORT` or `wss://your-domain`.
- With `pass_through_steam=1`, Steam achievements, Workshop, and controllers continue working when Steam is open (and the game still launches and plays offline when Steam is closed).

### Command-line flags (optional)
| Flag | Example | Effect |
|---|---|---|
| `--renet-host` | `vagante.exe --renet-host` | Automatically host on startup |
| `--renet-join <CODE>` | `--renet-join K7QF2M` | Automatically join a PurrNet room |
| `--renet-ip <IP:PORT>` | `--renet-ip 127.0.0.1:7777` | Connect directly via UDP IP |
| `--renet-name <NAME>` | `--renet-name Player2` | Set nickname for this session |
| `--renet-port <PORT>` | `--renet-port 7777` | Set local UDP port |
| `--renet-mode <MODE>` | `--renet-mode local` | Override mode (`hybrid`, `local`, `purrnet`, `steam`) |
| `--renet-relay <URL>` | `--renet-relay ws://127.0.0.1:8080` | Override relay URL |
| `--renet-id <N>` | `--renet-id 12345` | Set a fixed virtual `accountId` |

---

## Compatibility

Because Renet uses a `version.dll` proxy, it coexists cleanly with other common Vagante mods:
- **`VaganteContinue.dll`**: compatible (untouched; Renet chains the `SwapBuffers` hook).
- **`NGPlusTrainer` (`dinput8.dll`)**: compatible (Renet does not touch `Client::step` / `Player::hurt` hooks).
- **`openal32.dll`**: compatible (separate DLL).

---

## Building from Source

Requires **Visual Studio Build Tools** (x86 / MSVC) with C17 and C++17 support:

```cmd
compile.cmd
```

This compiles:
1. The native **PurrNet Cheetah** layer (C17 x86) in `third_party/purrnet/`.
2. The **Renet** modules (C++17 x86) in `src/`.
3. A statically linked (`/MT`) `version.dll` — no Visual C++ Redistributable required.

---

## Credits & Licenses

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)): MIT license preserved in [`third_party/purrnet/LICENSE`](third_party/purrnet/LICENSE), upstream commit recorded in [`third_party/purrnet/UPSTREAM.txt`](third_party/purrnet/UPSTREAM.txt).
