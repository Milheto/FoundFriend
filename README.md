# FoundFriends 📍

Localizador de amigos para festivais. Cada pessoa usa um aparelho (ESP32 + LoRa + GPS + e-paper) que mostra **a distância e a direção dos amigos do grupo**, sem depender de internet ou sinal de celular.

Este README mostra **como as partes se conectam**. Os detalhes de cada parte estão no README da pasta dela.

---

## Componentes

| Pasta | O que é | Tecnologia | Onde roda | Detalhes |
|---|---|---|---|---|
| [`n8n/`](n8n/) | Bot do WhatsApp: cadastro, grupos e vínculo no balcão | n8n Cloud | Nuvem | [README_n8n.md](n8n/README_n8n.md) |
| [`servers/api_conversor_qrcode/`](servers/api_conversor_qrcode/) | Converte o mapa e lê QR codes das fotos | Python + FastAPI | Computador do balcão, via túnel Cloudflare | [README](servers/api_conversor_qrcode/README.md) |
| [`servers/admin/`](servers/admin/) | Site externo para consultar e editar grupos e clientes | Node.js + Express | Computador do balcão | [README](servers/admin/README.md) |
| [`node-red/`](node-red/) | Ponte LoRa ↔ banco: grava as posições e devolve as dos amigos | Node-RED | Servidor | [README](node-red/README.md) |
| [`firmware/`](firmware/) | Aparelho: telas, GPS, bússola, LoRa e MQTT | ESP32-S3 (C++) | Aparelho | [README](firmware/README.md) |

Serviços compartilhados por todos:

- **PostgreSQL** em `postgresql.janks.dev.br`
- **Broker MQTT** em `mqtt.janks.dev.br`
- **Rede LoRaWAN**, que entrega os pacotes no broker MQTT em `v3/projeto-iot/devices/...`

---

## Como tudo se conecta

```mermaid
flowchart LR
    WA[📱 WhatsApp<br/>cliente e atendente] <-->|Cloud API| N8N[n8n<br/>Usuario + Admin]
    N8N -->|POST /ler-qrcode<br/>POST /atualizar-mapa| API[API Python]
    N8N <-->|SQL| PG[(PostgreSQL)]
    SITE[Site admin] <-->|SQL| PG

    API -->|evento/mapa| MQ{{Broker MQTT}}
    N8N -->|/fg/&lt;id&gt;<br/>JSON do grupo| MQ
    MQ -->|mapa e grupo<br/>via Wi-Fi| ESP[📟 Aparelho]

    ESP -->|LoRa uplink| LW[Rede LoRaWAN]
    LW -->|.../up| MQ
    MQ -->|.../up| NR[Node-RED]
    NR -->|INSERT / SELECT| PG
    NR -->|.../down/replace| MQ
    MQ -->|downlink| LW
    LW -->|LoRa downlink| ESP
```

### Passo a passo

1. **Cadastro:**
   - O cliente fala com o bot (n8n **Usuario**), informa o CPF e cria um grupo ou entra em um.
   - O n8n grava em `clientes`, `foundfriend_groups` e `foundfriend_group_members`.
   - O cliente recebe um QR code com `<id_cliente>|<código_do_grupo>`.
2. **Vínculo no balcão:**
   - O aparelho mostra na tela um QR com `fg/<ID do aparelho>`.
   - O atendente (n8n **Admin**) fotografa o QR do cliente e depois o do aparelho. A **API Python** lê os dois.
   - O n8n monta o JSON do grupo no Postgres e publica no tópico `/fg/<ID do aparelho>`. O aparelho, que assina `/fg/+`, recebe e salva.
3. **Mapa:**
   - O atendente manda a foto do mapa pelo WhatsApp.
   - O n8n repassa a foto para a **API Python**, que converte em bitmap 288×104 e publica em `evento/mapa` com `retain`.
4. **No evento:**
   - O aparelho envia `id,lat,lon,bateria,alerta` por LoRa.
   - O **Node-RED** recebe o uplink e grava em `foundfriend_member_pos`.
   - A cada 10 s, o Node-RED busca a última posição dos colegas de grupo de cada aparelho e manda tudo de volta por downlink.
5. **Consulta:** o **site admin** lê e edita grupos e clientes direto no Postgres.

---

## Contratos entre as partes

### Tópicos MQTT

