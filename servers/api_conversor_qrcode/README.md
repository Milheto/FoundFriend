# API de imagens (mapa e QR code)

Servidor em Python ([FastAPI](https://fastapi.tiangolo.com/)) que o fluxo **Admin** do n8n chama para tratar as fotos que o atendente manda pelo WhatsApp.

| Arquivo | Papel |
|---|---|
| [`api_mapa.py`](api_mapa.py) | Define as rotas HTTP |
| [`conversor_imagem.py`](conversor_imagem.py) | Converte o mapa em bitmap e publica no MQTT |

## Rotas

| Rota | Recebe | Faz | Devolve |
|---|---|---|---|
| `POST /atualizar-mapa` | `imagem` (multipart) | Reduz a imagem para 288×104, passa para preto e branco (limiar 160), empacota 1 bit por pixel (3744 bytes) e publica em base64 no tópico MQTT `evento/mapa`, com `retain` | `{"mensagem": ..., "bytes_mapa": 3744}` |
| `POST /ler-qrcode` | `imagem` (multipart) | Lê o QR code da foto com OpenCV, testando a imagem normal, invertida e binarizada | `{"ok": true, "qr": "<texto>"}` |

Como o tópico `evento/mapa` é publicado com `retain`, um aparelho que se conecta depois recebe o último mapa na hora.

## Como rodar

```bash
cd servers/api_conversor_qrcode
pip install fastapi uvicorn python-multipart opencv-python numpy pillow paho-mqtt
mkdir -p src                      # a conversão salva src/mapa_preview.png
uvicorn api_mapa:app --port 8000
cloudflared tunnel --url http://localhost:8000   # gera a URL pública usada no n8n
```

Depois, troque a URL do túnel nos nós **HTTP Request**, **HTTP Request4** e **HTTP Request5** do workflow Admin (veja o [README do n8n](../../n8n/README_n8n.md)).
