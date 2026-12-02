# Firmware do aparelho (ESP32-S3)

Tudo está em um único arquivo: [`main.cpp`](main.cpp). Ele cuida das telas do e-paper, do joystick, do GPS, da bússola, do LoRa e do Wi-Fi/MQTT usado no vínculo do balcão.

## Hardware e pinos

| Componente | Pinos |
|---|---|
| E-paper 2,9" (`GxEPD2_290_T94_V2`) | CS 10, DC 14, RST 15, BUSY 16 |
| Joystick | cima 39, baixo 40, esquerda 47, direita 38, centro 21 |
| GPS (UART1, 9600) | RX 18, TX 48 |
| Módulo LoRaWAN por comandos AT (UART2, 9600) | RX 41, TX 42 |
| Bússola GY-271 / QMC5883P (I²C) | SDA 1, SCL 2 |

## Bibliotecas

`GxEPD2`, `U8g2_for_Adafruit_GFX`, `GFButton`, `QRCodeGFX`, `TinyGPSPlus`, `MQTT` (256dpi), `ArduinoJson`.

Também usa, do core do ESP32: `WiFi`, `Preferences`, `Wire` e `mbedtls/base64`.

## O que entra e o que sai

| Canal | Direção | Conteúdo |
|---|---|---|
| Tela de início | mostra | QR code com `fg/<ID do aparelho>` (o ID vem do MAC do ESP) |
| MQTT `/fg/<ID do aparelho>` | recebe | JSON do grupo, publicado pelo n8n no vínculo |
| MQTT `evento/mapa` | recebe | Bitmap do mapa 288×104 em base64, publicado pela API de imagens |
| LoRa `AT+SEND=1:...` | envia | `id,lat,lon,bateria,alerta` a cada 5–10 s |
| LoRa `RX:<porta>:<hex>` | recebe | Posições do grupo, 3 bytes por pessoa (`Y`, `X`, `alerta`) |

O grupo, o mapa e a calibração da bússola ficam salvos em `Preferences`, então continuam lá depois de desligar o aparelho.

## Telas

**Início** → **Grupo** → **Mapa** → **Bússola** → **Reunir**: troca com esquerda e direita no joystick.

As telas **SOS** e **Chamado** abrem sozinhas quando alguém do grupo pede ajuda ou chama o grupo. Segurar o centro por 3 s liga ou desliga o próprio SOS.

## Antes de gravar

Em `main.cpp`, confira:

- `WIFI_NOME`, `WIFI_SENHA`, `MQTT_USUARIO` e `MQTT_SENHA` (por volta da linha 137)
- `MEU_ID` (linha 28)
- `LAT_NORTE`, `LAT_SUL`, `LON_OESTE` e `LON_LESTE`: as bordas do mapa do evento

## Testar sem LoRa nem GPS

Pelo Monitor Serial (115200 baud):

- `-23.58750,-46.65850` simula a própria posição.
- `RX:1:64C800FFFF00` simula uma descida do LoRa.
