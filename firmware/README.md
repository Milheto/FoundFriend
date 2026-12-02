# Firmware (ESP32)

| Pasta | O que é |
|---|---|
| [`aparelho/`](aparelho/) | Firmware principal do aparelho FoundFriends: telas no e-paper, joystick, GPS, LoRa e Wi-Fi/MQTT para o vínculo no balcão. |
| [`teste-mapa/`](teste-mapa/) | Programa de teste separado: só desenha o mapa do festival no e-paper, para conferir a conversão da imagem. |

> *[TODO: firmware da estação base (João)]*

Cada pasta segue o formato do PlatformIO (`src/` + `include/`) e é um programa independente, com `setup()` e `loop()` próprios. Por isso elas **não podem ser compiladas juntas**.

---

## Aparelho

### Hardware e pinos

| Componente | Pinos do ESP32 |
|---|---|
| E-paper 2,9" (`GxEPD2_290_T94_V2`) | CS 10, DC 14, RST 15, BUSY 16 |
| Joystick (cima, baixo, esquerda, direita, centro) | 4, 5, 6, 7, 8 |
| GPS (UART1, 9600 baud) | RX 18, TX 17 |
| Módulo LoRa por comandos AT (UART2, 9600 baud) | RX 41, TX 42 |

### Bibliotecas

- `GxEPD2` e `U8g2_for_Adafruit_GFX`: tela e fontes
- `GFButton`: joystick
- `QRCodeGFX`: QR code na tela de início
- `TinyGPSPlus`: leitura do GPS
- `MQTT` (256dpi) e `ArduinoJson`: recebimento do grupo e do mapa
- `Preferences`: dados salvos na memória do ESP

### Telas

Navegação com o joystick (esquerda/direita troca de tela):

**Início** (código de vínculo + QR) → **Grupo** → **Mapa** → **Bússola** → **Reunir**

As telas de alerta **SOS** e **Chamado** abrem sozinhas quando alguém do grupo pede ajuda. Segurar o centro por 3 s liga ou desliga o próprio SOS.

### Comunicação

- **LoRa:**
  - Envia a posição a cada 5–10 s (intervalo aleatório para evitar colisões) no formato `id,lat,lon,bateria,alerta`, via `AT+SEND`.
  - Recebe a "descida" com as posições do grupo (`RX:<porta>:<hex>`, 3 bytes por pessoa).
- **MQTT** (porta 1883):
  - Assina `evento/mapa` (mapa em base64).
  - Assina `/evento/grupo/+` (dados do grupo enviados pelo balcão).

### Antes de gravar

Em [`aparelho/src/main.cpp`](aparelho/src/main.cpp), ajuste:

| Constante | Linha | O que é |
|---|---|---|
| `WIFI_NOME`, `WIFI_SENHA` | ~65 | Rede Wi-Fi do balcão (no repositório fica o placeholder `SENHA_WIFI`) |
| `MQTT_USUARIO`, `MQTT_SENHA` | ~68 | Acesso ao broker (no repositório fica o placeholder `SENHA_MQTT`) |
| `MEU_ID` | ~23 | Posição deste aparelho no grupo, **diferente em cada aparelho** |

> Nunca faça commit com as senhas reais preenchidas.

### Testar sem LoRa/GPS

Pelo Monitor Serial (115200 baud):

- `-23.58750,-46.65850` simula a posição do GPS.
- `RX:1:64C800FFFF00` simula uma descida recebida pelo LoRa.

---

## Teste do mapa

- [`teste-mapa/imagens/mapa_original.png`](teste-mapa/imagens/mapa_original.png) é a imagem original do mapa.
- [`teste-mapa/imagens/mapa_296x128.png`](teste-mapa/imagens/mapa_296x128.png) é a versão reduzida para a tela.
- [`teste-mapa/include/mapa.h`](teste-mapa/include/mapa.h) é essa versão convertida em bitmap (array de bytes).
- [`teste-mapa/src/teste_mapa.cpp`](teste-mapa/src/teste_mapa.cpp) desenha o bitmap na tela e para.
