# FoundFriends: fluxos do n8n

Este documento explica os dois workflows do n8n que formam o **bot de WhatsApp** do FoundFriends:

| workflow | papel |
|---|---|
| **Usuario** | Recebe **todas** as mensagens do WhatsApp. Faz o pré-cadastro e o gerenciamento de grupos dos clientes e, se a mensagem vier de um admin, repassa para o fluxo Admin |
| **Admin** | Subfluxo chamado pelo Usuario. Usado pelo atendente no balcão para **atualizar o mapa do evento** e **vincular a pulseira** de um cliente |

---

## Sumário
1. [Visão geral](#visão-geral)
2. [Conceito central: máquina de estados](#conceito-central-máquina-de-estados)
3. [Workflow Usuario](#workflow-usuario)
4. [Workflow Admin](#workflow-admin)
5. [Dados utilizados](#dados-utilizados)
6. [Credenciais e serviços externos](#credenciais-e-serviços-externos)
7. [Como importar e configurar](#como-importar-e-configurar)
8. [Limitações conhecidas e próximos passos](#limitações-conhecidas-e-próximos-passos)

---

## Visão geral

```mermaid
flowchart LR
    W[📱 WhatsApp] -->|webhook da Meta| T[WhatsApp Trigger]
    T --> F{É mensagem?}
    F -->|aviso de status| X[ignora]
    F -->|mensagem| N[Normaliza a mensagem]
    N --> M{Número é admin?}
    M -->|sim| A[[Workflow Admin]]
    M -->|não| U[Fluxo do cliente]
    U <--> PG[(PostgreSQL)]
    U <--> DT[(Data table conversas)]
    A <--> DT2[(Data table modos_conversa)]
    A --> S[Servidor externo<br/>mapa / leitura de QR]
    A --> Q[(MQTT → pulseira)]
```

---

## Conceito central: máquina de estados

Cada mensagem dispara uma **execução nova** do workflow, e o n8n não lembra da conversa anterior. Por isso, cada pessoa tem um **`estado`** guardado numa data table, que diz **o que o bot está esperando receber em seguida**.

A mesma mensagem pode significar coisas diferentes dependendo do estado. Um `2`, por exemplo, pode ser "quero entrar num grupo" (estado `menu`) ou o nome de um grupo (estado `espera_criar_nome`). Por isso, os dois fluxos usam o mesmo padrão:

1. **1º Switch, pelo estado**: decide *como interpretar* a mensagem.
2. **2º Switch, pela opção do menu**: só quando a pessoa está no menu, decide *qual opção* foi escolhida.

---

## Workflow Usuario

### 1. Entrada e roteamento

| nó | o que faz |
|---|---|
| **WhatsApp Trigger** | Recebe os eventos da Meta (`updates: messages`) |
| **If10** | Deixa passar só eventos que têm `messages`. Os avisos de status (enviada, entregue, lida), que também disparam o trigger, são descartados |
| **When chat message received** (Set) | Normaliza a mensagem em 5 campos (veja abaixo) |
| **Get row(s)** | Busca o número na data table `modos_conversa` |
| **If11** | Se `modo = admin`, chama o workflow Admin. Senão, segue o fluxo do cliente |
| **Call 'Admin'** | Executa o Admin passando `sessionId`, `chatInput`, `tipo` e `imageId` |
| **Pega usuario** | Busca a conversa do cliente na data table `conversas` |
| **If** | Existe conversa (`id`)? Se sim, vai para o **Switch** por estado. Se não, é usuário novo e vai para o **Insert row** |

O nó Set tem o nome `When chat message received` porque o bot foi prototipado no chat de teste do n8n. Mantendo o nome do trigger antigo, todas as expressões continuaram funcionando depois da migração para o WhatsApp. Os campos são:

| campo | origem | exemplo |
|---|---|---|
| `sessionId` | `messages[0].from` | `5521999999999` (telefone, usado como identificador) |
| `chatInput` | `messages[0].text.body` (vazio se não for texto) | `oi` |
| `nome` | `contacts[0].profile.name` | `Ana Souza` |
| `tipo` | `messages[0].type` | `text`, `image`... |
| `imageId` | `messages[0].image.id` (vazio se não for imagem) | `14592309...` |

### 2. Estados do cliente

```mermaid
stateDiagram-v2
    [*] --> aguardando_cpf: primeira mensagem
    aguardando_cpf --> aguardando_cpf: CPF inválido
    aguardando_cpf --> menu: CPF válido (cadastra no Postgres)
    menu --> espera_criar_nome: "1"
    menu --> espera_entrar_codigo: "2"
    menu --> menu: "3" (lista os grupos)
    menu --> espera_sair_codigo: "4"
    menu --> menu: outra coisa ("Não entendi")
    espera_criar_nome --> menu: cria o grupo + QR code
    espera_entrar_codigo --> menu: entra / código inválido / já é membro
    espera_sair_codigo --> menu: sai / exclui / código inválido / não é membro
```

### 3. Cadastro (estado `aguardando_cpf`)
1. **Insert row**: na primeira mensagem, cria a conversa com `estado = aguardando_cpf` e envia as boas-vindas pedindo o CPF (**Send message1**).
2. **If1**: remove tudo que não é dígito e confere se sobram **11 dígitos** (`^\d{11}$`). Se não, responde "CPF não parece válido" (**Send message13**) e o estado não muda.
3. **Cadastra Clientes** (Postgres):
   ```sql
   INSERT INTO clientes (nome, cpf, celular) VALUES ($1, $2, $3)
   ON CONFLICT (cpf) DO UPDATE SET cpf = EXCLUDED.cpf
   RETURNING id;
   ```
   O `ON CONFLICT` evita erro se o CPF já existir: nesse caso, devolve o `id` do cliente existente.
4. **Atualiza estado Ja pegou cpf**: grava `estado = menu`, o `cpf` e o `client_id` (o `id` do Postgres) e envia o menu (**Send message14**).

### 4. Menu (estado `menu`)
O **Switch1** compara o texto com `1`, `2`, `3` e `4`. Qualquer outra coisa sai pelo **fallback** e recebe "Não entendi sua resposta" + menu (**Send message17**).

| opção | o que acontece |
|---|---|
| **1 Criar grupo** | estado → `espera_criar_nome`, pergunta o nome |
| **2 Entrar em grupo** | estado → `espera_entrar_codigo`, pede o código |
| **3 Ver meus grupos** | consulta e responde na hora (o estado continua `menu`) |
| **4 Sair de grupo** | estado → `espera_sair_codigo`, pede o código |

### 5. Criar grupo (estado `espera_criar_nome`)
1. **Cria grupo**: insere em `foundfriend_groups` com um código de 6 caracteres gerado pelo banco (`upper(substr(md5(random()::text), 1, 6))`). A mensagem do usuário vira o nome do grupo.
2. **Adiciona Dono no Grupo**: o criador também entra em `foundfriend_group_members`.
3. **Criou grupo**: estado → `menu`.
4. **Send message6**: envia uma **imagem** do QR code de acesso (gerada pela API pública do qrserver) com o código do grupo e o menu na legenda.

O QR code contém o texto **`<id_do_cliente>|<código_do_grupo>`** (ex.: `68|F4966D`), e é ele que o atendente escaneia no balcão.

### 6. Entrar em grupo (estado `espera_entrar_codigo`)
1. **Entrar grupo**: estado → `menu`. Como todos os desfechos voltam ao menu, o estado é atualizado uma vez só, logo no início.
2. **If2**: normaliza (`trim` + maiúsculas) e valida o formato `^[A-Z0-9]{6}$`. Se for inválido, envia **Send message11**.
3. **Busca grupo**: uma única consulta responde se o grupo existe e se a pessoa já é membro (`EXISTS`).
4. **If3**: o grupo existe? Se não, envia **Send message9** ("não encontrei").
5. **If4**: já é membro? Se sim, envia **Send message7**. Se não, **Adiciona membro no grupo** e envia **Send message8**, com o QR code.

### 7. Ver meus grupos (opção 3)
**Lista grupo** devolve **uma única linha** com `total` e `lista`, montada pelo `string_agg` (um grupo por linha, 👑 nos grupos de que a pessoa é dona). Assim, sai uma mensagem só, em vez de uma por grupo. O **If9** decide entre "Seus grupos" (**Send message3**) e "Você ainda não faz parte de nenhum grupo" (**Send message4**).

### 8. Sair de grupo (estado `espera_sair_codigo`)
1. **Sair grupo**: estado → `menu`.
2. **If5**: valida o formato do código. Se for inválido, envia **Send message12**.
3. **Busca grupo sair**: descobre se o grupo existe, se a pessoa é dona (`eh_dono`) e se é membro (`eh_membro`).
4. **If6**: o grupo existe? Se não, envia **Send message9**.
5. **If7**: é dona? Se sim, **Exclui grupo** (`DELETE` em `foundfriend_groups`). O `ON DELETE CASCADE` remove todos os membros, e a resposta é **Send message10**. O "é dona?" é testado **antes** do "é membro?", para que um dono que não esteja na tabela de membros ainda consiga excluir o próprio grupo.
6. **If8**: é membro? Se sim, **Remove Membro** e envia **Send message15**. Se não, envia **Send message16**.

O `DELETE` do grupo tem a trava `AND owner_cliente_id = $2`: o banco só apaga se o dono realmente bater.

---

## Workflow Admin

Disparado pelo nó **Call 'Admin'** do Usuario. Tudo o que o Admin precisa chega pelo trigger **When Executed by Another Workflow** (`sessionId`, `chatInput`, `tipo` e `imageId`). Um subfluxo **não enxerga** os nós do fluxo que o chamou.

### 1. Estados do admin

```mermaid
stateDiagram-v2
    [*] --> menu_admin: primeiro acesso (estado vazio)
    menu_admin --> aguardando_mapa: "1"
    menu_admin --> aguardando_qr_usuario: "3"
    menu_admin --> menu_admin: outra coisa (mostra o menu)
    aguardando_mapa --> menu_admin: foto recebida e enviada
    aguardando_mapa --> aguardando_mapa: não é foto
    aguardando_qr_usuario --> aguardando_qr_pulseira: foto do QR do cliente
    aguardando_qr_pulseira --> menu_admin: foto do QR da pulseira → MQTT
```

| nó | o que faz |
|---|---|
| **Get row(s)** | Busca o admin na `modos_conversa` (estado e `qr_usuario`) |
| **Switch** | Roteia pelo estado: vazio, `menu_admin`, `aguardando_mapa`, `aguardando_qr_usuario` e `aguardando_qr_pulseira` |
| **Estado menu_admin** → **Send message2** | Primeiro acesso: grava `menu_admin` e mostra o painel |
| **Switch1** | Opções do painel: `1` mapa, `2` consultar e `3` vincular. Qualquer outra coisa sai pelo fallback e mostra o painel (**Send message5**) |

### 2. Atualizar o mapa do evento (opção 1)
1. **Upsert row(s)2**: estado → `aguardando_mapa`, e o bot pede a imagem (**Send message4**).
2. Quando chega a próxima mensagem, o **If** confere se `tipo = image`. Se não for, responde "Estou aguardando uma imagem" (**Send message**).
3. **Download media**: pede à Meta a URL temporária da imagem (pelo `imageId`).
4. **HTTP Request1**: baixa o arquivo, com o token no cabeçalho `Authorization`, e guarda no campo binário `data0`.
5. **HTTP Request**: envia a imagem (`multipart/form-data`, campo `imagem`) para o servidor externo, na rota `/atualizar-mapa`.
6. **Upsert row(s)3**: estado → `menu_admin`, e confirma (**Send message1**).

A URL temporária da Meta expira em minutos e só abre com o token. Por isso a imagem é **baixada e reenviada**, e não apenas repassada como link.

### 3. Vincular pulseira (opção 3)
1. **Upsert row(s)**: estado → `aguardando_qr_usuario`, e pede a foto do QR do cliente (**Send message6**).
2. **QR do cliente** (estado `aguardando_qr_usuario`):
   **If1** (é imagem?) → **Download media1** → **HTTP Request2** (baixa) → **HTTP Request4** (envia para `/ler-qrcode`, que devolve o texto do QR em `qr`) → **Upsert row(s)4**: guarda `qr_usuario = <id>|<código>` e estado → `aguardando_qr_pulseira`. Depois, pede o QR da pulseira (**Send message8**).
3. **QR da pulseira** (estado `aguardando_qr_pulseira`):
   **If2** (é imagem?) → **Download media2** → **HTTP Request3** → **HTTP Request5** (`/ler-qrcode`) → **If3** (o QR foi lido?) → **Execute a SQL query**.
4. **Execute a SQL query**: separa o `qr_usuario` guardado em `cliente_id` e `group_code` (`split_part`) e monta um JSON com o grupo, o dono e os demais membros:
   ```json
   {
     "grupo": "F4966D",
     "nome_grupo": "Thales e Amigos",
     "dono": { "id": 68, "nome": "Thales" },
     "membros": [ { "id": 70, "nome": "Ana" } ]
   }
   ```
5. **MQTT**: publica esse JSON no tópico **`/<código lido da pulseira>`**. A pulseira escuta o próprio tópico e recebe os dados do grupo.
6. **Upsert row(s)5**: limpa o `qr_usuario`, estado → `menu_admin`, e confirma com o nome do dono e do grupo (**Send message9**).

---

## Dados utilizados

### Data tables do n8n (estado das conversas)
| tabela | colunas | usada por |
|---|---|---|
| `conversas` | `usuario`, `estado`, `nome`, `cpf` (String), `client_id` (Number) | Usuario |
| `modos_conversa` | `sessionId`, `modo`, `estado`, `qr_usuario` (String) | Usuario (só leitura do `modo`) e Admin |

Para tornar um número **admin**, crie uma linha na `modos_conversa` com `sessionId` = o número no formato do WhatsApp (DDI + DDD + número, só dígitos) e `modo` = `admin`.

### PostgreSQL (dados permanentes)
| tabela | colunas principais |
|---|---|
| `clientes` | `id`, `nome`, `cpf` (UNIQUE), `celular`, `rfid` (UNIQUE) |
| `foundfriend_groups` | `code` (PK), `name`, `owner_cliente_id` (FK, CASCADE), `created_at` |
| `foundfriend_group_members` | `group_code` (FK, CASCADE), `cliente_id` (FK, CASCADE). PK composta |

Todas as consultas usam **parâmetros** (`$1`, `$2`, ...) passados em *Query Parameters* como lista (`{{ [ ... ] }}`), nunca concatenação de texto, para evitar **SQL injection**.

---

## Credenciais e serviços externos

| credencial (n8n) | usada em | configuração |
|---|---|---|
| **WhatsApp OAuth API** | WhatsApp Trigger | App ID e App Secret do app na Meta |
| **WhatsApp API** | envio de mensagens e Download media | token **permanente** (usuário do sistema) + ID da conta do WhatsApp Business |
| **Header Auth** | HTTP Request1/2/3 (download das imagens) | `Authorization: Bearer <token>` |
| **Postgres** | todos os nós Postgres | SSL *Require* + *Ignore SSL Issues* |
| **MQTT** | nó MQTT | protocolo `mqtts`, porta 8883 |

**Serviços externos:**
- **WhatsApp Cloud API (Meta)**: mensagens e mídia.
- **api.qrserver.com**: gera a imagem dos QR codes enviados aos clientes.
- **Servidor de imagens** (rotas `/atualizar-mapa` e `/ler-qrcode`): exposto por um túnel `trycloudflare.com`.

---

## Como importar e configurar

1. Crie as **credenciais** da tabela acima.
2. Crie as **data tables** `conversas` e `modos_conversa` e cadastre o(s) admin(s).
3. Importe **primeiro o Admin** e depois o **Usuario** (*⋯ → Import from File*).
4. Em cada nó com alerta ⚠️, reselecione:
   - a **credencial**;
   - a **data table** (os IDs mudam entre contas). Ao reselecionar, confira os valores mapeados, porque o n8n pode limpá-los;
   - no **Call 'Admin'**, o workflow **Admin**.
5. Atualize a URL do túnel nos nós **HTTP Request**, **HTTP Request4** e **HTTP Request5** do Admin, **mantendo as rotas** `/atualizar-mapa` e `/ler-qrcode` no final.
6. **Publique o Admin** e depois o **Usuario**. Ao ativar o Usuario, o webhook da Meta passa a apontar para esta instância.
7. Teste pelo celular: um número comum (fluxo do cliente) e um número admin.

Os nós **HTTP Request** e **HTTP Request1** do Usuario (desativados, ligados a um *Manual Trigger*) foram usados uma única vez para registrar o número (`/register`) e inscrever o app na conta do WhatsApp (`/subscribed_apps`). Eles não fazem parte do fluxo e podem ser removidos.

---

## Limitações conhecidas e próximos passos

| ponto | situação atual | sugestão |
|---|---|---|
| **Opção 2 do Admin ("Consultar informações")** | a saída do Switch1 não está ligada, então o admin não recebe resposta | implementar ou remover do menu |
| **Comando `/usuario`** | aparece no texto do painel, mas não existe regra que o trate | adicionar uma regra que troque o `modo` para `usuario` |
| **QR do cliente não validado** | qualquer QR lido é guardado em `qr_usuario`. Se o atendente fotografar a pulseira primeiro, a consulta quebra no passo seguinte | validar com `^\d+\|[A-Z0-9]{6}$` antes do **Upsert row(s)4** |
| **QR da pulseira não lido** | se o **If3** der falso, o admin não recebe resposta | ligar a saída falsa a uma mensagem de "não consegui ler" |
| **Mensagem errada no If1 do Admin** | quem está aguardando o QR do cliente e manda texto recebe "aguardando imagem do **mapa**" | ajustar o texto |
| **`rfid` não é gravado** | o vínculo é só publicado no MQTT, e a coluna `clientes.rfid` não é preenchida | adicionar `UPDATE clientes SET rfid = $1 WHERE id = $2` |
| **Switch por estado do Usuario sem fallback** | um estado inesperado não recebe resposta | ativar o fallback e voltar ao menu |
| **Túnel `trycloudflare`** | a URL muda a cada reinício do servidor | usar um túnel nomeado ou hospedar o servidor |
| **Negrito no painel do admin** | `**texto**` (markdown) aparece com os asteriscos no WhatsApp | usar `*texto*` |
| **Validação do CPF** | só confere 11 dígitos | opcional: validar os dígitos verificadores |
| **`pinData` no Usuario** | o arquivo exportado contém uma mensagem real fixada (nome e telefone) | limpar (`"pinData": {}`) antes de versionar |
