
from PIL import Image, ImageOps
from io import BytesIO
import base64
import os
from paho.mqtt import publish


def converter_e_enviar(conteudo):

    largura, altura = 288, 104

    # Abrir e preparar a imagem recebida pelo FastAPI
    imagem = Image.open(BytesIO(conteudo))
    imagem = imagem.convert("L")
    imagem = ImageOps.pad(
        imagem, (largura, altura), color="white"
    )

    # Converter para preto e branco
    def converter_cor(valor):
        if valor < 160:
            return 0
        else:
            return 255

    imagem = imagem.point(converter_cor)
    imagem.save("src/mapa_preview.png")

    # Transformar os pixels em bytes
    dados = []

    for y in range(altura):
        for x in range(0, largura, 8):

            numero = 0

            for bit in range(8):
                pixel = imagem.getpixel((x + bit, y))

                if pixel == 0:
                    valor = 1
                else:
                    valor = 0

                numero = numero * 2 + valor

            dados.append(numero)

    # Converter os bytes para Base64
    mensagem = base64.b64encode(bytes(dados)).decode("ascii")

    # Enviar pelo MQTT
    publish.single(
        "evento/mapa",
        payload=mensagem,
        hostname="mqtt.janks.dev.br",
        port=1883,
        auth={
            "username": "aula",
            "password": "zowmad-tavQez"
        },
        qos=1,
        retain=True
    )

    print("Mapa enviado pelo MQTT!")

    return len(dados)
