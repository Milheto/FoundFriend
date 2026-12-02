# FoundFriends 📍

> Localizador de amigos para festivais e eventos: cada pessoa recebe um pequeno aparelho (ESP32 + LoRa + GPS + e-paper) que mostra **a distância e a direção dos amigos do seu grupo**, mesmo sem internet ou sinal de celular.

---

## Sumário
1. [Ideia geral](#ideia-geral)
2. [Arquitetura](#arquitetura)
3. [Hardware do aparelho](#hardware-do-aparelho)
4. [Como funciona, passo a passo](#como-funciona-passo-a-passo)
5. [Equipe e cronograma de metas](#equipe-e-cronograma-de-metas)
6. [Trajetória do desenvolvimento](#trajetória-do-desenvolvimento)
7. [Banco de dados](#banco-de-dados)
8. [Estrutura do repositório](#estrutura-do-repositório)
9. [Como rodar](#como-rodar)
10. [Segurança e privacidade](#segurança-e-privacidade)
11. [Aprendizados](#aprendizados)

---

## Ideia geral

Em festivais grandes, é comum se perder dos amigos: o celular fica sem sinal, sem bateria ou simplesmente não dá para ouvir uma ligação. O **FoundFriends** resolve isso com um aparelho próprio, que se comunica por **LoRa** (rádio de longo alcance que não depende de internet).

- Antes do evento, a pessoa faz o **pré-cadastro pelo WhatsApp** e monta o seu grupo de amigos.
- No balcão do evento, o atendente **vincula um aparelho** a ela.
- Dentro do evento, cada aparelho transmite a própria posição e mostra, na tela de e-paper, **onde estão os amigos do grupo** (lista, bússola ou mapa).
- Uma **estação base** no balcão escuta as posições e alimenta um **dashboard ao vivo**.

> 📎 *[TODO: adicionar foto/ilustração do aparelho, das telas do e-paper e do dashboard em [`docs/img/`](docs/img/)]*

---

## Arquitetura

```mermaid
flowchart LR
    subgraph Antes do evento
        U[📱 Usuário no WhatsApp] -->|mensagens| META[WhatsApp Cloud API - Meta]
        META -->|webhook| N8N[n8n - bot Usuario/Admin]
        N8N <--> DT[(Data tables do n8n<br/>estado da conversa)]
        N8N <--> PG[(PostgreSQL<br/>clientes, grupos, membros)]
    end

    subgraph Balcão
        ADM[👤 Atendente/Admin no WhatsApp] --> META
        N8N -->|MQTT: dados do usuário| AP[📟 Aparelho]
        SITE[🖥️ Site externo - CRUD] <--> PG
    end

    subgraph Dentro do evento
        AP <-->|LoRa| AP2[📟 Aparelhos dos amigos]
        AP -->|LoRa| BASE[📡 Estação base]
        BASE -->|MQTT| DASH[📊 Dashboard ao vivo]
    end
```

| Componente | Onde fica no repositório |
|---|---|
| Bot do WhatsApp (Usuario e Admin) | [`n8n/`](n8n/) |
| Integração local inicial com a Meta | [`node-red/`](node-red/) |
| Site externo (CRUD de grupos e clientes) | [`servers/admin/`](servers/admin/) |
| Firmware do aparelho e da estação base | [`firmware/`](firmware/) |
| Dashboard ao vivo | [`servers/`](servers/) *(TODO)* |

---

## Hardware do aparelho

| Componente | Função |
|---|---|
| **ESP32** | Microcontrolador principal (Wi-Fi para configuração, cálculo de distância e direção) |
| **Módulo LoRa** | Troca de posições entre os aparelhos e com a estação base |
| **GPS** | Posição do usuário |
| **Tela e-paper** (GxEPD2) | Interface de baixo consumo: início, grupo, bússola, mapa e alertas |
| **Joystick** | Navegação entre as telas |
| **Regulador de tensão** | Alimentação estável dos módulos |
| **Bateria + carregador** | Autonomia durante o evento |
| **Caixa impressa em 3D** | Proteção da PCB, da tela e da bateria |

---

## Como funciona, passo a passo

1. **Pré-cadastro (WhatsApp):** a pessoa conversa com o bot, informa o CPF e cria um grupo ou entra no grupo de um amigo pelo código de 6 caracteres. Ao criar ou entrar num grupo, ela recebe um **QR code** de acesso.
2. **Balcão:**
   - O atendente, em **modo admin** no WhatsApp, envia a foto do QR code do cliente e depois a do QR code da pulseira/aparelho.
   - O sistema vincula os dois e publica via **MQTT**, no tópico do aparelho, os dados do grupo: nome, dono e membros.
   - O aparelho mostra a saudação ("Olá, Ana") e desliga o Wi-Fi.
   - O **site externo** permite ao atendente consultar e editar grupos e usuários.
3. **Dentro do evento:**
   - Cada aparelho transmite a própria posição por LoRa.
   - Cada um escuta os amigos do grupo e calcula distância e direção no próprio ESP32.
   - O e-paper mostra a lista, a bússola ou o mapa.
4. **Dashboard:** a estação base LoRa fica no balcão, escuta as posições e publica no MQTT. O dashboard mostra tudo ao vivo.

---

## Equipe e cronograma de metas

### Maria: aparelho (telas e hardware)
- **Meta 1:** Telas de Bússola e Mapa do festival, com navegação por joystick
- **Meta 2:** Protótipo do e-paper ligado ao ESP32 (GxEPD2), com as telas de Início (código de vínculo) e Grupo usando dados fixos + lista de componentes
- **Meta 3:** Integração das telas com os dados reais recebidos via LoRa (distância e direção dos amigos) + layout + esquemático da PCB (ESP32, LoRa, GPS, joystick, e-paper, regulador, carregador e bateria)
- **Meta 4:** Telas de Reunir, Chegando e Alertas
- **Meta 5:** Integração final + montagem da PCB com bateria na caixa impressa

### Leo: firmware de configuração, localização e dashboard
- **Meta 1:** ESP32 em modo Wi-Fi AP com a página de configuração (Site do ESP)
- **Meta 2:** Salvamento e carregamento das configurações na memória do ESP: ID do aparelho, ID e chave do grupo, nome curto, ponto de encontro e intervalo de envio
- **Meta 3:** Dashboard v1 no Site externo com o mapa e a posição de cada aparelho, recebidas pela estação base + Dashboard v2 com grupos, quantidade de pessoas, posições e distância entre elas
- **Meta 4:** Localização fina: filtro de ruído do GPS, cálculo local de distância e direção, flags de "reunir" e "chegando" + economia de bateria (deep sleep e desligamento do GPS)
- **Meta 5:** Integração final + dashboard ao vivo para a apresentação

### Thales: pré-cadastro, WhatsApp, site externo e documentação
- **Meta 1:** Meta respondendo no WhatsApp e integração no Node-RED local
- **Meta 2:** Bot de pré-cadastro no WhatsApp: nome, telefone e criação ou entrada em grupo por código de convite
- **Meta 3:** Tela do atendente no Site externo: buscar pré-cadastro, completar o cadastro, vincular e desvincular aparelho pelo código da tela
- **Meta 4:** Refino do site externo e da integração com a Meta + integração com a estação base
- **Meta 5:** Integração final + documentação do GitHub

### João: comunicação LoRa, estação base e caixa
- **Meta 1:** Protótipo com GPS lendo a posição + duas placas trocando mensagens por LoRa ponto a ponto
- **Meta 2:** Envio periódico da posição pelo LoRa com payload compacto (ID do grupo, ID do membro, nome curto, posição, bateria e flags)
- **Meta 3:** Estação base: ESP com LoRa ligado ao notebook, enviando a configuração de vínculo para um aparelho específico + medição de consumo para dimensionar a bateria
- **Meta 4:** Repassar as posições ao servidor + filtro por grupo + modelagem 3D da caixa com as medidas da PCB, da tela e da bateria
- **Meta 5:** Integração final + teste de campo de alcance, precisão e autonomia com os 2 aparelhos

---

## Trajetória do desenvolvimento

### Pré-cadastro e bot do WhatsApp (Thales)

**1. De Node-RED para n8n**
O plano inicial era usar o Node-RED local. Como o webhook da Meta exige uma **URL pública com HTTPS**, rodar localmente exigiria túneis (ngrok/cloudflared) e o computador ligado o tempo todo. A solução foi migrar para o **n8n Cloud**, que já fornece HTTPS e mantém o bot no ar. Os fluxos da fase Node-RED estão em [`node-red/`](node-red/).

**2. Primeiro protótipo no chat de teste do n8n**
O bot foi construído primeiro no chat de teste do próprio n8n, sem depender da Meta. Isso permitiu desenhar a lógica antes de lidar com tokens e webhooks.

**3. Máquina de estados**
O ponto central do bot é que **a mesma mensagem significa coisas diferentes dependendo do momento da conversa** (um "2" pode ser a opção do menu ou o nome de um grupo). Por isso, cada usuário tem um `estado` guardado numa data table:

| estado | o bot está esperando |
|---|---|
| `aguardando_cpf` | o CPF (usuário novo) |
| `menu` | uma opção de 1 a 4 |
| `espera_criar_nome` | o nome do grupo a criar |
| `espera_entrar_codigo` | o código do grupo para entrar |
| `espera_sair_codigo` | o código do grupo para sair |

O fluxo usa **dois Switches**: o primeiro decide pelo `estado` *como interpretar* a mensagem, e o segundo (só no estado `menu`) decide *qual opção* foi escolhida. Todos os Switches têm **fallback**, para o usuário sempre receber uma resposta.

**4. Integração com o PostgreSQL**
- O cadastro usa `INSERT ... ON CONFLICT (cpf) DO UPDATE ... RETURNING id`: o mesmo CPF nunca gera um cliente duplicado, e o `id` volta para o fluxo.
- O código do grupo é gerado no próprio banco: `upper(substr(md5(random()::text), 1, 6))`.
- Toda consulta usa **parâmetros (`$1`, `$2`)**, nunca concatenação de texto, para evitar **SQL injection**.
- A listagem de grupos usa `string_agg` para montar a lista inteira numa única mensagem.
- A regra "se o dono sai, o grupo é excluído" é feita com `ON DELETE CASCADE`.

**5. Funcionalidades do bot**
- Cadastro por CPF (validação de formato)
- Criar grupo → recebe o código e o **QR code** de acesso (`id_cliente|código_grupo`)
- Entrar em grupo → recebe o QR code
- Ver meus grupos (👑 marca os grupos em que a pessoa é dona)
- Sair de grupo (se for o dono, o grupo é excluído para todos)

**6. Migração para o WhatsApp Cloud API**
- Registro do número (`/register`) e inscrição do app na conta (`/subscribed_apps`)
- Token de acesso **permanente** (usuário do sistema), porque o token de teste expira em 24h
- Filtro para ignorar os avisos de status (enviada/entregue/lida), que também disparam o webhook
- Normalização da mensagem num nó Set, para reaproveitar toda a lógica construída no chat de teste
- QR code enviado como **imagem com legenda** (o WhatsApp não renderiza markdown de imagem)

**7. Modo admin (balcão)**
- O workflow **Usuario** verifica, numa segunda data table (`modos_conversa`), se o número é de um admin. Se for, chama o workflow **Admin** como subfluxo.
- Menu do admin: **atualizar o mapa do evento** (envio de foto) e **vincular usuário** (foto do QR do cliente + foto do QR da pulseira → consulta do grupo no banco → **publicação via MQTT** no tópico do aparelho).

**8. Site externo**
- Primeiro tentamos montar o CRUD com webhooks do próprio n8n. Por causa do limite de execuções e do isolamento de HTML do n8n Cloud, optamos por um **servidor Node.js + Express** simples, com **HTML puro (sem CSS e sem JavaScript no navegador)**.
- Funcionalidades: listar grupos, buscar por código, criar, renomear e excluir grupos, adicionar e remover membros pelo CPF, editar dados do usuário.
- A conexão com o Postgres exige **SSL**.
- Documentação completa (rotas, regras e limitações) em [`servers/admin/README.md`](servers/admin/README.md).

**9. Migração de conta do n8n**
Ao fim da assinatura, os workflows foram exportados pelo backup do n8n Cloud (o backup **não inclui credenciais nem data tables**) e reimportados numa nova conta. Isso exigiu recriar as credenciais e as data tables e reselecionar os IDs em cada nó.

### Aparelho, LoRa, localização e dashboard
> *[TODO: Maria, Leo e João: descrever aqui a trajetória das suas partes (decisões, problemas encontrados e soluções)]*

---

## Banco de dados

### PostgreSQL (dados permanentes)

```mermaid
erDiagram
    clientes ||--o{ foundfriend_groups : "é dono de"
    clientes ||--o{ foundfriend_group_members : "participa de"
    foundfriend_groups ||--o{ foundfriend_group_members : "tem"

    clientes {
        int id PK
        text nome
        text cpf UK
        text rfid UK
        text link
        text email
        text celular
    }
    foundfriend_groups {
        char6 code PK
        text name
        timestamp created_at
        int owner_cliente_id FK "CASCADE"
    }
    foundfriend_group_members {
        char6 group_code PK, FK "CASCADE"
        int cliente_id PK, FK "CASCADE"
        timestamp joined_at
    }
```

- A estrutura de `clientes` é compartilhada com o restante do sistema e **não é alterada**. O bot só faz `INSERT` e `UPDATE` nela, nunca `DELETE`.
- `UNIQUE (rfid)` garante que uma pulseira não seja vinculada a duas pessoas.
- A chave primária `(group_code, cliente_id)` impede que a mesma pessoa entre duas vezes no mesmo grupo.

### Data tables do n8n (estado das conversas)

| tabela | colunas |
|---|---|
| `conversas` | `usuario`, `estado`, `nome`, `cpf`, `client_id` |
| `modos_conversa` | `sessionId`, `modo`, `estado`, `qr_usuario` |

---

## Estrutura do repositório

```
FoundFriend/
├── README.md               # este arquivo: visão geral do projeto
├── docs/
│   ├── arquitetura.md      # como os componentes se comunicam
│   └── img/                # fotos do aparelho, telas, dashboard e esquemáticos
├── firmware/               # código do ESP32
│   ├── aparelho/           # firmware principal (telas, GPS, LoRa, MQTT)
│   └── teste-mapa/         # teste do mapa no e-paper + imagens do mapa
├── n8n/
│   └── workflows/          # Usuario.json e Admin.json (exportados sem pinData)
├── node-red/
│   └── flows.json          # fluxos da fase inicial com Node-RED
└── servers/
    └── admin/              # site externo (Node + Express + HTML puro)
        ├── admin.js
        ├── package.json
        └── .env.example
```

> *[TODO: ajustar conforme as pastas dos firmwares, do dashboard e da modelagem 3D]*

Cada pasta tem um `README.md` próprio com os detalhes daquele componente.

---

## Como rodar

### Bot (n8n)
1. Crie as credenciais:
   - **Postgres** (SSL *Require*)
   - **WhatsApp API** (token permanente + ID da conta do WhatsApp Business)
   - **WhatsApp OAuth API** (App ID + App Secret)
   - **Header Auth** (`Authorization: Bearer <token>`)
   - **MQTT** (`mqtts`, porta 8883)
2. Crie as data tables `conversas` e `modos_conversa` (colunas acima) e cadastre os números de admin na `modos_conversa`.
3. Importe [`n8n/workflows/Admin.json`](n8n/workflows/) e depois [`n8n/workflows/Usuario.json`](n8n/workflows/).
4. Em cada nó com alerta, reselecione a credencial e a data table. No nó *Call 'Admin'*, selecione também o workflow Admin.
5. Publique o Admin e depois o Usuario (ao ativar, o webhook da Meta é registrado automaticamente).

### Site externo
Requer Node.js 20.6 ou mais novo.

```bash
cd servers/admin
cp .env.example .env     # preencha PGHOST, PGPORT, PGUSER, PGPASSWORD, PGDATABASE
npm install
npm start
```
Acesse `http://localhost:3000`.

### Firmware
> *[TODO: placa, bibliotecas e como gravar. Veja [`firmware/README.md`](firmware/README.md)]*

### Dashboard
> *[TODO]*

---

## Segurança e privacidade

- **Nenhuma senha ou token no repositório:** as credenciais do site ficam no `.env` (no `.gitignore`, com o modelo `.env.example` sem valores reais), as do bot ficam no cofre de credenciais do n8n, e o firmware vai para o repositório só com placeholders (`SENHA_WIFI`, `SENHA_MQTT`).
- **Workflows exportados sem `pinData`**, que pode conter nomes e telefones reais.
- **CPF e telefone são dados pessoais (LGPD):** os testes usam CPFs fictícios, e o QR code carrega só `id|código`, nunca o CPF.
- **SQL parametrizado** em todas as consultas, e nomes vindos do WhatsApp são escapados antes de aparecer no HTML do site.

---

## Aprendizados

- Desenhar o bot como **máquina de estados** desde o início evitou ambiguidades e facilitou cada nova funcionalidade.
- Prototipar no **chat de teste** antes de integrar com a Meta separou os problemas de lógica dos problemas de infraestrutura.
- Deixar as regras de integridade no **banco** (`UNIQUE`, `CASCADE`, chaves estrangeiras) simplificou muito os fluxos.
- Credenciais compartilhadas entre colegas geram problemas (execuções ocultas, tokens que expiram): cada fluxo deve depender só de credenciais controladas pelo responsável.

> *[TODO: aprendizados das outras partes do projeto]*
