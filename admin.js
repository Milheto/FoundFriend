const express = require('express');
const { Pool } = require('pg');

const app = express();
const db = new Pool({ ssl: { rejectUnauthorized: false } }); // lê PGHOST, PGPORT, PGUSER, PGPASSWORD, PGDATABASE do .env
app.use(express.urlencoded({ extended: true })); // para ler os formulários

// evita que um nome como <script> vire código na página
const esc = (s) => String(s ?? '').replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');

// LISTAR TODOS OS GRUPOS
app.get('/', async (req, res) => {
  const { rows } = await db.query(`
    SELECT g.code, g.name, c.nome AS dono,
           (SELECT count(*) FROM foundfriend_group_members m WHERE m.group_code = g.code AND m.cliente_id <> g.owner_cliente_id) + 1 AS membros
    FROM foundfriend_groups g
    LEFT JOIN clientes c ON c.id = g.owner_cliente_id
    ORDER BY g.name`);

  let linhas = '';
  for (const g of rows) {
    linhas += `<tr>
      <td><a href="/grupo?code=${g.code}">${g.code}</a></td>
      <td>${esc(g.name)}</td>
      <td>${esc(g.dono)}</td>
      <td>${g.membros}</td>
    </tr>`;
  }

  res.send(`
    <h1>FoundFriends - Grupos</h1>

    <form action="/grupo">
      <input name="code" placeholder="Código do grupo"> <button>Buscar</button>
    </form>

    <h2>Novo grupo</h2>
    <form method="POST" action="/criar">
      Nome: <input name="nome"> CPF do dono: <input name="cpf"> <button>Criar</button>
    </form>

    <h2>Novo cliente</h2>
    <form method="POST" action="/criar-cliente">
      Nome: <input name="nome"> CPF: <input name="cpf"> E-mail: <input name="email"> Celular: <input name="celular"> <button>Criar</button>
    </form>

    <h2>Todos os grupos</h2>
    <table border="1" cellpadding="6">
      <tr><th>Código</th><th>Nome</th><th>Dono</th><th>Membros</th></tr>
      ${linhas}
    </table>`);
});

// VER UM GRUPO
app.get('/grupo', async (req, res) => {
  const code = req.query.code.trim().toUpperCase();
  const grupo = await db.query('SELECT * FROM foundfriend_groups WHERE code = $1', [code]);
  if (grupo.rows.length === 0) return res.send('Grupo não encontrado. <a href="/">Voltar</a>');
  const g = grupo.rows[0];

  // membros + o dono (mesmo que o dono não esteja na tabela de membros)
  const membros = await db.query(`
    SELECT c.id, c.nome, c.cpf FROM clientes c
    WHERE c.id = $2
       OR c.id IN (SELECT cliente_id FROM foundfriend_group_members WHERE group_code = $1)
    ORDER BY c.nome`, [code, g.owner_cliente_id]);

  let lista = '';
  for (const m of membros.rows) {
    const ehDono = m.id === g.owner_cliente_id;
    lista += `<li>
      ${esc(m.nome)} (CPF ${m.cpf}) ${ehDono ? '<b>(dono)</b>' : ''}
      <a href="/cliente?id=${m.id}&code=${g.code}">editar</a>
      ${ehDono ? '' : `<form method="POST" action="/remover-membro" style="display:inline">
        <input type="hidden" name="code" value="${g.code}">
        <input type="hidden" name="cliente_id" value="${m.id}">
        <button>Remover</button>
      </form>`}
    </li>`;
  }

  res.send(`
    <a href="/">← Voltar</a>
    <h1>Grupo ${g.code}</h1>

    <form method="POST" action="/editar">
      <input type="hidden" name="code" value="${g.code}">
      Nome: <input name="nome" value="${esc(g.name)}"> <button>Salvar</button>
    </form>

    <h2>Membros</h2>
    <ul>${lista}</ul>

    <form method="POST" action="/adicionar-membro">
      <input type="hidden" name="code" value="${g.code}">
      CPF: <input name="cpf"> <button>Adicionar membro</button>
    </form>
    <br>

    <form method="POST" action="/excluir">
      <input type="hidden" name="code" value="${g.code}">
      <button>Excluir grupo</button>
    </form>`);
});

