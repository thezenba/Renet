# Renet — Локальный и PurrNet-мультиплеер для Vagante

<p align="center">
  <a href="../README.md">English</a> |
  <a href="README.pt-BR.md">Português (BR)</a> |
  <a href="README.es.md">Español</a> |
  <a href="README.zh-CN.md">简体中文</a> |
  <a href="README.zh-TW.md">繁體中文</a> |
  <a href="README.fr.md">Français</a> |
  <a href="README.it.md">Italiano</a> |
  <a href="README.de.md">Deutsch</a> |
  <a href="README.ja.md">日本語</a> |
  <a href="README.ko.md">한국어</a> |
  <b>Русский</b> |
  <a href="README.ar.md">العربية</a> |
  <a href="README.hi.md">हिन्दी</a>
</p>

**Renet** — это **open-source** мод (C17 / C++17, 32-бит x86), который заменяет сетевой транспорт **Vagante** на нативный стек **[PurrNet Cheetah](https://purrnet.dev)**:

- **Игра через интернет без проброса портов и без серверов Steam** по 6-символьному коду комнаты через официальный релей **PurrLay** (включая регион **`brazil`**) или собственный WebRTC-релей.
- **LAN / прямой IP / VPN** (Radmin, ZeroTier, Tailscale) с автоматическим обнаружением комнат в локальной сети.
- **Без стриминга видео** (прямая альтернатива Parsec / Remote Play): каждый игрок запускает собственный нативный Vagante в полном FPS со своей клавиатурой или геймпадом.

> **Оригинальные файлы игры не тронуты:** Renet **никогда** не изменяет `vagante.exe`, `data.vra` или `steam_api.dll` на диске.

---

## Почему это просто `version.dll`? (и почему моду можно доверять)

Осторожность при добавлении `.dll` в папку игры абсолютно нормальна. Вот как это работает и как всё проверить:

1. **Почему имя `version.dll`?**
   Оригинальный `vagante.exe` импортирует системную библиотеку Windows `VERSION.dll` для чтения метаданных версии. Если положить `version.dll` рядом с игрой, Windows загрузит её автоматически (*DLL-прокси*). Все **17 оригинальных экспортов** `SysWOW64\version.dll` пересылаются без изменений (`src/version_proxy.cpp` и `src/version.def`).

2. **Что делает Renet (и чего НЕ делает)**
   - ✅ Перехватывает **только в памяти** сетевые/лобби вызовы `steam_api.dll` (достижения, Workshop и контроллеры продолжают работать при запущенном Steam).
   - ✅ Открывает локальные UDP-сокеты (`7777` и LAN-маяк `47777`).
   - ✅ Подключается к `https://purrtransport.purrservers.com` (или вашему релею из `Renet/renet.ini`) только в режимах `hybrid` или `purrnet`.
   - ✅ Рисует панель `F9` и компактный индикатор через OpenGL/GDI+.
   - ❌ **Не** изменяет `vagante.exe`, `data.vra` и `steam_api.dll`.
   - ❌ **Не** обращается к личным файлам, браузерам, паролям, Discord и не запускает системные команды.
   - ❌ **Не** изменяет реестр Windows и не устанавливает службы или автозапуск.
   - ❌ **Не** скачивает внешние EXE или DLL.

3. **100% открытый исходный код и самостоятельная сборка**
   - Весь код мода находится в [`src/`](../src/).
   - **PurrNet Cheetah** в [`third_party/purrnet/`](../third_party/purrnet/) — оригинальный код под лицензией MIT (коммит: [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt), лицензия: [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)).
   - Вы можете собрать собственный `version.dll` с помощью `compile.cmd`.

4. **О ложных срабатываниях антивирусов**
   Небольшая DLL без платного сертификата подписи кода иногда вызывает общие эвристические предупреждения. Проверьте SHA-256 релиза `v1.0.1`:

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256 (`v1.0.1` — `version.dll`):**
   ```
   ada771d29e8ae337910cd0cadf167c7e40b504a7b9848429e3cfc821dd34e739
   ```

---

## Установка

1. Скачайте `version.dll` в разделе **[Releases](https://github.com/thezenba/Renet/releases)** (или соберите через `compile.cmd`).
2. Закройте Vagante.
3. Поместите `version.dll` в основную папку игры **рядом с `vagante.exe`**.
   - *(Опционально)* Если репозиторий клонирован в `Renet\`, запустите `Renet\Instalar.cmd`.
4. Запустите Vagante и нажмите **`F9`**.

> Файл `renet.ini` не обязателен: папка `Renet\` создаётся автоматически в режиме **`hybrid`** (LAN + PurrNet).  
> Все игроки должны использовать **одну и ту же версию Vagante** (и одинаковые геймплейные моды).

---

## Как удалить (за 5 секунд, без следов)

1. **Закройте Vagante.**
2. **Удалите `version.dll`** из папки игры *(или запустите `Renet\Desinstalar.cmd`)*.
3. *(Опционально)* Удалите папку **`Renet\`**, чтобы очистить настройки и логи.

Поскольку `vagante.exe`, `data.vra` и `steam_api.dll` не изменяются, игра сразу возвращается в исходное состояние — проверка файлов в Steam не требуется.

> **Совет:** Чтобы временно отключить Renet без удаления файла, нажмите **`F9`** и переключите режим на **Steam Original**.

---

## Как играть

- **Интернет (код комнаты из 6 символов):** хост нажимает **`F9`** → **Hospedar Partida** → **Copiar**. Остальные игроки нажимают **`F9`** → **Colar** (или `Ctrl+V`) → **Entrar na Sala**.
- **LAN / VPN / прямой IP:** комната появляется автоматически в LAN-списке **`F9`**, либо введите `IP:7777` и нажмите **Conectar IP**.
- **Режимы (`F9` или `Renet/renet.ini`):** `hybrid` (по умолчанию: LAN + PurrNet), `local`, `purrnet`, `steam`.

> **Примечание:** В текущей версии подписи интерфейса внутри игры (`F9`) отображаются на португальском языке.

---

## Настройка и сборка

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

Флаги CLI: `--renet-host`, `--renet-join <CODE>`, `--renet-ip <IP:PORT>`, `--renet-name <NAME>`, `--renet-port <PORT>`, `--renet-mode <MODE>`, `--renet-relay <URL>`, `--renet-id <N>`.  
Совместим с **`VaganteContinue.dll`**, **`NGPlusTrainer` (`dinput8.dll`)** и **`openal32.dll`**.  
Сборка (Visual Studio Build Tools x86, C17/C++17, `/MT`): `compile.cmd`.

---

## Благодарности и лицензии

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)): лицензия MIT ([`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE), коммит в [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)).
