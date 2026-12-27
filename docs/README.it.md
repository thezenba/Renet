# Renet — Multigiocatore Locale & PurrNet per Vagante

<p align="center">
  <a href="../README.md">English</a> |
  <a href="README.pt-BR.md">Português (BR)</a> |
  <a href="README.es.md">Español</a> |
  <a href="README.zh-CN.md">简体中文</a> |
  <a href="README.zh-TW.md">繁體中文</a> |
  <a href="README.fr.md">Français</a> |
  <b>Italiano</b> |
  <a href="README.de.md">Deutsch</a> |
  <a href="README.ja.md">日本語</a> |
  <a href="README.ko.md">한국어</a> |
  <a href="README.ru.md">Русский</a> |
  <a href="README.ar.md">العربية</a> |
  <a href="README.hi.md">हिन्दी</a>
</p>

**Renet** è una mod **open-source** (C17 / C++17, x86 a 32 bit) che sostituisce il trasporto multigiocatore di **Vagante** con il livello nativo **[PurrNet Cheetah](https://purrnet.dev)**, per giocare in cooperativa:

- **Su Internet senza aprire porte e senza server Steam**, usando un codice stanza di 6 caratteri tramite il relay ufficiale **PurrLay** (inclusa la regione **`brazil`**) o un relay WebRTC ospitato in proprio.
- **In LAN / IP diretto / VPN** (Radmin, ZeroTier, Tailscale) con rilevamento automatico nella rete locale.
- **Senza streaming video** (alternativa diretta a Parsec / Remote Play): ogni giocatore esegue la propria copia nativa di Vagante al massimo frame rate con la propria tastiera o controller.

> **File originali intatti:** Renet non modifica **mai** `vagante.exe`, `data.vra` o `steam_api.dll` su disco.

---

## Perché è solo una `version.dll`? (e perché puoi fidarti)

È normale essere prudenti quando una mod chiede di copiare una `.dll` nella cartella del gioco. Ecco come funziona e come verificarla:

1. **Perché si chiama `version.dll`?**
   L'eseguibile `vagante.exe` importa la libreria Windows `VERSION.dll` per leggere i metadati di versione. Quando una `version.dll` si trova accanto al gioco, Windows la carica automaticamente: è una tecnica standard chiamata *DLL proxy*. Tutte le **17 esportazioni originali** di `SysWOW64\version.dll` vengono inoltrate normalmente (`src/version_proxy.cpp` e `src/version.def`).

2. **Cosa fa Renet (e cosa NON fa)**
   - ✅ Intercetta **in memoria** solo le chiamate di rete/lobby di `steam_api.dll` (achievement, Workshop e controller restano attivi se Steam è aperto).
   - ✅ Apre socket UDP locali (`7777` e rilevamento LAN `47777`).
   - ✅ Si collega al relay pubblico PurrNet (`https://purrtransport.purrservers.com`) — o a quello indicato in `Renet/renet.ini` — solo in modalità `hybrid` o `purrnet`.
   - ✅ Mostra il pannello `F9` e un badge compatto con OpenGL/GDI+.
   - ❌ Non modifica `vagante.exe`, `data.vra` o `steam_api.dll`.
   - ❌ Non accede a file personali, browser, password o Discord e non esegue comandi di sistema.
   - ❌ Non modifica il Registro di Windows né installa servizi o avvii automatici.
   - ❌ Non scarica eseguibili o DLL esterne.

3. **100% open-source e compilabile da zero**
   - Il codice sorgente è in [`src/`](../src/).
   - **PurrNet Cheetah** in [`third_party/purrnet/`](../third_party/purrnet/) è il codice ufficiale MIT (commit in [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt), licenza in [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)).
   - Puoi compilare la tua `version.dll` con `compile.cmd`.

4. **Avvisi antivirus (falsi positivi)**
   Una DLL piccola priva di firma digitale commerciale può talvolta attivare avvisi euristici generici. Verifica l'integrità del file `v1.0.0` tramite SHA-256:

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256 (`v1.0.0` — `version.dll`):**
   ```
   210f8c3de09ef8f844e8699d202777bb04d8577dd329e4663a2c26d81c22fa0d
   ```

---

## Installazione

1. Scarica `version.dll` da **[Releases](https://github.com/thezenba/Renet/releases)** (o compila con `compile.cmd`).
2. Chiudi Vagante.
3. Copia `version.dll` nella cartella principale del gioco, **accanto a `vagante.exe`**.
   - *(Opzionale)* Se hai clonato il repository in `Renet\`, avvia `Renet\Instalar.cmd`.
4. Avvia Vagante e premi **`F9`**.

> Non serve alcun file `renet.ini`: viene creato automaticamente in modalità **`hybrid`** (LAN + PurrNet).  
> Tutti i giocatori devono avere la **stessa versione di Vagante** (e le stesse mod di gameplay).

---

## Disinstallazione (in 5 secondi, senza tracce)

1. **Chiudi Vagante.**
2. **Elimina `version.dll`** dalla cartella del gioco *(oppure esegui `Renet\Desinstalar.cmd`)*.
3. *(Opzionale)* Elimina la cartella **`Renet\`** per rimuovere configurazioni e log.

Poiché `vagante.exe`, `data.vra` e `steam_api.dll` non vengono mai modificati, il gioco torna subito allo stato originale senza verificare i file su Steam.

> **Suggerimento:** Per disattivare temporaneamente Renet senza cancellare il file, premi **`F9`** e seleziona **Steam Original**.

---

## Come giocare

- **Internet (codice stanza di 6 caratteri):** l'host preme **`F9`** → **Hospedar Partida** → copia il codice. Gli altri giocatori premono **`F9`** → incollano il codice (**Colar** o `Ctrl+V`) → **Entrar na Sala**.
- **LAN / VPN / IP diretto:** la stanza compare automaticamente nella lista LAN di **`F9`**, oppure inserisci `IP:7777` e premi **Conectar IP**.
- **Modalità (`F9` o `Renet/renet.ini`):** `hybrid` (LAN + PurrNet, predefinita), `local`, `purrnet`, `steam`.

> **Nota:** Attualmente le etichette dell'interfaccia di gioco (`F9`) sono in portoghese.

---

## Configurazione & Compilazione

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

Flag CLI: `--renet-host`, `--renet-join <CODICE>`, `--renet-ip <IP:PORTA>`, `--renet-name <NOME>`, `--renet-port <PORTA>`, `--renet-mode <MOD>`, `--renet-relay <URL>`, `--renet-id <N>`.  
Compatibile con **`VaganteContinue.dll`**, **`NGPlusTrainer` (`dinput8.dll`)** e **`openal32.dll`**.  
Compilazione (Visual Studio Build Tools x86, C17/C++17, `/MT`): `compile.cmd`.

---

## Crediti & Licenze

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)): licenza MIT ([`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE), commit in [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)).
