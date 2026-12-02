# Servidor admin

Painel web de administração do **FoundFriend**. Serve para gerenciar os **grupos**, seus **membros** e os **clientes** cadastrados, direto no banco PostgreSQL do projeto.

É um servidor pequeno, em um único arquivo ([admin.js](admin.js)), feito com [Express](https://expressjs.com/) e [node-postgres](https://node-postgres.com/). As páginas são HTML simples montado no próprio servidor: não há front-end separado nem build.

---

## Sumário

- [Como rodar](#como-rodar)
- [Configuração](#configuração)
- [Como funciona](#como-funciona)
- [Banco de dados](#banco-de-dados)
- [Páginas e rotas](#páginas-e-rotas)
- [Regras de negócio](#regras-de-negócio)
- [Limitações conhecidas](#limitações-conhecidas)

---

## Como rodar

**Pré-requisitos:** Node.js **20.6 ou mais novo** (por causa do `--env-file`) e acesso ao banco PostgreSQL.

```bash
cd servers/admin
cp .env.example .env   # preencha com os dados do banco (veja abaixo)
npm install
npm start
```

Quando aparecer `Admin em http://localhost:3000`, abra esse endereço no navegador.

Para parar o servidor, use `Ctrl + C` no terminal.

---

## Configuração

O servidor lê a conexão com o banco das variáveis de ambiente padrão do PostgreSQL, definidas no arquivo `.env`:

| Variável     | Descrição                    | Exemplo           |
|--------------|------------------------------|-------------------|
| `PGHOST`     | Endereço do servidor do banco | `meu-banco.com`  |
| `PGPORT`     | Porta                         | `5432`           |
| `PGUSER`     | Usuário                       | `iot`            |
| `PGPASSWORD` | Senha                         | —                |
| `PGDATABASE` | Nome do banco                 | `projeto`        |

> O `.env` **não vai para o git** (está no `.gitignore`). Use o [.env.example](.env.example) como modelo.

Outros detalhes:

- **Porta do painel:** fixa em `3000` (última linha do `admin.js`).
- **SSL:** a conexão usa SSL, mas aceita certificados não verificados (`rejectUnauthorized: false`).

---

## Como funciona

```mermaid
flowchart LR
    U[Navegador] -- "GET: abre páginas" --> S[admin.js<br/>Express :3000]
    U -- "POST: envia formulários" --> S
    S -- "SQL (pg Pool)" --> DB[(PostgreSQL)]
    S -- "HTML pronto / redirect" --> U
```

1. O navegador pede uma página (`GET`). O servidor consulta o banco e devolve o HTML já montado.
2. Ações (criar, editar, excluir) são formulários que fazem `POST`. O servidor executa o SQL e **redireciona** de volta para a página do grupo (ou para a inicial).
3. Todas as consultas usam parâmetros (`$1`, `$2`...), o que protege contra SQL injection.
4. Textos que vêm do banco (nomes, e-mails...) passam pela função `esc()` antes de ir para a página, para que um nome como `<script>` não vire código.

---

## Banco de dados

O painel usa três tabelas (o esquema completo está no [README principal](../../README.md#banco-de-dados)):

```mermaid
erDiagram
    clientes ||--o{ foundfriend_groups : "é dono de"
    clientes ||--o{ foundfriend_group_members : "participa de"
    foundfriend_groups ||--o{ foundfriend_group_members : "tem"

    clientes {
        int id PK
        text nome
        text cpf UK "só dígitos"
        text rfid UK
        text email
        text celular
    }
    foundfriend_groups {
        char6 code PK "ex: A1B2C3"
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

- **`clientes`**: pessoas cadastradas, compartilhada com o resto do sistema. O CPF é salvo **só com números** e é único.
- **`foundfriend_groups`**: os grupos. Cada um tem um código curto e um dono.
- **`foundfriend_group_members`**: quem está em cada grupo (relação muitos-para-muitos).
  - Tem `ON DELETE CASCADE` a partir do grupo: excluir um grupo remove os membros dele.
  - A chave primária `(group_code, cliente_id)` impede que a mesma pessoa entre duas vezes no mesmo grupo.

> Grupos também são criados fora do painel (pelo bot). O painel segue as mesmas regras, para os dados ficarem consistentes.

---

## Páginas e rotas

### Páginas (`GET`)

| Rota | O que mostra |
|------|--------------|
| `/` | Página inicial: busca por código, formulários de **novo grupo** e **novo cliente**, e a tabela com todos os grupos (código, nome, dono e número de membros). |
| `/grupo?code=XXXXXX` | Detalhes de um grupo: editar o nome, lista de membros (com o dono marcado), adicionar/remover membros e excluir o grupo. O código é aceito em minúsculas e com espaços. |
| `/cliente?id=N&code=XXXXXX` | Formulário para editar os dados de um cliente. O `code` serve só para o botão "Voltar" levar de volta ao grupo. |

### Ações (`POST`)

| Rota | Campos | O que faz | Depois vai para |
|------|--------|-----------|-----------------|
| `/criar` | `nome`, `cpf` | Cria um grupo com código aleatório. O dono é o cliente com aquele CPF, e ele também entra como membro. | Página do novo grupo |
| `/editar` | `code`, `nome` | Renomeia o grupo. | Página do grupo |
| `/excluir` | `code` | Exclui o grupo e todos os seus membros. | Página inicial |
| `/adicionar-membro` | `code`, `cpf` | Adiciona ao grupo o cliente com aquele CPF. | Página do grupo |
| `/remover-membro` | `code`, `cliente_id` | Remove o cliente do grupo. | Página do grupo |
| `/criar-cliente` | `nome`, `cpf`, `email`, `celular` | Cadastra um novo cliente. | Mensagem de confirmação |
| `/editar-cliente` | `id`, `code`, `nome`, `cpf`, `email`, `celular` | Atualiza os dados do cliente. | Página do grupo |

---

## Regras de negócio

- **CPF:** em todo lugar, o painel remove pontos, traços e espaços antes de usar. `123.456.789-00` e `12345678900` são o mesmo CPF.
- **Código do grupo:** gerado automaticamente com 6 caracteres (letras A–F e números), a partir de um hash aleatório.
- **Dono:**
  - Precisa ser um cliente já cadastrado. Se o CPF não existir, o grupo não é criado.
  - Entra automaticamente como membro do grupo.
  - Aparece sempre na lista de membros, marcado como **(dono)**, e não tem botão de remover.
  - É contado uma única vez no total de membros da página inicial.
- **Clientes:** não é possível cadastrar dois clientes com o mesmo CPF.
- **Adicionar membro:** se o CPF não existir ou a pessoa já estiver no grupo, nada acontece (sem mensagem de erro).

---

## Limitações conhecidas

Pontos a considerar antes de usar o painel fora do computador local:

| Limitação | Impacto |
|-----------|---------|
| **Sem login** | Qualquer pessoa que acesse a porta 3000 consegue ver e alterar todos os dados. Use só em rede local/confiável, ou coloque autenticação na frente. |
| **Sem confirmação ao excluir** | O botão "Excluir grupo" apaga na hora, sem perguntar. |
| **Erros silenciosos** | Adicionar um membro com CPF inexistente não mostra aviso. |
| **Parâmetros faltando derrubam a página** | Abrir `/grupo` sem `code`, ou `/cliente` com um `id` inexistente, gera erro 500 em vez de uma mensagem amigável. |
| **`code` da URL não é escapado em `/cliente`** | O valor de `code` vai direto para o HTML. Um link malicioso poderia injetar código na página. |
| **Editar cliente com CPF de outro cliente** | O banco bloqueia (CPF é único), mas o painel não trata o erro e mostra uma página de erro 500 em vez de uma mensagem. |
| **Porta fixa** | A porta 3000 está no código. Para mudar, edite a última linha do `admin.js`. |
