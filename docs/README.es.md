# Renet — Multijugador Local y PurrNet para Vagante

<p align="center">
  <a href="../README.md">English</a> |
  <a href="README.pt-BR.md">Português (BR)</a> |
  <b>Español</b> |
  <a href="README.zh-CN.md">简体中文</a> |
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

**Renet** es un mod **de código abierto** (C17 / C++17, x86 de 32 bits) que reemplaza el transporte multijugador de **Vagante** con la capa nativa **[PurrNet Cheetah](https://purrnet.dev)**, permitiéndote jugar en cooperativo:

- **Por internet sin abrir puertos y sin servidores de Steam**, usando un código de sala de 6 caracteres a través del relay oficial **PurrLay** (incluida la región **`brazil`**) o un relay WebRTC propio.
- **Por LAN / IP directa / VPN** (Radmin, ZeroTier, Tailscale) con descubrimiento automático en la red local.
- **Sin streaming de video** (alternativa directa a Parsec / Remote Play): cada jugador ejecuta su propia instancia nativa de Vagante a máxima fluidez con su propio teclado o mando.

> **Archivos originales intactos:** Renet **nunca** modifica `vagante.exe`, `data.vra` ni `steam_api.dll` en el disco.

---

## ¿Por qué es solo un `version.dll`? (y por qué puedes confiar en él)

Es completamente normal tener precaución cuando un mod pide copiar un `.dll` en la carpeta del juego. Así funciona exactamente y así puedes comprobarlo tú mismo:

1. **¿Por qué se llama `version.dll`?**
   El ejecutable original `vagante.exe` importa `VERSION.dll` de Windows para leer metadatos de versión. Cuando hay un `version.dll` junto al ejecutable, Windows lo carga automáticamente: es una técnica estándar llamada *DLL proxy*. Las **17 exportaciones originales** de `SysWOW64\version.dll` se reenvían normalmente (`src/version_proxy.cpp` y `src/version.def`).

2. **Qué hace Renet (y qué NO hace)**
   - ✅ Intercepta **en memoria** solo las llamadas de red/lobby de `steam_api.dll` (los logros, Workshop y mandos siguen funcionando si Steam está abierto).
   - ✅ Abre sockets UDP locales (`7777` y baliza LAN `47777`) para juego local.
   - ✅ Se conecta al relay público de PurrNet (`https://purrtransport.purrservers.com`) — o al relay que configures en `Renet/renet.ini` — solo en los modos `hybrid` o `purrnet`.
   - ✅ Dibuja el panel `F9` y una insignia compacta de estado mediante OpenGL/GDI+.
   - ❌ **No** modifica `vagante.exe`, `data.vra` ni `steam_api.dll`.
   - ❌ **No** accede a archivos personales, navegadores, contraseñas ni Discord, y no ejecuta comandos del sistema.
   - ❌ **No** modifica el Registro de Windows ni instala servicios ni entradas de inicio automático.
   - ❌ **No** descarga ningún ejecutable ni DLL externa.

3. **100 % código abierto y compilable desde cero**
   - Todo el código fuente del mod está en [`src/`](../src/).
   - La capa de red **PurrNet Cheetah** incluida en [`third_party/purrnet/`](../third_party/purrnet/) es el código oficial bajo licencia MIT (commit en [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt) y licencia en [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)).
   - Si prefieres no usar la DLL precompilada de Releases, revisa el código y compila tu propio `version.dll` ejecutando `compile.cmd`.

4. **Sobre avisos del antivirus (falsos positivos)**
   Una DLL pequeña, recién compilada y sin certificado comercial de firma de código puede provocar alertas heurísticas genéricas en algunos antivirus, especialmente al actuar como *DLL proxy* y abrir sockets UDP. Puedes verificar la integridad exacta del archivo de la Release `v1.0.1` mediante SHA-256:

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256 (`v1.0.1` — `version.dll`):**
   ```
   ada771d29e8ae337910cd0cadf167c7e40b504a7b9848429e3cfc821dd34e739
   ```

---

## Instalación

1. Descarga `version.dll` desde **[Releases](https://github.com/thezenba/Renet/releases)** (o compílalo con `compile.cmd`).
2. Cierra Vagante.
3. Coloca `version.dll` en la carpeta principal del juego, **junto a `vagante.exe`**.
   - *(Opcional)* Si clonaste este repositorio en una carpeta `Renet\` dentro del juego, ejecuta `Renet\Instalar.cmd`.
4. Abre Vagante normalmente y presiona **`F9`**.

> **No necesitas copiar `renet.ini`:** si no existe, Renet crea la carpeta `Renet\` automáticamente en modo **`hybrid`** (LAN + PurrNet).  
> Todos los jugadores deben usar la **misma versión de Vagante** (y los mismos mods de jugabilidad, si usan alguno).

---

## Cómo Desinstalar (en 5 segundos, sin dejar rastros)

1. **Cierra Vagante.**
2. **Elimina `version.dll`** de la carpeta del juego *(o ejecuta `Renet\Desinstalar.cmd`)*.
3. *(Opcional)* Elimina la carpeta **`Renet\`** para borrar la configuración y los registros.

**¡Listo!** Como `vagante.exe`, `data.vra` y `steam_api.dll` nunca se modifican, el juego vuelve inmediatamente a su estado original sin necesidad de usar "Verificar integridad de archivos" en Steam.

> **Consejo:** Para desactivar Renet temporalmente sin borrar el archivo, presiona **`F9`** en el juego y cambia el **Modo de Red** a **Steam Original**.

---

## Cómo Jugar

### Por internet (código de sala de 6 caracteres — sin abrir puertos)
1. **Anfitrión:** abre el juego → presiona **`F9`** → (opcional) escribe tu **Apodo** y pulsa **Guardar** → pulsa **Hospedar Partida**.
2. Espera unos segundos a que aparezca el **Código de Sala PurrNet** (p. ej., `K7QF2M`). Pulsa **Copiar** y envíaselo a los demás jugadores.
3. **Demás jugadores:** abren el juego → presionan **`F9`** → (opcional) escriben su **Apodo** → pulsan **Pegar** (o `Ctrl+V`) en el campo **Entrar por Código de Sala PurrNet** → pulsan **Entrar na Sala**.

### En LAN, mismo PC o VPN (Radmin / ZeroTier / Tailscale)
- **Misma red (LAN):** la sala aparece automáticamente en **Salas Descobertas na Rede Local (LAN)** en el panel **`F9`** — pulsa **Entrar**.
- **IP directa / VPN:** introduce `IP:7777` en el campo **IP Direto** y pulsa **Conectar IP**.
- En el modo **`hybrid`** (predeterminado), LAN y código PurrNet funcionan **simultáneamente**.

### Modos de red (`F9` o `Renet/renet.ini`)
| Modo | Descripción |
|---|---|
| `hybrid` *(predeterminado)* | UDP local/LAN + sala PurrNet de 6 caracteres simultáneamente |
| `local` | Solo UDP local/LAN/IP directa (sin internet) |
| `purrnet` | Solo sala PurrNet por internet |
| `steam` | Desactiva Renet y reenvía todo a Steam original |

> **Nota:** Actualmente las etiquetas de la interfaz dentro del juego (`F9`) están en portugués (`Hospedar Partida`, `Entrar na Sala`, `Conectar IP`, `Copiar`, `Colar`, `Salvar`).

---

## Configuración (`Renet/renet.ini`)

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

- Para usar un **relay propio PurrNet Cheetah WebRTC P2P**, cambia `relay_url` a `ws://IP:PUERTO` o `wss://tu-dominio`.
- Con `pass_through_steam=1`, los logros, Workshop y mandos de Steam siguen funcionando cuando Steam está abierto (y el juego también funciona sin conexión cuando Steam está cerrado).

### Parámetros de línea de comandos (opcional)
| Parámetro | Ejemplo | Efecto |
|---|---|---|
| `--renet-host` | `vagante.exe --renet-host` | Inicia como anfitrión automáticamente |
| `--renet-join <CÓDIGO>` | `--renet-join K7QF2M` | Se une automáticamente a una sala PurrNet |
| `--renet-ip <IP:PUERTO>` | `--renet-ip 127.0.0.1:7777` | Conecta por IP directa UDP |
| `--renet-name <NOMBRE>` | `--renet-name Player2` | Define el apodo para esta sesión |
| `--renet-port <PUERTO>` | `--renet-port 7777` | Define el puerto UDP local |
| `--renet-mode <MODO>` | `--renet-mode local` | Fuerza `hybrid`, `local`, `purrnet` o `steam` |
| `--renet-relay <URL>` | `--renet-relay ws://127.0.0.1:8080` | Reemplaza la URL del relay |
| `--renet-id <N>` | `--renet-id 12345` | Define un `accountId` virtual fijo |

---

## Compatibilidad

Al funcionar como proxy de `version.dll`, Renet convive sin problemas con otros mods habituales de Vagante:
- **`VaganteContinue.dll`**: compatible (sin modificar; Renet encadena el hook de `SwapBuffers`).
- **`NGPlusTrainer` (`dinput8.dll`)**: compatible (no toca los hooks de `Client::step` / `Player::hurt`).
- **`openal32.dll`**: compatible (DLL independiente).

---

## Compilar desde el Código Fuente

Requiere **Visual Studio Build Tools** (x86 / MSVC) con soporte C17 y C++17:

```cmd
compile.cmd
```

Genera un `version.dll` enlazado estáticamente (`/MT`), sin necesidad de instalar Visual C++ Redistributable.

---

## Créditos y Licencias

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)): licencia MIT en [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE), commit de origen en [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt).
