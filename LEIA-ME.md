# Renet — Multiplayer PurrNet & Local para Vagante

O **Renet** é um mod em **C17 / C++17 (32-bit x86)** que integra a nova camada nativa de rede do **PurrNet (Cheetah)** diretamente no **Vagante**, eliminando a necessidade de depender dos servidores da Steam para criar salas e jogar em dupla ou em grupo.

Ele substitui as chamadas de rede/lobby da `steam_api.dll` em memória (sem modificar `vagante.exe`, `data.vra` ou `steam_api.dll` no disco) por uma camada híbrida com:

- **LAN / IP Direto / Localhost (UDP)**: zero servidor externo, zero latência extra, descoberta automática na rede local.
- **Salas PurrNet de 6 letras (Internet)**: conexão pela internet via **PurrLay** (relay gratuito da PurrNet com região **Brasil**) ou um relay próprio **Cheetah WebRTC P2P**, sem precisar abrir portas no roteador (sem port forwarding).
- **Steam Opcional**: se a Steam estiver aberta, conquistas/Workshop/controle continuam funcionando (`pass_through_steam=1`); se a Steam estiver fechada, o Vagante abre e joga multiplayer normalmente.

---

## Como Instalar

1. Certifique-se de que o arquivo `Renet\version.dll` exista (já compilado ou gerado via `Renet\compile.cmd`).
2. Execute **`Renet\Instalar.cmd`**.
   - Ele copia `Renet\version.dll` para a pasta raiz do jogo (`vagante\version.dll`).
   - Ele **não** sobrescreve nem altera `vagante.exe`, `data.vra`, `steam_api.dll`, `VaganteContinue.dll`, `dinput8.dll` (`NGPlusTrainer`) ou `OpenAL32.dll`.
3. Inicie o **Vagante** normalmente.

Para desinstalar, execute **`Renet\Desinstalar.cmd`** (remove apenas `version.dll` da raiz do jogo; suas configurações em `Renet\renet.ini` permanecem intactas).

---

## Como Jogar

### Painel dentro do jogo (`F9`)

Pressione **`F9`** a qualquer momento para abrir ou fechar o painel do Renet:

- **Hospedar Partida**: inicia o servidor local UDP (padrão `:7777`) e, nos modos `hybrid` ou `purrnet`, solicita automaticamente um **código de sala PurrNet de 6 caracteres**.
- **Copiar / Copiar IP**: copia o código de 6 letras ou seu `IP:PORTA` local para a área de transferência.
- **Entrar por Código da Sala PurrNet**: cole (`Ctrl+V` ou botão **Colar**) o código de 6 letras enviado pelo host e clique em **Entrar na Sala**.
- **Entrar por IP Direto / Localhost**: informe `IP:PORTA` (ex.: `127.0.0.1:7777` ou `192.168.1.50:7777`) e clique em **Conectar IP**.
- **Salas Descobertas na Rede Local (LAN)**: servidores abertos na mesma rede Wi-Fi/cabo aparecem automaticamente com botão **Entrar**.
- **Apelido / Porta / Relay / Salvar**: edita e grava diretamente em `Renet\renet.ini`.
- **HUD Canto: ON/OFF**: mostra ou oculta o selo compacto no canto superior direito enquanto estiver hospedando ou conectado.
- **Modo de Rede `< >`**: alterna entre:
  - `hybrid` (recomendado): **Local/LAN UDP + Sala PurrNet simultaneamente** (um jogador na mesma rede pode entrar por IP/LAN enquanto outro entra pela internet usando o código de 6 letras).
  - `local`: somente LAN / IP direto UDP (zero internet).
  - `purrnet`: somente Sala PurrNet (internet sem abrir portas).
  - `steam`: desativa o Renet e usa a Steam original.

> **Dica:** você também pode usar o menu multiplayer nativo do próprio Vagante (*Host* / *Join Game*). No modo `hybrid` ou `local`, as salas LAN descobertas aparecem no navegador nativo de lobbies.

---

### Jogar pela Internet (sem abrir portas no roteador)

1. No modo `hybrid` (padrão) ou `purrnet`, o host clica em **Hospedar Partida** (ou usa `--renet-host`).
2. Aguarde aparecer o **Código da Sala** de 6 letras (ex.: `K7QF2M`).
3. Envie o código para os demais jogadores.
4. Cada jogador pressiona **`F9`**, cola o código em **Entrar por Código da Sala PurrNet** e clica em **Entrar na Sala**.

O tráfego passa pelo relay gratuito **PurrLay** (`https://purrtransport.purrservers.com`), que seleciona automaticamente a região de menor ping (incluindo **`brazil`**).

---

### Jogar Localmente (LAN, VPN/Radmin/ZeroTier ou mesmo PC)

