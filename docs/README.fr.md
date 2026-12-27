# Renet — Multijoueur Local & PurrNet pour Vagante

<p align="center">
  <a href="../README.md">English</a> |
  <a href="README.pt-BR.md">Português (BR)</a> |
  <a href="README.es.md">Español</a> |
  <a href="README.zh-CN.md">简体中文</a> |
  <a href="README.zh-TW.md">繁體中文</a> |
  <b>Français</b> |
  <a href="README.it.md">Italiano</a> |
  <a href="README.de.md">Deutsch</a> |
  <a href="README.ja.md">日本語</a> |
  <a href="README.ko.md">한국어</a> |
  <a href="README.ru.md">Русский</a> |
  <a href="README.ar.md">العربية</a> |
  <a href="README.hi.md">हिन्दी</a>
</p>

**Renet** est un mod **open-source** (C17 / C++17, x86 32 bits) qui remplace la couche réseau multijoueur de **Vagante** par **[PurrNet Cheetah](https://purrnet.dev)**, permettant de jouer en coop :

- **Sur Internet sans ouverture de ports ni serveurs Steam**, grâce à un code de salon de 6 caractères via le relais officiel **PurrLay** (avec une région **`brazil`**) ou un relais WebRTC auto-hébergé.
- **En LAN / IP directe / VPN** (Radmin, ZeroTier, Tailscale) avec découverte automatique sur le réseau local.
- **Sans streaming vidéo** (alternative directe à Parsec / Remote Play) : chaque joueur exécute sa propre instance native de Vagante à pleine fluidité avec sa propre manette ou son clavier.

> **Fichiers originaux intacts :** Renet ne modifie **jamais** `vagante.exe`, `data.vra` ou `steam_api.dll` sur le disque.

---

## Pourquoi s'agit-il d'une simple `version.dll` ? (et pourquoi elle est digne de confiance)

Il est tout à fait normal d'être prudent lorsqu'un mod demande de copier une `.dll` dans le dossier du jeu. Voici exactement son fonctionnement et comment le vérifier :

1. **Pourquoi le nom `version.dll` ?**
   L'exécutable `vagante.exe` importe la bibliothèque Windows `VERSION.dll` pour lire des métadonnées de version. Lorsqu'une `version.dll` est placée à côté du jeu, Windows la charge automatiquement : c'est une technique standard appelée *DLL proxy*. Les **17 exports originaux** de `SysWOW64\version.dll` sont transmis normalement (`src/version_proxy.cpp` et `src/version.def`).

2. **Ce que fait Renet (et ce qu'il ne fait PAS)**
   - ✅ Intercepte **en mémoire** uniquement les appels réseau/lobby de `steam_api.dll` (succès, Workshop et manettes restent actifs si Steam est ouvert).
   - ✅ Ouvre des sockets UDP locaux (`7777` et découverte LAN `47777`).
   - ✅ Se connecte au relais public PurrNet (`https://purrtransport.purrservers.com`) — ou à celui défini dans `Renet/renet.ini` — uniquement en mode `hybrid` ou `purrnet`.
   - ✅ Affiche le panneau `F9` et un badge discret via OpenGL/GDI+.
   - ❌ Ne modifie **pas** `vagante.exe`, `data.vra` ou `steam_api.dll`.
   - ❌ N'accède **pas** aux fichiers personnels, navigateurs, mots de passe ni Discord, et n'exécute aucune commande système.
   - ❌ Ne modifie **pas** le Registre Windows et n'installe aucun service ni démarrage automatique.
   - ❌ Ne télécharge aucun exécutable ni DLL externe.

3. **100 % open-source et compilable par vous-même**
   - Tout le code source est dans [`src/`](../src/).
   - La couche réseau **PurrNet Cheetah** présente dans [`third_party/purrnet/`](../third_party/purrnet/) est le code officiel sous licence MIT (commit dans [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt), licence dans [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)).
   - Vous pouvez compiler votre propre `version.dll` avec `compile.cmd`.

4. **À propos des alertes antivirus (faux positifs)**
   Une petite DLL non signée commercialement peut parfois déclencher des alertes heuristiques génériques, surtout lorsqu'elle agit comme *DLL proxy* et ouvre des sockets UDP. Vérifiez l'intégrité exacte du fichier `v1.0.1` via SHA-256 :

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256 (`v1.0.1` — `version.dll`) :**
   ```
   ada771d29e8ae337910cd0cadf167c7e40b504a7b9848429e3cfc821dd34e739
   ```

---

## Installation

1. Téléchargez `version.dll` depuis **[Releases](https://github.com/thezenba/Renet/releases)** (ou compilez avec `compile.cmd`).
2. Fermez Vagante.
3. Placez `version.dll` dans le dossier du jeu, **juste à côté de `vagante.exe`**.
   - *(Optionnel)* Si vous avez cloné ce dépôt dans `Renet\`, lancez `Renet\Instalar.cmd`.
4. Lancez Vagante et appuyez sur **`F9`**.

> Aucun fichier `renet.ini` n'est requis : il est créé automatiquement en mode **`hybrid`** (LAN + PurrNet).  
> Tous les joueurs doivent utiliser la **même version de Vagante** (et les mêmes mods de gameplay).

---

## Désinstallation (en 5 secondes, sans trace)

1. **Fermez Vagante.**
2. **Supprimez `version.dll`** du dossier du jeu *(ou lancez `Renet\Desinstalar.cmd`)*.
3. *(Optionnel)* Supprimez le dossier **`Renet\`** pour effacer les réglages et journaux.

`vagante.exe`, `data.vra` et `steam_api.dll` n'étant jamais modifiés, le jeu retrouve immédiatement son état d'origine sans vérification Steam.

> **Astuce :** Pour désactiver Renet temporairement sans supprimer le fichier, appuyez sur **`F9`** et sélectionnez **Steam Original**.

---

## Comment jouer

- **Internet (code de salon de 6 caractères) :** l'hôte appuie sur **`F9`** → **Hospedar Partida** → copie le code. Les autres joueurs appuient sur **`F9`** → collent le code (**Colar** ou `Ctrl+V`) → **Entrar na Sala**.
- **LAN / VPN / IP directe :** la partie apparaît automatiquement dans la liste LAN du panneau **`F9`**, ou saisissez `IP:7777` puis **Conectar IP**.
- **Modes (`F9` ou `Renet/renet.ini`) :** `hybrid` (LAN + PurrNet, par défaut), `local`, `purrnet`, `steam`.

> **Remarque :** Les libellés actuels de l'interface en jeu (`F9`) sont en portugais.

---

## Configuration & Compilation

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

Options CLI : `--renet-host`, `--renet-join <CODE>`, `--renet-ip <IP:PORT>`, `--renet-name <NOM>`, `--renet-port <PORT>`, `--renet-mode <MODE>`, `--renet-relay <URL>`, `--renet-id <N>`.  
Compatible avec **`VaganteContinue.dll`**, **`NGPlusTrainer` (`dinput8.dll`)** et **`openal32.dll`**.  
Compilation (Visual Studio Build Tools x86, C17/C++17, `/MT`) : `compile.cmd`.

---

## Crédits & Licences

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)) : licence MIT ([`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE), commit dans [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)).
