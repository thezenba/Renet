# Renet — Vagante 로컬 & PurrNet 멀티플레이어 모드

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
  <b>한국어</b> |
  <a href="README.ru.md">Русский</a> |
  <a href="README.ar.md">العربية</a> |
  <a href="README.hi.md">हिन्दी</a>
</p>

**Renet**은 **Vagante**의 멀티플레이어 전송 계층을 네이티브 **[PurrNet Cheetah](https://purrnet.dev)**로 교체하는 **오픈소스** 모드(C17 / C++17, 32비트 x86)입니다:

- **포트포워딩 및 Steam 서버 없이** 6자리 방 코드로 공식 **PurrLay** 릴레이(**`brazil`** 리전 포함) 또는 자체 WebRTC 릴레이를 통해 인터넷으로 플레이할 수 있습니다.
- **LAN / 직접 IP / VPN**(Radmin, ZeroTier, Tailscale) 및 자동 로컬 방 검색을 지원합니다.
- **영상 스트리밍 없음**(Parsec / Remote Play의 직접적인 대안): 각 플레이어가 자신의 PC에서 네이티브 Vagante를 풀 프레임으로 실행하고 각자의 키보드/컨트롤러를 사용합니다.

> **원본 게임 파일은 수정하지 않습니다:** Renet은 디스크의 `vagante.exe`, `data.vra`, `steam_api.dll`을 **절대** 변경하지 않습니다.

---

## 왜 `version.dll` 하나뿐인가요? (그리고 신뢰할 수 있는 이유)

게임 폴더에 `.dll` 파일을 넣는 것을 조심스러워하는 것은 당연합니다. 작동 방식과 직접 검증하는 방법은 다음과 같습니다:

1. **왜 이름이 `version.dll`인가요?**
   원본 `vagante.exe`는 버전 메타데이터를 읽기 위해 Windows의 `VERSION.dll`을 임포트합니다. 게임 폴더에 `version.dll`을 두면 Windows가 자동으로 로드합니다(*DLL 프록시*). `SysWOW64\version.dll`의 **17개 원본 익스포트**는 모두 정상적으로 전달됩니다(`src/version_proxy.cpp`, `src/version.def`).

2. **Renet이 하는 일 (그리고 하지 않는 일)**
   - ✅ **메모리에서만** `steam_api.dll`의 네트워크/로비 호출을 가로챕니다(Steam 실행 시 도전과제, 창작마당, 컨트롤러가 그대로 동작합니다).
   - ✅ 로컬 플레이를 위한 UDP 소켓(`7777` 및 LAN 탐색 `47777`)을 엽니다.
   - ✅ `hybrid` 또는 `purrnet` 모드에서만 `https://purrtransport.purrservers.com`(또는 `Renet/renet.ini`에 지정한 릴레이)에 연결합니다.
   - ✅ OpenGL/GDI+로 `F9` 패널과 간단한 상태 배지를 그립니다.
   - ❌ `vagante.exe`, `data.vra`, `steam_api.dll`을 수정하지 않습니다.
   - ❌ 개인 파일, 브라우저, 비밀번호, Discord에 접근하거나 시스템 명령을 실행하지 않습니다.
   - ❌ Windows 레지스트리 수정, 서비스 설치, 자동 시작 등록을 하지 않습니다.
   - ❌ 외부 실행 파일이나 DLL을 다운로드하지 않습니다.

3. **100% 오픈소스 및 직접 빌드 가능**
   - 전체 소스 코드는 [`src/`](../src/)에 있습니다.
   - [`third_party/purrnet/`](../third_party/purrnet/)의 **PurrNet Cheetah**는 공식 MIT 라이선스 코드입니다(커밋: [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt), 라이선스: [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)).
   - `compile.cmd`를 실행해 직접 `version.dll`을 컴파일할 수 있습니다.

4. **백신 오탐 안내**
   상용 코드 서명 인증서가 없는 작은 DLL은 *DLL 프록시* 및 UDP 소켓 사용으로 인해 휴리스틱 오탐이 발생할 수 있습니다. `v1.0.0` 파일의 SHA-256을 확인하세요:

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256 (`v1.0.0` — `version.dll`):**
   ```
   210f8c3de09ef8f844e8699d202777bb04d8577dd329e4663a2c26d81c22fa0d
   ```

---

## 설치 방법

1. **[Releases](https://github.com/thezenba/Renet/releases)**에서 `version.dll`을 다운로드합니다(또는 `compile.cmd`로 빌드).
2. Vagante를 종료합니다.
3. `version.dll`을 게임 메인 폴더(**`vagante.exe` 옆**)에 복사합니다.
   - *(선택)* 저장소를 `Renet\` 폴더에 클론했다면 `Renet\Instalar.cmd`를 실행하세요.
4. Vagante를 실행하고 **`F9`**를 누릅니다.

> `renet.ini`는 필수가 아닙니다. 없으면 **`hybrid`** 모드(LAN + PurrNet)로 `Renet\` 폴더가 자동 생성됩니다.  
> 모든 플레이어는 **같은 버전의 Vagante**(및 같은 게임플레이 모드)를 사용해야 합니다.

---

## 제거 방법 (5초 완료, 흔적 없음)

1. **Vagante를 종료합니다.**
2. 게임 폴더에서 **`version.dll`을 삭제**합니다*(또는 `Renet\Desinstalar.cmd` 실행)*.
3. *(선택)* 설정과 로그를 지우려면 **`Renet\`** 폴더를 삭제합니다.

`vagante.exe`, `data.vra`, `steam_api.dll`을 건드리지 않으므로 Steam 파일 무결성 검사 없이도 즉시 원래 상태로 돌아갑니다.

> **팁:** 파일을 지우지 않고 잠시 끄려면 게임 내에서 **`F9`**를 눌러 **Steam Original** 모드로 전환하세요.

---

## 플레이 방법

- **인터넷 (6자리 방 코드):** 호스트가 **`F9`** → **Hospedar Partida** → **Copiar**로 코드를 공유합니다. 참가자는 **`F9`** → **Colar**(또는 `Ctrl+V`)로 붙여넣기 → **Entrar na Sala**를 누릅니다.
- **LAN / VPN / 직접 IP:** 같은 네트워크에서는 **`F9`** LAN 목록에 자동 표시되며, 직접 연결 시 `IP:7777` 입력 후 **Conectar IP**를 누릅니다.
- **네트워크 모드 (`F9` 또는 `Renet/renet.ini`):** `hybrid`(기본값: LAN + PurrNet), `local`, `purrnet`, `steam`.

> **참고:** 현재 게임 내 `F9` 패널 UI는 포르투갈어로 표시됩니다.

---

## 설정 및 빌드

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

CLI 옵션: `--renet-host`, `--renet-join <CODE>`, `--renet-ip <IP:PORT>`, `--renet-name <NAME>`, `--renet-port <PORT>`, `--renet-mode <MODE>`, `--renet-relay <URL>`, `--renet-id <N>`.  
**`VaganteContinue.dll`**, **`NGPlusTrainer`(`dinput8.dll`)**, **`openal32.dll`**과 호환됩니다.  
빌드 (Visual Studio Build Tools x86, C17/C++17, 정적 링크 `/MT`): `compile.cmd`.

---

## 크레딧 및 라이선스

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)): MIT 라이선스 ([`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE), 원본 커밋: [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt)).