- **Mesma rede (LAN):** basta o host clicar em **Hospedar Partida**. O outro PC verá a sala automaticamente em **Salas Descobertas na Rede Local (LAN)** (`F9`) ou pode conectar em `IP_DO_HOST:7777`.
- **Mesmo PC (duas instâncias para teste):** o Renet aloca automaticamente slots distintos (`Local\RenetSlot_<id>_<slot>`) para gerar `CSteamID`s diferentes para cada instância. Basta abrir a 1ª com `--renet-host` e a 2ª com `--renet-ip 127.0.0.1:7777`.

---

## Configuração (`Renet\renet.ini`)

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

| Chave | Padrão | Descrição |
|---|---|---|
| `mode` | `hybrid` | `hybrid`, `local`, `purrnet` ou `steam` |
| `player_name` | *(vazio)* | Apelido exibido no jogo (vazio = nome da Steam ou usuário do Windows) |
| `udp_port` | `7777` | Porta UDP local para LAN / IP direto |
| `discovery_port` | `47777` | Porta UDP de beacon LAN (faz fallback automático se ocupada) |
| `relay_url` | `https://purrtransport.purrservers.com` | URL do PurrLay (`https://...`) ou relay próprio Cheetah (`ws://` / `wss://`) |
| `project_key` | *(vazio)* | Chave opcional de projeto PurrLay |
| `pass_through_steam` | `1` | `1` mantém conquistas/Workshop/controle da Steam se aberta |
| `show_hud` | `1` | `1` exibe o selo compacto do Renet no canto superior direito |

---

## Relay Próprio (PurrNet Cheetah WebRTC)

Se quiser hospedar seu próprio servidor de sinalização/relay Cheetah (sem depender do PurrLay público), basta apontar `relay_url` em `Renet\renet.ini` (ou `--renet-relay`) para o endereço WebSocket do seu servidor:

```ini
relay_url=ws://SEU-IP:PORTA
; ou com TLS:
relay_url=wss://seu-dominio.exemplo
```

A camada nativa PurrNet Cheetah já inclui o cliente WebSocket, TLS, STUN, ICE, DTLS, SCTP e WebRTC P2P compilados diretamente em `version.dll`.

---

## Flags de Linha de Comando (CLI)

Úteis para criar atalhos ou testar rapidamente:

| Flag | Exemplo | Efeito |
|---|---|---|
| `--renet-host` | `vagante.exe --renet-host` | Inicia automaticamente como host ao abrir o jogo |
| `--renet-join <CODIGO>` | `vagante.exe --renet-join K7QF2M` | Entra automaticamente na sala PurrNet de 6 letras |
| `--renet-ip <IP:PORTA>` | `vagante.exe --renet-ip 127.0.0.1:7777` | Conecta automaticamente por IP direto UDP |
| `--renet-name <NOME>` | `--renet-name Jogador2` | Define o apelido para esta execução |
| `--renet-port <PORTA>` | `--renet-port 7777` | Define a porta UDP local |
| `--renet-mode <MODO>` | `--renet-mode local` | Força `hybrid`, `local`, `purrnet` ou `steam` |
| `--renet-relay <URL>` | `--renet-relay ws://127.0.0.1:8080` | Substitui a URL do relay |
| `--renet-id <N>` | `--renet-id 12345` | Define um `accountId` Steam virtual fixo |

---

## Compatibilidade com Outros Mods

O Renet foi desenhado como proxy de **`version.dll`** justamente para conviver em paz com o restante do seu setup:

- **`VaganteContinue.dll`**: compatível (preserva a DLL intacta e faz hook apenas em `SwapBuffers` quando presente).
- **`NGPlusTrainer` (`dinput8.dll`)**: compatível (o Renet **não** toca em `Client::step` `RVA 0x2a249c` nem em `Player::hurt` `RVA 0x2f9020`).
- **`OpenAL32.dll`**: compatível (DLL separada, sem colisão).

Logs de diagnóstico ficam em `Renet\renet_<pid>.log` e `Renet\renet.log`.

---

## Como Recompilar

Requer **Visual Studio Build Tools** (x86 / MSVC) com suporte a C17 e C++17:

```cmd
Renet\compile.cmd
```

O script compila os arquivos C17 nativos do **PurrNet Cheetah** (em `Renet\third_party\purrnet\`, licença MIT), os módulos C++17 do **Renet** (em `Renet\src\`) e gera `Renet\version.dll`.

---

## Créditos & Licenças

- **PurrNet / Cheetah** (`https://github.com/PurrNet/Cheetah` / `https://purrnet.dev`): licença MIT (cópia preservada em `Renet\third_party\purrnet\LICENSE` e versão registrada em `Renet\third_party\purrnet\UPSTREAM.txt`).