| Tópico | Publica | Assina | Conteúdo |
|---|---|---|---|
| `/fg/<ID do aparelho>` | n8n Admin | Aparelho (`/fg/+`) | `{"grupo","nome_grupo","dono":{id,nome},"membros":[{id,nome}]}` |
| `evento/mapa` (retain) | API Python | Aparelho | Bitmap 288×104, 1 bit por pixel (3744 bytes), em base64 |
| `v3/projeto-iot/devices/+/up` | Rede LoRaWAN | Node-RED | `frm_payload` em base64 com `id,lat,lon,bat,flag` |
| `v3/projeto-iot/devices/<placa>/down/replace` | Node-RED | Rede LoRaWAN | `frm_payload` com 3 bytes por pessoa (`Y`, `X`, `alerta`) |

### Rotas HTTP

| Rota | Servidor | Quem chama |
|---|---|---|
| `POST /ler-qrcode` | API Python | n8n Admin (QR do cliente e QR do aparelho) |
| `POST /atualizar-mapa` | API Python | n8n Admin (foto do mapa) |
| Páginas `/`, `/grupo`, `/cliente`... | Site admin | Navegador do atendente |

### Tabelas do PostgreSQL

| Tabela | Escreve | Lê |
|---|---|---|
| `clientes` | n8n Usuario, site admin | n8n, site admin |
| `foundfriend_groups` | n8n Usuario, site admin | n8n, site admin |
| `foundfriend_group_members` | n8n Usuario, site admin | n8n, site admin, Node-RED |
| `foundfriend_member_pos` | Node-RED (uplink) | Node-RED (downlink) |
| `placa_cliente` | *ninguém, por enquanto* | Node-RED (downlink) |

O estado das conversas do bot fica nas data tables do n8n (`conversas` e `modos_conversa`), fora do Postgres.

### Códigos QR

| QR | Conteúdo | Gerado por | Lido por |
|---|---|---|---|
| Do cliente | `<id_cliente>\|<código_do_grupo>` | n8n Usuario (api.qrserver.com) | API Python, a pedido do n8n Admin |
| Do aparelho | `fg/<ID do aparelho>` | Tela de início do firmware | API Python, a pedido do n8n Admin |

---

## Pendências de integração

Encontrei estes pontos ao cruzar os arquivos. O caminho **cadastro → vínculo → mapa** está fechado. O caminho **posição → amigos** ainda não fecha de ponta a ponta.

1. **Identificador no uplink:** o aparelho envia `MEU_ID`, que é uma constante (`1`) no `main.cpp`, e o Node-RED grava esse valor como `id_cliente`. Todos os aparelhos aparecem como o cliente 1. O aparelho precisaria enviar o `id` do cliente que recebeu no vínculo.
2. **Codificação do downlink:** a `function 2` do Node-RED tenta escrever `lat × 1.000.000` em 1 byte (`writeUInt8`). Isso dá erro para qualquer coordenada real. O firmware espera deslocamento em metros (`Y`, `X`) a partir de `LAT_NORTE`/`LON_OESTE`, como o README do Node-RED descreve.
3. **Destino do downlink:**
   - O tópico usa a variável `placa`, que não existe na mensagem.
   - O SELECT traz os amigos de todos os aparelhos em uma mensagem só.
   - É preciso separar uma mensagem por `id_placa`.
4. **Tabela `placa_cliente`:** o Node-RED lê essa tabela, mas nenhum componente grava nela. O vínculo no n8n só publica no MQTT. O nó de vínculo do Admin poderia fazer esse `INSERT`.
5. **Ordem das pessoas no downlink:** o firmware lê os blocos por posição (1º bloco = id 1, 2º = id 2...). Já a lista de amigos usa os `id` reais do banco (ex.: 68, 70), então os dois não se casam.

---

## Como rodar

Cada pasta explica como subir a sua parte. A ordem sugerida:

1. Postgres e broker MQTT já disponíveis
2. [API Python](servers/api_conversor_qrcode/README.md) + túnel Cloudflare
3. [n8n](n8n/README_n8n.md): importe Admin e Usuario e ajuste a URL do túnel
4. [Node-RED](node-red/README.md): importe `flows.json` e configure as credenciais
5. [Firmware](firmware/README.md): grave no ESP32
6. [Site admin](servers/admin/README.md), se precisar consultar ou editar dados

**Credenciais:** nenhuma senha deve ir para o repositório. Use o `.env` (já no `.gitignore`) e o cofre de credenciais do n8n e do Node-RED.

---

## Equipe

| Pessoa | Parte |
|---|---|
| Maria | Telas do e-paper, PCB e montagem |
| Leo | Firmware de configuração, localização e dashboard |
| João | LoRa, estação base e caixa 3D |
| Thales | Bot do WhatsApp (n8n), site admin e documentação |
