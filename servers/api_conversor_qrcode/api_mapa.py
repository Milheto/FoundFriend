
from fastapi import FastAPI, UploadFile, File
from conversor_imagem import converter_e_enviar
import cv2
import numpy as np
app = FastAPI()


@app.post("/atualizar-mapa")
async def atualizar_mapa(
    imagem: UploadFile = File(...),
):
    conteudo = await imagem.read()

    tamanho_mapa = converter_e_enviar(conteudo)

    return {
        "mensagem": "Mapa convertido e publicado no MQTT!",
        "bytes_mapa": tamanho_mapa
    }

def _ler_qr(img):
    detectores = [cv2.QRCodeDetector()]
    if hasattr(cv2, "QRCodeDetectorAruco"):  # leitor mais forte (OpenCV >= 4.8)
        detectores.append(cv2.QRCodeDetectorAruco())

    cinza = cv2.cvtColor(img, cv2.COLOR_BGR2GRAY)

    # diminui fotos muito grandes
    h, w = cinza.shape
    if max(h, w) > 1200:
        f = 1200 / max(h, w)
        cinza = cv2.resize(cinza, None, fx=f, fy=f)

    _, pb = cv2.threshold(cinza, 0, 255, cv2.THRESH_BINARY + cv2.THRESH_OTSU)

    variacoes = [cinza, cv2.bitwise_not(cinza), pb, cv2.bitwise_not(pb)]

    for v in variacoes:
        v = cv2.copyMakeBorder(v, 50, 50, 50, 50, cv2.BORDER_CONSTANT, value=255)  # margem branca
        for d in detectores:
            texto, _, _ = d.detectAndDecode(v)
            if texto:
                return texto
    return ""


@app.post("/ler-qrcode")
async def ler_qrcode(
    imagem: UploadFile = File(...),
):
    conteudo = await imagem.read()

    img = cv2.imdecode(np.frombuffer(conteudo, np.uint8), cv2.IMREAD_COLOR)
    if img is None:
        return {"ok": False, "qr": ""}

    qr = _ler_qr(img)
    return {"ok": bool(qr), "qr": qr}