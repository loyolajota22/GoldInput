# GoldInput

Plugin universal para dispositivos de entrada USB pra PS4 com jailbreak utilizando GoldHEN. Para reportar erros chame @loyolajota ou @joaoxxr0 no discord.

-----------------------------------------------------------------------------

O GoldInput é um plugin homebrew experimental que permite utilizar diferentes dispositivos de entrada USB diretamente em um PS4 com jailbreak.

Ele oferece suporte a diferentes controles, gamepads HID genéricos, mouses e teclados, lendo seus comandos diretamente através da USB e traduzindo-os para comandos de controle que os jogos de PS4 conseguem utilizar.

Os comandos dos dispositivos conectados são combinados com os dados do controle recebidos pelo jogo, utilizando o mesmo jogador do DualShock 4 conectado.

## Mouse & Keyboard Mapping

Talvez seja necessário desconectar e reconectar o teclado e o mouse enquanto estiver dentro do jogo caso um dos dois não funcione.

| Mouse / Teclado | PS4 Input |
|------------------|-----------|
| **WASD** | Analógico Esquerdo |
| **Movimento do Mouse** | Analógico Direito |
| **Left Click** | R2 |
| **Right Click** | L2 |
| **Space** | X |
| **E** | Quadrado |
| **Q** | Triângulo |
| **Ctrl** | Círculo |
| **Enter** | Options |

## Dispositivos suportados

O GoldInput inclui suporte para:

- Nintendo Switch Pro Controller
- DualSense (PlayStation 5)
- Controles Xbox One
- Controles Xbox Series
- Gamepads USB HID genéricos
- Mouses USB
- Teclados USB
- Outros dispositivos HID compatíveis

### Importante

O GoldInput é um **projeto experimental**.

Nem todos os dispositivos suportados foram testados em hardware real, pois não possuo todos os controles e dispositivos listados acima.

O suporte foi implementado para esses dispositivos, porém a compatibilidade real pode variar dependendo do modelo, implementação USB/HID, firmware do PS4 e jogo.

Caso você possua um desses dispositivos, fique à vontade para testá-lo e informar se funciona corretamente, parcialmente ou se apresenta algum problema.

## Recursos

- Suporte a diferentes controles USB
- Suporte a gamepads USB HID genéricos
- Suporte a mouse USB
- Suporte a teclado USB
- Não requer PC ou adaptador externo
- Funciona diretamente dentro dos jogos através de um plugin do GoldHEN

## Requisitos

- PS4 com jailbreak
- GoldHEN
- Dispositivo de entrada USB compatível
- DualShock 4

## Como usar

1. Certifique-se de que seu PS4 possui jailbreak e está executando o GoldHEN.
2. Ative os plugins nas configurações do GoldHEN.
3. Baixe e instale o PKG do GoldInput.
4. Abra o aplicativo GoldInput.
5. Pressione **OK** e aguarde a mensagem **"Plugin installed successfully."**
6. Feche o aplicativo após a instalação.
7. Conecte seu controle, mouse ou teclado ao PS4 através da USB.
8. Abra um jogo.
9. Mantenha o DualShock 4 ligado e conectado enquanto estiver utilizando o GoldInput.

## Compatibilidade

O GoldInput foi desenvolvido e testado em:

- PS4 firmware **14.00**
- GoldHEN

A compatibilidade com outras versões de firmware ainda não foi completamente verificada.

A compatibilidade pode variar dependendo do dispositivo e do jogo.

Relatórios de compatibilidade são bem-vindos.

Caso teste algum dispositivo, informe:

- Nome/modelo do dispositivo
- Firmware do PS4
- Versão do GoldHEN
- Se os botões/teclas funcionam corretamente
- Se os analógicos, gatilhos ou movimento do mouse funcionam corretamente
- Crashes ou outros comportamentos inesperados

Esses relatos ajudam a determinar quais dispositivos são realmente compatíveis com o GoldInput.

## Mouse e teclado

As teclas do teclado são mapeadas para botões e movimentos do controle.

Isso funciona através de **emulação de controle**, e não como suporte nativo a mouse e teclado. Os jogos continuam recebendo comandos equivalentes aos de um controle, portanto o comportamento do mouse pode variar dependendo da deadzone, sensibilidade e processamento dos analógicos de cada jogo.

## Limitações

os seguintes recursos podem estam indisponíveis:

- Bluetooth
- Vibração
- Giroscópio / controles de movimento
- Funcionalidades do touchpad
- Botão PS/Home/Guide
- Recursos específicos de determinados controles
- Botões adicionais de alguns mouses
- Teclas especiais de alguns teclados

Se precisar de algum deles, faca os comandos no seu DS4.

Atualmente, o DualShock 4 deve permanecer conectado enquanto outro dispositivo de entrada estiver sendo utilizado.

A compatibilidade com dispositivos HID genéricos não é garantida. Dispositivos HID podem utilizar diferentes formatos de reports, mapeamentos e implementações mesmo quando são identificados como dispositivos USB HID padrão.

## Aviso

O GoldInput é um projeto homebrew experimental gratuito fornecido no estado em que se encontra.

Alguns tipos de dispositivos suportados não foram testados por mim por não possuir todo o hardware necessário.

A presença do suporte no GoldInput **não garante que todos os controles, mouses, teclados ou modelos de dispositivos funcionarão corretamente**.

Os testes ficam atualmente a critério dos usuários que possuem hardware compatível.

Relatórios de bugs, compatibilidade e feedback técnico são bem-vindos.

Não há garantia de futuras atualizações, recursos adicionais ou compatibilidade com todos os jogos de PS4, versões de firmware, versões do GoldHEN ou dispositivos USB.
