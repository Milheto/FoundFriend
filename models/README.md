# PCB e Modelos 3D

---

## Esquemático

![Esquemático da placa do FoundFriends](esquematico.png)

O esquemático foi feito no **EasyEDA** e está dentro do `PCB.json` (seção 2). A imagem acima mostra a folha completa. Clique nela para ver em tamanho real.

### Ligações principais

| Módulo | Pino do módulo | Ligado em |
|---|---|---|
| **Tela e-paper 2,9"** (U3) | RES · SS · MOSI | GPIO15 · GPIO10 · GPIO11 |
| | Busy · D/C · SCK | GPIO16 · GPIO14 · GPIO12 |
| **LoRaWAN Radioenge** (U2) | TX_1 · RX_1 | GPIO41 · GPIO42 |
| **GPS Adafruit Ultimate v3** (U6) | TX · RX | GPIO18 · GPIO17 |
| **Bússola GY-271** (U7) | SDA · SCL | GPIO1 · GPIO2 |
| **Joystick 5 direções** (SW1) | Cima · Baixo · Esquerda · Direita · Centro | GPIO38 · GPIO21 · GPIO40 · GPIO47 · GPIO39 |
| | COM | GND |
| **INA219** (P1) | SDA · SCL | GPIO1 · GPIO2 (mesmo I²C da bússola) |

### Alimentação

Bateria 18650 → **HW-373** (carregador com proteção) → **INA219** (Vin+ → Vin−, mede a corrente) → **conversor boost** (5 V) → **diodo 1N5819** → pino **5V0** do ESP32-S3.
O ESP32-S3 gera os **3,3 V** (rede `VCC`) que alimentam a tela, a bússola, o GPS e o INA219.

---

## Como Utilizar os Arquivos

### 1. Impressão 3D (`caixa.stl` e `tampa.stl`)
Os arquivos `.stl` foram modelados no **Onshape** e já estão exportados na escala correta (`mm`), prontos para serem importados diretamente no fatiador (Bambu Studio, OrcaSlicer, PrusaSlicer ou Cura):
* **Orientação sugerida:** Posicione a face externa plana da `caixa.stl` e da `tampa.stl` apoiada diretamente na mesa de impressão para minimizar a necessidade de suportes.
* **Materiais recomendados:** PETG ou PLA (para maior resistência mecânica e térmica em uso externo, dê preferência ao PETG).

### 2. Projeto da Placa (`PCB.json`)
O arquivo `PCB.json` corresponde ao formato nativo **EasyEDA Source** e permite abrir e editar o projeto completo da placa:
1. Acesse o editor do **EasyEDA** (Standard ou Pro, conforme a versão em que foi gerado).
2. No menu superior, vá em **Arquivo (`File`) → Abrir (`Open`) → EasyEDA Source...**
3. Selecione o arquivo `PCB.json` deste repositório para carregar o layout da PCB, visualizar em 3D ou exportar os arquivos **Gerber** para fabricação.

### 3. Modelo 3D da Placa (`PCB.obj`)
O arquivo `PCB.obj` representa a geometria tridimensional da placa montada com os componentes (ESP32, conectores, botões e sensores):
* **Validação mecânica (CAD):** Pode ser importado no **Onshape** (ou SolidWorks/Fusion) em conjunto com `caixa.stl` e `tampa.stl` para verificar folgas internas, alinhamento do joystick com os furos da tampa e posição da tela e-paper antes de imprimir.
* **Visualização rápida:** Pode ser aberto diretamente no Visualizador 3D do Windows, Blender ou MeshLab sem necessidade de instalar software de eletrônica.
* **Como gerar a partir do `PCB.json`:** Caso precise exportar novamente pelo EasyEDA, abra o `PCB.json`, acesse a visualização 3D (**View → 3D View**) e exporte em **File → Export → 3D File (.obj)**.
