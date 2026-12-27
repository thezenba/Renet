# Renet — Multiplayer Local & PurrNet para Vagante

<p align="center">
  <a href="../README.md">English</a> |
  <b>Português (BR)</b> |
  <a href="README.es.md">Español</a> |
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

**Renet** é um mod **open-source** (C17 / C++17, 32-bit x86) que substitui o transporte de multiplayer do **Vagante** pela camada nativa do **[PurrNet Cheetah](https://purrnet.dev)**, permitindo jogar em dupla ou em grupo:

- **Pela internet sem abrir portas e sem Steam**, usando um código de sala de 6 letras via relay oficial **PurrLay** (com região **`brazil`**) ou relay próprio WebRTC.
- **Em LAN / IP direto / VPN** (Radmin, ZeroTier, Tailscale) com descoberta automática na rede local.
- **Sem transmitir vídeo** (alternativa direta ao Parsec / Remote Play): cada jogador roda o próprio Vagante nativo em qualidade máxima e com o próprio controle/teclado.

> **Arquivos originais intactos:** o Renet **nunca** modifica `vagante.exe`, `data.vra` ou `steam_api.dll` no disco.

---

## Por que é só uma `version.dll`? (e por que você pode confiar)

É normal desconfiar quando um mod pede para colocar uma `.dll` na pasta do jogo. Aqui está exatamente como ela funciona e como verificar por conta própria:

1. **Por que o nome é `version.dll`?**
   O executável original `vagante.exe` importa a DLL `VERSION.dll` do Windows para ler metadados de versão. Quando existe uma `version.dll` na pasta do jogo, o Windows carrega ela automaticamente — uma técnica padrão em mods de jogos para Windows chamada *DLL proxy*. Todas as **17 funções originais** da `SysWOW64\version.dll` são encaminhadas normalmente (`src/version_proxy.cpp` e `src/version.def`).

2. **O que o Renet faz (e o que ele NÃO faz)**
   - ✅ Intercepta **em memória** apenas as chamadas de rede/lobby da `steam_api.dll` (mantendo conquistas, Workshop e controle funcionando se a Steam estiver aberta).
   - ✅ Abre um socket UDP local (`7777` e beacon LAN `47777`) para partidas locais.
   - ✅ Conecta ao relay público da PurrNet (`https://purrtransport.purrservers.com`) — ou ao relay que você configurar em `Renet/renet.ini` — somente quando você usa o modo `hybrid` ou `purrnet`.
   - ✅ Desenha o painel `F9` e o selo discreto de status usando OpenGL/GDI+.
   - ❌ **Não** altera `vagante.exe`, `data.vra` ou `steam_api.dll`.
   - ❌ **Não** acessa arquivos pessoais, navegador, senhas, Discord, nem executa comandos do sistema.
   - ❌ **Não** modifica o Registro do Windows e **não** instala serviços ou inicialização automática.
   - ❌ **Não** baixa nenhum executável ou DLL externa.

3. **Código 100% aberto e compilável por você**
   - Todo o código-fonte do mod está em [`src/`](../src/).
   - A camada de rede **PurrNet Cheetah** vendored em [`third_party/purrnet/`](../third_party/purrnet/) é exatamente o código oficial sob licença MIT (versão registrada em [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt) e licença em [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE)).
   - Se preferir não usar a DLL pronta da aba Releases, você pode auditar o código e compilar a sua própria `version.dll` rodando `compile.cmd`.

4. **Sobre alertas de antivírus (falso positivo)**
   Uma DLL pequena, recém-compilada e sem certificado pago de assinatura digital (*code signing*) pode ocasionalmente disparar alertas heurísticos genéricos em antivírus — especialmente por fazer *DLL proxy* e abrir sockets UDP. Se quiser conferir a integridade exata do arquivo baixado da Release `v1.0.1`, compare o SHA-256:

   ```cmd
   certutil -hashfile version.dll SHA256
   ```

   **SHA-256 (`v1.0.1` — `version.dll`):**
   ```
   ada771d29e8ae337910cd0cadf167c7e40b504a7b9848429e3cfc821dd34e739
   ```

---

## Como Instalar

1. Baixe `version.dll` na aba **[Releases](https://github.com/thezenba/Renet/releases)** (ou compile via `compile.cmd`).
2. Feche o Vagante.
3. Cole `version.dll` na pasta principal do jogo, **ao lado de `vagante.exe`**.
   - *(Opcional)* Se você clonou este repositório dentro da pasta `Renet\` do jogo, pode apenas executar `Renet\Instalar.cmd`.
4. Abra o Vagante normalmente e pressione **`F9`**.

> **Não precisa enviar `renet.ini` para outros jogadores:** se não existir, o Renet cria a pasta `Renet\` automaticamente usando o modo **`hybrid`** (LAN + PurrNet).  
> Todos os jogadores precisam estar na **mesma versão do Vagante** (e com os mesmos mods de gameplay, se usarem algum).

---

## Como Desinstalar (em 5 segundos, sem deixar rastro)

Se você quiser remover o mod ou voltar imediatamente para o multiplayer original da Steam:

1. **Feche o Vagante.**
2. **Apague o arquivo `version.dll`** da pasta do jogo *(ou execute `Renet\Desinstalar.cmd`)*.
3. *(Opcional)* Se quiser apagar também o arquivo de configuração e os logs gerados, apague a pasta **`Renet\`**.

**Pronto!** Como `vagante.exe`, `data.vra` e `steam_api.dll` nunca são modificados, o jogo volta exatamente ao estado original — você não precisa nem usar "Verificar integridade dos arquivos" na Steam.

> **Dica:** se quiser apenas desativar o Renet temporariamente sem apagar o arquivo, aperte **`F9`** dentro do jogo e troque **Modo de Rede** para **Steam Original**.

---

## Como Jogar

### Pela internet (código de sala de 6 letras — sem abrir portas)
1. **Host:** abra o jogo → pressione **`F9`** → (opcional) defina seu **Apelido** e clique em **Salvar** → clique em **Hospedar Partida**.
2. Em poucos segundos aparecerá o **Código da Sala PurrNet** (ex.: `K7QF2M`). Clique em **Copiar** e envie para os outros jogadores.
3. **Demais jogadores:** abram o jogo → pressionem **`F9`** → (opcional) definam seu **Apelido** → cliquem em **Colar** (ou `Ctrl+V`) em **Entrar por Código da Sala PurrNet** → cliquem em **Entrar na Sala**.

### Em LAN, mesmo PC ou VPN (Radmin / ZeroTier / Tailscale)
- **Mesma rede (LAN):** basta o host clicar em **Hospedar Partida**. A sala aparece automaticamente na seção **Salas Descobertas na Rede Local (LAN)** no painel **`F9`** — clique em **Entrar**.
- **IP direto / VPN:** informe `IP:7777` em **IP Direto** e clique em **Conectar IP**.
- No modo **`hybrid`** (padrão), LAN e código PurrNet funcionam **ao mesmo tempo**.

### Modos de rede (`F9` ou `Renet/renet.ini`)
| Modo | Descrição |
|---|---|
| `hybrid` *(padrão)* | Local/LAN UDP + Sala PurrNet de 6 letras simultaneamente |
| `local` | Somente LAN / IP direto UDP (zero internet) |
| `purrnet` | Somente Sala PurrNet pela internet |
| `steam` | Desativa o Renet e encaminha tudo para a Steam original |

---

## Configuração (`Renet/renet.ini`)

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

- Para usar um **relay próprio PurrNet Cheetah WebRTC P2P**, basta trocar `relay_url` para `ws://IP:PORTA` ou `wss://seu-dominio`.
- Com `pass_through_steam=1`, conquistas/Workshop/controle da Steam continuam funcionando quando a Steam estiver aberta (e o jogo funciona normalmente offline quando ela estiver fechada).

### Flags de linha de comando (opcional)
| Flag | Exemplo | Efeito |
|---|---|---|
| `--renet-host` | `vagante.exe --renet-host` | Inicia hospedando automaticamente |
| `--renet-join <CODIGO>` | `--renet-join K7QF2M` | Entra automaticamente na sala PurrNet |
| `--renet-ip <IP:PORTA>` | `--renet-ip 127.0.0.1:7777` | Conecta por IP direto UDP |
| `--renet-name <NOME>` | `--renet-name Jogador2` | Define o apelido para esta execução |
| `--renet-port <PORTA>` | `--renet-port 7777` | Define a porta UDP local |
| `--renet-mode <MODO>` | `--renet-mode local` | Força `hybrid`, `local`, `purrnet` ou `steam` |
| `--renet-relay <URL>` | `--renet-relay ws://127.0.0.1:8080` | Substitui a URL do relay |
| `--renet-id <N>` | `--renet-id 12345` | Define um `accountId` virtual fixo |

---

## Compatibilidade

Por usar o proxy de `version.dll`, o Renet convive normalmente com outros mods comuns de Vagante:
- **`VaganteContinue.dll`**: compatível (preservada intacta; o Renet encadeia o hook de `SwapBuffers`).
- **`NGPlusTrainer` (`dinput8.dll`)**: compatível (o Renet não toca nos pontos de hook `Client::step` / `Player::hurt`).
- **`openal32.dll`**: compatível (DLL independente).

---

## Como Compilar do Zero

Requer **Visual Studio Build Tools** (x86 / MSVC) com suporte a C17 e C++17:

```cmd
compile.cmd
```

O script compila:
1. A camada nativa **PurrNet Cheetah** (C17 x86) em `third_party/purrnet/`.
2. Os módulos do **Renet** (C++17 x86) em `src/`.
3. Gera `version.dll` com linkagem estática (`/MT`), sem precisar instalar Visual C++ Redistributable.

---

## Créditos e Licenças

- **PurrNet / Cheetah** ([`PurrNet/Cheetah`](https://github.com/PurrNet/Cheetah) · [purrnet.dev](https://purrnet.dev)): licença MIT preservada em [`third_party/purrnet/LICENSE`](../third_party/purrnet/LICENSE) e commit de origem registrado em [`third_party/purrnet/UPSTREAM.txt`](../third_party/purrnet/UPSTREAM.txt).
