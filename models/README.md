# PCB e Modelos 3D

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