// CRIAR GRUPO
app.post('/criar', async (req, res) => {
  const cpf = req.body.cpf.replace(/\D/g, '');
  const { rows } = await db.query(`
    INSERT INTO foundfriend_groups (code, name, owner_cliente_id)
    SELECT upper(substr(md5(random()::text), 1, 6)), $1, id FROM clientes WHERE cpf = $2
    RETURNING code, owner_cliente_id`, [req.body.nome, cpf]);
  if (rows.length === 0) return res.send('CPF do dono não encontrado. <a href="/">Voltar</a>');

  // o dono também entra como membro, igual ao bot
  await db.query('INSERT INTO foundfriend_group_members (group_code, cliente_id) VALUES ($1, $2)',
    [rows[0].code, rows[0].owner_cliente_id]);
  res.redirect('/grupo?code=' + rows[0].code);
});

// EDITAR GRUPO
app.post('/editar', async (req, res) => {
  await db.query('UPDATE foundfriend_groups SET name = $1 WHERE code = $2', [req.body.nome, req.body.code]);
  res.redirect('/grupo?code=' + req.body.code);
});

// EXCLUIR GRUPO (o cascade remove os membros)
app.post('/excluir', async (req, res) => {
  await db.query('DELETE FROM foundfriend_groups WHERE code = $1', [req.body.code]);
  res.redirect('/');
});

// ADICIONAR MEMBRO (pelo CPF)
app.post('/adicionar-membro', async (req, res) => {
  const cpf = req.body.cpf.replace(/\D/g, '');
  await db.query(`
    INSERT INTO foundfriend_group_members (group_code, cliente_id)
    SELECT $1, id FROM clientes WHERE cpf = $2
    ON CONFLICT DO NOTHING`, [req.body.code, cpf]);
  res.redirect('/grupo?code=' + req.body.code);
});

// REMOVER MEMBRO
app.post('/remover-membro', async (req, res) => {
  await db.query('DELETE FROM foundfriend_group_members WHERE group_code = $1 AND cliente_id = $2',
    [req.body.code, req.body.cliente_id]);
  res.redirect('/grupo?code=' + req.body.code);
});

// CRIAR CLIENTE
app.post('/criar-cliente', async (req, res) => {
  const cpf = req.body.cpf.replace(/\D/g, '');
  const existe = await db.query('SELECT id FROM clientes WHERE cpf = $1', [cpf]);
  if (existe.rows.length > 0) return res.send('Já existe um cliente com esse CPF. <a href="/">Voltar</a>');

  await db.query('INSERT INTO clientes (nome, cpf, email, celular) VALUES ($1, $2, $3, $4)',
    [req.body.nome, cpf, req.body.email, req.body.celular]);
  res.send('Cliente criado. <a href="/">Voltar</a>');
});

// EDITAR USUÁRIO (página)
app.get('/cliente', async (req, res) => {
  const { rows } = await db.query('SELECT * FROM clientes WHERE id = $1', [req.query.id]);
  const c = rows[0];
  res.send(`
    <a href="/grupo?code=${req.query.code}">← Voltar</a>
    <h1>Editar usuário ${c.id}</h1>
    <form method="POST" action="/editar-cliente">
      <input type="hidden" name="id" value="${c.id}">
      <input type="hidden" name="code" value="${req.query.code}">
      Nome: <input name="nome" value="${esc(c.nome)}"><br>
      CPF: <input name="cpf" value="${esc(c.cpf)}"><br>
      E-mail: <input name="email" value="${esc(c.email)}"><br>
      Celular: <input name="celular" value="${esc(c.celular)}"><br>
      <button>Salvar</button>
    </form>`);
});

// EDITAR USUÁRIO (salvar)
app.post('/editar-cliente', async (req, res) => {
  await db.query('UPDATE clientes SET nome = $1, cpf = $2, email = $3, celular = $4 WHERE id = $5',
    [req.body.nome, req.body.cpf.replace(/\D/g, ''), req.body.email, req.body.celular, req.body.id]);
  res.redirect('/grupo?code=' + req.body.code);
});

app.listen(3000, () => console.log('Admin em http://localhost:3000'));