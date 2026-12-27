# Renet — Vagante 用ローカル & PurrNet マルチプレイヤー MOD

<p align="center">
  <a href="../README.md">English</a> |
  <a href="README.pt-BR.md">Português (BR)</a> |
  <a href="README.es.md">Español</a> |
  <a href="README.zh-CN.md">简体中文</a> |
  <a href="README.zh-TW.md">繁體中文</a> |
  <a href="README.fr.md">Français</a> |
  <a href="README.it.md">Italiano</a> |
  <a href="README.de.md">Deutsch</a> |
  <b>日本語</b> |
  <a href="README.ko.md">한국어</a> |
  <a href="README.ru.md">Русский</a> |
  <a href="README.ar.md">العربية</a> |
  <a href="README.hi.md">हिन्दी</a>
</p>

**Renet** は、**Vagante** のマルチプレイヤー通信をネイティブの **[PurrNet Cheetah](https://purrnet.dev)** ネットワーク層へ置き換える**オープンソース** MOD（C17 / C++17、32 ビット x86）です：

- **ポート開放不要・Steam サーバー不要**で、6 文字のルームコードと公式 **PurrLay** リレー（**`brazil`** リージョン対応）または自前 WebRTC リレー経由でオンライン協力プレイが可能です。
- **LAN / 直接 IP / VPN**（Radmin、ZeroTier、Tailscale）に対応し、同一ネットワーク上のルームを自動検出します。
- **映像ストリーミング不要**（Parsec / Remote Play の代替）：各プレイヤーが自分の PC でネイティブの Vagante をフルフレームレートで動かし、各自のコントローラーやキーボードで遊べます。

> **元のゲームファイルは一切変更しません：** Renet はディスク上の `vagante.exe`、`data.vra`、`steam_api.dll` を**決して**書き換えません。

---

## なぜ `version.dll` だけなの？（そして安心できる理由）

ゲームフォルダに `.dll` を置くことに警戒心を持つのは当然です。仕組みと確認方法は以下の通りです：

1. **なぜファイル名が `version.dll` なのか？**
   元の `vagante.exe` はバージョン情報の取得に Windows の `VERSION.dll` をインポートします。ゲームフォルダに `version.dll` があると Windows が自動的に読み込みます（*DLL プロキシ*と呼ばれる一般的な手法）。`SysWOW64\version.dll` の **17 個すべてのエクスポート**は通常通り転送されます（`src/version_proxy.cpp` / `src/version.def`）。

2. **Renet が行うこと（行わないこと）**
   - ✅ **メモリ上のみ**で `steam_api.dll` の通信／ロビー呼び出しをフックします（Steam 起動中は実績・ワークショップ・コントローラーも動作します）。
   - ✅ ローカル通信用に UDP ポート（`7777`、LAN 検出用 `47777`）を開きます。
   - ✅ `hybrid` または `purrnet` モード時のみ `https://purrtransport.purrservers.com`（または `Renet/renet.ini` のリレー）へ接続します。
   - ✅ OpenGL/GDI+ で `F9` パネルと小さなステータスバッジを描画します。
   - ❌ `vagante.exe`、`data.vra`、`steam_api.dll` を変更しません。
   - ❌ 個人ファイル・ブラウザ・パスワード・Discord へのアクセスやコマンド実行を行いません。
   - ❌ Windows レジストリ変更、サービス登録、自動起動設定を行いません。
   - ❌ 外部の実行ファイルや DLL をダウンロードしません。

3. **100% オープンソース・自分でビルド可能**
   - ソースコードはすべて [`src/`](../src/) にあります。
   - [`third_party/purrnet/`](../third_party/purrnet/) の **PurrNet Cheetah** は公式 MIT ライセンスコードです（コミット情報は [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)、ライセンスは [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)）。
   - `compile.cmd` を実行すれば、自分の手で `version.dll` をビルドできます。

4. **ウイルス対策ソフトの誤検知について**
   商用コード署名証明書を持たない小さな DLL は、*DLL プロキシ* や UDP 通信を行う性質上、ヒューリスティック検知で誤検知されることがあります。`v1.0.1` リリースの SHA-256 は以下で確認できます：

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256（`v1.0.1` — `version.dll`）：**
   ```
   ada771d29e8ae337910cd0cadf167c7e40b504a7b9848429e3cfc821dd34e739
   ```

---

## インストール方法

1. **[Releases](https://github.com/thezenba/Renet/releases)** から `version.dll` をダウンロードします（または `compile.cmd` でビルド）。
2. Vagante を終了します。
3. `version.dll` をゲームのメインフォルダ（**`vagante.exe` の隣**）に配置します。
   - *（任意）* リポジトリを `Renet\` フォルダにクローンした場合は `Renet\Instalar.cmd` を実行できます。
4. Vagante を起動し、**`F9`** を押してパネルを開きます。

> `renet.ini` は不要です。存在しない場合は **`hybrid`** モード（LAN + PurrNet）で `Renet\` が自動作成されます。  
> 参加する全員が**同じバージョンの Vagante**（および同じゲームプレイ MOD）を使用してください。

---

## アンインストール方法（5 秒・痕跡なし）

1. **Vagante を終了します。**
2. ゲームフォルダ内の **`version.dll` を削除**します*（または `Renet\Desinstalar.cmd` を実行）*。
3. *（任意）* 設定とログも消したい場合は **`Renet\`** フォルダを削除します。

`vagante.exe`、`data.vra`、`steam_api.dll` は一切変更されないため、Steam の「ゲームファイルの整合性を確認」をしなくても即座に元の状態へ戻ります。

> **ヒント：** ファイルを消さずに一時停止したい場合は、ゲーム内で **`F9`** を押してモードを **Steam Original** に切り替えてください。

---

## 遊び方

- **インターネット（6 文字のルームコード）：** ホストは **`F9`** → **Hospedar Partida** → **Copiar** でコードをコピーして共有します。他のプレイヤーは **`F9`** → **Colar**（または `Ctrl+V`）で貼り付け → **Entrar na Sala** を押します。
- **LAN / VPN / 直接 IP：** 同一ネットワークでは **`F9`** の LAN リストに自動表示されます。直接接続する場合は `IP:7777` を入力して **Conectar IP** を押します。
- **モード（`F9` または `Renet/renet.ini`）：** `hybrid`（既定：LAN + PurrNet）、`local`、`purrnet`、`steam`。

> **注記：** 現在のゲーム内 `F9` パネルの表記はポルトガル語です。

---

## 設定とビルド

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

CLI オプション：`--renet-host`、`--renet-join <CODE>`、`--renet-ip <IP:PORT>`、`--renet-name <NAME>`、`--renet-port <PORT>`、`--renet-mode <MODE>`、`--renet-relay <URL>`、`--renet-id <N>`。  
**`VaganteContinue.dll`**、**`NGPlusTrainer`（`dinput8.dll`）**、**`openal32.dll`** と互換性があります。  
ビルド（Visual Studio Build Tools x86、C17/C++17、静的リンク `/MT`）：`compile.cmd`。

---

## クレジット & ライセンス

- **PurrNet / Cheetah**（[`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)）：MIT ライセンス（[`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)、元コミットは [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)）。
