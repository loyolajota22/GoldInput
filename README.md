<p align="center">
  <img src="docs/images/banner.png" alt="Gold Input: teclado e mouse USB como um DualShock 4" width="100%">
</p>

<h3 align="center">Seu teclado e mouse USB como o controle do PS4. Em todo lugar.</h3>

Para reportar erros chame @loyolajota ou @joaoxxr0 no Discord.

---

> [!IMPORTANT]
> **No PS4 o mouse vira o analógico direito.** Um analógico só diz ao jogo *a que velocidade* girar a
> câmera, e todo jogo limita essa velocidade. Movimentos pequenos e rastreamento saem quase 1:1, mas
> viradas rápidas são cortadas pelo limite do próprio jogo. Nenhum conversor consegue passar disso.

## O que é

O Gold Input faz um teclado e um mouse USB ligados a um PS4 com jailbreak virarem um **DualShock 4 que o
console inteiro enxerga**: tela inicial, botão PS, menu rápido e todos os jogos.

Ele tem duas partes:

- **O conversor** (`goldinput.bin`), um payload do GoldHEN. Pega o teclado e o mouse do sistema, cria um
  DualShock 4 virtual para o seu usuário e desliga o controle real para os jogos lerem o virtual.
- **O app** (Gold Input), um app homebrew que liga e desliga o conversor, edita teclas e ajustes do mouse e
  mostra o que cada tecla faz.

<p align="center">
  <img src="docs/images/home.png" alt="Tela Home" width="49%">
  <img src="docs/images/bindings.png" alt="Tela Bindings" width="49%">
</p>

## Destaques

- **Controle de verdade para o sistema**: o PS4 vê um DualShock 4 real atribuído ao seu usuário.
- **Qualquer tecla pode ser qualquer botão**: até quatro teclas/botões do mouse por botão do controle,
  todas as teclas do teclado (F13–F24 incluídas), até 8 botões do mouse e a roda.
- **Feito também para PS2 Classics**: Start e Select vêm de cliques nos terços do touchpad (Tab e Backspace).
- **Mouse que mira o melhor que um analógico permite**: sensibilidade em cm por volta completa; um
  **teste de giro** de 1 minuto em cada jogo mede a zona morta e as velocidades de giro.
- **Jogos que leem o mouse USB sozinhos** (Terraria) recebem o mouse de verdade enquanto rodam.
- **Tester** que acende cada tecla pressionada e mostra o que ela faz no controle, e **Mouse check**.
- Teclados e mouses ligados depois são achados em poucos segundos.

## Como usar

**Você precisa de:** PS4 com jailbreak e **GoldHEN** com o **BIN loader** ligado, um teclado e um mouse USB
(com fio, ou sem fio com o receptor USB).

1. Instale o **`GoldInput-vXX.XX.pkg`** com o **Package Installer** do GoldHEN.
   *Se você usava a versão antiga (plugin), desinstale antes com o `ProCon-Uninstaller.pkg`.*
2. Ligue o teclado e o mouse no PS4.
3. Abra o **Gold Input** e aperte **Start converter**. Uma notificação mostra o que foi pego, seu
   DualShock 4 desliga e, daí em diante, teclado e mouse são o seu controle.
4. Em cada jogo que você joga com o mouse, deixe a sensibilidade de câmera do jogo alta, aperte **Alt+T** e
   siga os seis passos do teste de giro (Espaço marca, Esc para).

O app envia o conversor ao BIN loader do GoldHEN na porta 9090. Se ele disser que o BIN loader não responde,
desligue e ligue de novo nas configurações do GoldHEN. Também dá para mandar o `.bin` de um PC:
`python tools/send_payload.py payload/goldinput.bin <ip-do-ps4>`.

**Para parar:** botão **Stop converter** no app, ou **Ctrl+Alt+End**. Depois aperte o botão PS do seu
DualShock 4 para ligá-lo de novo.

## Controles padrão

| Teclado e mouse | DualShock 4 |
|---|---|
| W A S D | Analógico esquerdo |
| Mouse | Analógico direito |
| Espaço / Ctrl / Q / E | X / Círculo / Triângulo / Quadrado |
| F | R1 |
| Botão direito / esquerdo | L2 / R2 |
| Shift / Botão do meio | L3 / R3 |
| Setas, roda do mouse | D-pad |
| Enter / Home | OPTIONS / botão PS |
| Tab / Backspace | Terço direito / esquerdo do touchpad |

Mude tudo na tela **Bindings** do app ou em `/data/goldinput/config.ini`.

### Atalhos enquanto o conversor roda

| Aperte | Para |
|---|---|
| Ctrl+Alt+End | Parar o conversor |
| Alt+PgUp / Alt+PgDn | Mouse mais rápido / mais lento |
| Alt+T | Teste de giro |
| Alt+M | Dar o mouse ao jogo, ou pegar de volta |
| Alt+Delete | Desligar controles reais |

## Seus arquivos

Tudo fica em **`/data/goldinput/`**: `config.ini` (teclas e ajustes; o conversor aplica mudanças em até 1 s,
dá para editar por FTP), `goldinput.log` e `status`.

## Lista de compatibilidade

`docs/index.html` + `docs/games.json` são o site da lista de jogos testados do Gold Input.

## Compilando

- **Conversor:** `payload/` com o [ps4-payload-sdk](https://github.com/Scene-Collective/ps4-payload-sdk)
  (`PS4SDK=~/ps4-payload-sdk make`). Há um workflow em `.github/workflows/build-payload.yml`.
- **App e PKG:** `app/` com o [ps4-kit](https://github.com/iHaiDeeZ/ps4-kit) (`app/build.sh` no WSL). Gera
  `out/GoldInput-vXX.XX.pkg` (título `GINP00001`) já com o `goldinput.bin` dentro, então compile o payload
  antes. `app/pc/build.sh` renderiza as telas no PC.
- `common/goldinput_settings.h` é compartilhado pelos dois.
- `legacy-plugin/` guarda o código do plugin antigo, só como referência.

## Avisos

Projeto homebrew experimental e gratuito, fornecido como está, sem garantia de compatibilidade com todos os
jogos, firmwares ou dispositivos. Alguns jogos proíbem adaptadores de teclado e mouse no online: confira as
regras antes. Sem ligação com a Sony Interactive Entertainment. Use no seu console, com jogos que você
possui, por sua conta e risco.

## Créditos

O conversor e o app vêm do **[KBM-PS4](https://github.com/iHaiDeeZ/KBM-PS4)** de iHaiDeeZ (licença MIT).
Também: **GoldHEN**, **Scene Collective ps4-payload-sdk**, **OpenOrbis**, **stb** (Sean Barrett), fontes
**Roboto** e **Liberation Mono** (SIL OFL). Licença em [LICENSE](LICENSE).
