# Node-RED

`flows.json` é o export dos fluxos (Menu → Export → All flows).

## Importar
Menu → Import → selecione `flows.json`.

## Nós extras necessários
- postgresql
- base64

> Antes de commitar um novo export, confira se não há senhas ou tokens dentro do JSON.

## Fluxo

O fluxo no Node-RED é dividido em três frentes principais:

1. **Subida de Telemetria (Uplink LoRa → PostgreSQL)**
   * **Entrada (`mqtt in`):** Escuta o tópico `v3/projeto-iot/devices/+/up` no broker `mqtt.janks.dev.br`.
   * **Decodificação (`base64`):** Converte `msg.payload.uplink_message.frm_payload` de Base64 para string ASCII no formato `id,lat,lon,bat,flag`.
   * **Fragmentação e Reagrupamento (`split` + `join`):** Divide a string por vírgula (`,`) e reagrupa as 5 partes em um array (`msg.payload.uplink_message.frm_payload[0..4]`).
   * **Mapeamento (`change`):** Inicializa `msg.queryParameters` como objeto JSON vazio (`{}`) e copia os 5 índices para `.id_cliente`, `.lat`, `.lon`, `.bat` e `.flag`.
   * **Persistência (`postgresql`):** Executa o `INSERT` na tabela `foundfriend_member_pos`.

2. **Descida de Posições (PostgreSQL → Downlink LoRa)**
   * **Disparo periódico (`inject`):** Aciona a consulta de posições recentes em intervalo regular.
   * **Consulta (`postgresql`):** Busca a última posição válida de cada aparelho cadastrado.
   * **Codificação (`function` + `change`):** Converte `(lat, lon)` em deslocamento em metros `(Y, X)` relativo ao canto noroeste do evento (`LAT_NORTE`, `LON_OESTE`), empacota **3 bytes por pessoa** em hexadecimal (`YYXXAA`, ou `FFFF00` quando sem GPS) e publica o downlink via `mqtt out`.

3. **Gestão de Balcão e Configuração (`Node-RED Dashboard /ui`)**
   * Publica a configuração de grupos no tópico `/evento/grupo/<id>` (JSON com dono e membros).
   * Publica o bitmap monocromático do mapa (`288x104` pixels, `3744` bytes codificados em Base64) no tópico `evento/mapa`.

---

## Pré-requisitos e Paleta de Nós

* **Node.js** (v18+) e **Node-RED** (v3+)
* **PostgreSQL** acessível pelo servidor Node-RED
* Nós adicionais instalados via *Gerenciar Paleta* (`Manage palette`):
  * Nó de integração PostgreSQL (ex.: `node-red-contrib-postgresql` ou `@digitaloak/node-red-contrib-postgresql`)
  * `node-red-dashboard` (para a interface `/ui` do balcão)

---

## Configuração do Banco de Dados (PostgreSQL)

Crie a tabela `foundfriend_member_pos` com a estrutura abaixo antes de iniciar o fluxo:

```sql
CREATE TABLE foundfriend_member_pos (
    id_cliente  int4 NOT NULL,
    lat         float8,
    lon         float8,
    flag        int2 CHECK (flag IN (0, 1, 2)),
    bat         int2,
    saved_at    timestamp(6) NOT NULL DEFAULT now(),
    PRIMARY KEY (id_cliente, saved_at)
);
