# Renet — Lokaler & PurrNet-Mehrspielermodus für Vagante

<p align="center">
  <a href="../README.md">English</a> |
  <a href="README.pt-BR.md">Português (BR)</a> |
  <a href="README.es.md">Español</a> |
  <a href="README.zh-CN.md">简体中文</a> |
  <a href="README.zh-TW.md">繁體中文</a> |
  <a href="README.fr.md">Français</a> |
  <a href="README.it.md">Italiano</a> |
  <b>Deutsch</b> |
  <a href="README.ja.md">日本語</a> |
  <a href="README.ko.md">한국어</a> |
  <a href="README.ru.md">Русский</a> |
  <a href="README.ar.md">العربية</a> |
  <a href="README.hi.md">हिन्दी</a>
</p>

**Renet** ist ein **Open-Source-Mod** (C17 / C++17, 32-Bit x86), der den Mehrspieler-Transport von **Vagante** durch die native **[PurrNet Cheetah](https://purrnet.dev)**-Schicht ersetzt:

- **Über das Internet ohne Portweiterleitung und ohne Steam-Server**, mit einem 6-stelligen Raumcode über das offizielle **PurrLay**-Relay (inkl. Region **`brazil`**) oder ein selbst gehostetes WebRTC-Relay.
- **Über LAN / direkte IP / VPN** (Radmin, ZeroTier, Tailscale) mit automatischer LAN-Erkennung.
- **Ohne Video-Streaming** (direkte Alternative zu Parsec / Remote Play): Jeder Spieler führt seine eigene native Vagante-Instanz mit voller Bildrate und eigenem Controller oder eigener Tastatur aus.

> **Originaldateien bleiben unberührt:** Renet verändert **niemals** `vagante.exe`, `data.vra` oder `steam_api.dll` auf der Festplatte.

---

## Warum nur eine `version.dll`? (und warum du ihr vertrauen kannst)

Es ist völlig verständlich, bei einer `.dll`-Datei vorsichtig zu sein. So funktioniert Renet — und so kannst du es selbst prüfen:

1. **Warum heißt die Datei `version.dll`?**
   Die originale `vagante.exe` importiert `VERSION.dll` von Windows, um Versionsinformationen zu lesen. Liegt eine `version.dll` im Spielordner, lädt Windows sie automatisch (*DLL-Proxy*). Alle **17 Original-Exporte** von `SysWOW64\version.dll` werden normal weitergeleitet (`src/version_proxy.cpp` und `src/version.def`).

2. **Was Renet tut (und was NICHT)**
   - ✅ Fängt **im Arbeitsspeicher** nur Netzwerk-/Lobby-Aufrufe von `steam_api.dll` ab (Errungenschaften, Workshop und Controller laufen weiter, sofern Steam geöffnet ist).
   - ✅ Öffnet lokale UDP-Sockets (`7777` und LAN-Beacon `47777`).
   - ✅ Verbindet sich nur im Modus `hybrid` oder `purrnet` mit `https://purrtransport.purrservers.com` (oder deinem Relay aus `Renet/renet.ini`).
   - ✅ Zeichnet das `F9`-Panel und ein kompaktes Status-Badge per OpenGL/GDI+.
   - ❌ Verändert **keine** Spieldateien (`vagante.exe`, `data.vra`, `steam_api.dll`).
   - ❌ Greift **nicht** auf persönliche Dateien, Browser, Passwörter oder Discord zu und führt keine Systembefehle aus.
   - ❌ Ändert **nichts** in der Windows-Registry und installiert keine Dienste oder Autostarts.
   - ❌ Lädt **keine** externen EXE- oder DLL-Dateien herunter.

3. **100 % Open Source und selbst kompilierbar**
   - Der gesamte Quellcode liegt in [`src/`](../src/).
   - **PurrNet Cheetah** in [`third_party/purrnet/`](../third_party/purrnet/) ist der offizielle MIT-Code (Commit in [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt), Lizenz in [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)).
   - Mit `compile.cmd` kannst du deine eigene `version.dll` direkt aus dem Quellcode erstellen.

4. **Hinweis zu Antivirus-Meldungen (Fehlalarm)**
   Eine kleine DLL ohne kostenpflichtiges Code-Signing-Zertifikat kann gelegentlich heuristische Warnungen auslösen. Die Integrität der Release `v1.0.0` lässt sich per SHA-256 prüfen:

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256 (`v1.0.0` — `version.dll`):**
   ```
   210f8c3de09ef8f844e8699d202777bb04d8577dd329e4663a2c26d81c22fa0d
   ```

---

## Installation

1. Lade `version.dll` unter **[Releases](https://github.com/thezenba/Renet/releases)** herunter (oder baue sie mit `compile.cmd`).
2. Schließe Vagante.
3. Kopiere `version.dll` in den Hauptordner des Spiels, **direkt neben `vagante.exe`**.
   - *(Optional)* Wenn du das Repository in `Renet\` geklont hast, starte `Renet\Instalar.cmd`.
4. Starte Vagante und drücke **`F9`**.

> Keine `renet.ini` nötig: Der Ordner `Renet\` wird automatisch im Modus **`hybrid`** angelegt.  
> Alle Spieler sollten dieselbe **Vagante-Version** (und dieselben Gameplay-Mods) nutzen.

---

## Deinstallation (in 5 Sekunden, spurlos)

1. **Schließe Vagante.**
2. **Lösche `version.dll`** aus dem Spielordner *(oder starte `Renet\Desinstalar.cmd`)*.
3. *(Optional)* Lösche den Ordner **`Renet\`**, um Konfiguration und Logs zu entfernen.

Da `vagante.exe`, `data.vra` und `steam_api.dll` nie verändert werden, ist das Spiel sofort wieder im Originalzustand — eine Steam-Dateiprüfung ist nicht erforderlich.

> **Tipp:** Um Renet vorübergehend zu deaktivieren, drücke **`F9`** und stelle den Modus auf **Steam Original**.

---

## Spielen

- **Internet (6-stelliger Raumcode):** Host drückt **`F9`** → **Hospedar Partida** → kopiert den Code. Andere Spieler drücken **`F9`** → fügen den Code ein (**Colar** oder `Ctrl+V`) → **Entrar na Sala**.
- **LAN / VPN / Direkte IP:** Der Raum erscheint automatisch in der LAN-Liste von **`F9`**, oder gib `IP:7777` ein und klicke auf **Conectar IP**.
- **Modi (`F9` oder `Renet/renet.ini`):** `hybrid` (Standard: LAN + PurrNet), `local`, `purrnet`, `steam`.

> **Hinweis:** Die Beschriftungen der In-Game-Oberfläche (`F9`) sind derzeit auf Portugiesisch.

---

## Konfiguration & Kompilierung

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

CLI-Flags: `--renet-host`, `--renet-join <CODE>`, `--renet-ip <IP:PORT>`, `--renet-name <NAME>`, `--renet-port <PORT>`, `--renet-mode <MODUS>`, `--renet-relay <URL>`, `--renet-id <N>`.  
Kompatibel mit **`VaganteContinue.dll`**, **`NGPlusTrainer` (`dinput8.dll`)** und **`openal32.dll`**.  
Kompilierung (Visual Studio Build Tools x86, C17/C++17, `/MT`): `compile.cmd`.

---

## Danksagung & Lizenzen

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)): MIT-Lizenz ([`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE), Commit in [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)).
