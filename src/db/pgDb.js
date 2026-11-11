// Banco PostgreSQL: clientes, grupos e membros.
// Conexão configurada pelas variáveis PG* do .env. As tabelas já existem no banco.
// Grupos e membros apontam para clientes.id; nome e telefone vêm sempre de clientes.

import pg from 'pg';

export const pool = new pg.Pool({
  host: process.env.PGHOST,
  port: Number(process.env.PGPORT) || 5432,
  user: process.env.PGUSER,
  password: process.env.PGPASSWORD,
  database: process.env.PGDATABASE,
  ssl: process.env.PGSSL === 'true' ? { rejectUnauthorized: false } : undefined,
});

const CLIENTES = 'clientes';
const GROUPS = 'foundfriend_groups';
const MEMBERS = 'foundfriend_group_members';

function query(text, params) {
  return pool.query(text, params);
}

// Sem 0/O e 1/I/L para o código não ser digitado errado
const CODE_ALPHABET = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789';
const CODE_LENGTH = 6;

function generateCode() {
  return Array.from({ length: CODE_LENGTH }, () =>
    CODE_ALPHABET[Math.floor(Math.random() * CODE_ALPHABET.length)]
  ).join('');
}

// Remove tudo que não é letra ou número: o WhatsApp copia o negrito junto (*ABC123*)
export function normalizeCode(code) {
  return String(code).toUpperCase().replace(/[^A-Z0-9]/g, '');
}

async function withTransaction(fn) {
  const client = await pool.connect();
  try {
    await client.query('BEGIN');
    const result = await fn(client);
    await client.query('COMMIT');
    return result;
  } catch (err) {
    await client.query('ROLLBACK');
    throw err;
  } finally {
    client.release();
  }
}

// ---------- Clientes ----------

// Cliente dono deste número de WhatsApp, ou null se ainda não vinculou.
// clientes.celular não é único no banco: se houver repetição, usa o cadastro mais antigo.
export async function findClienteByPhone(phone) {
  const { rows } = await query(
    `SELECT id, nome FROM ${CLIENTES} WHERE celular = $1 ORDER BY id LIMIT 1`,
    [phone]
  );
  return rows[0] ?? null;
}

// Vincula o número ao cliente do CPF; se o CPF não existe, cria o cliente.
// cpf: só os 11 dígitos, igual está gravado em clientes.
export async function linkCliente({ phone, name, cpf }) {
  return withTransaction(async (client) => {
    const { rows } = await client.query(
      `SELECT id, nome, celular FROM ${CLIENTES} WHERE cpf = $1 FOR UPDATE`,
      [cpf]
    );
    if (rows.length > 0) {
      const cliente = rows[0];
      // CPF já ligado a outro WhatsApp: não deixa um número tomar o cadastro de outro
      if (cliente.celular && cliente.celular !== phone) return { ok: false, error: 'CPF_IN_USE' };
      await client.query(`UPDATE ${CLIENTES} SET celular = $1 WHERE id = $2`, [phone, cliente.id]);
      return { ok: true, cliente: { id: cliente.id, nome: cliente.nome } };
    }
    const inserted = await client.query(
      `INSERT INTO ${CLIENTES} (nome, cpf, celular) VALUES ($1, $2, $3) RETURNING id, nome`,
      [name || phone, cpf, phone]
    );
    return { ok: true, cliente: inserted.rows[0] };
  });
}

// ---------- Grupos ----------

// Grupo com membros (ordem de entrada), ou null se não existir
async function loadGroup(code, client = pool) {
  const { rows } = await client.query(
    `SELECT g.code, g.name, c.id AS cliente_id, c.celular, c.nome, m.joined_at
       FROM ${GROUPS} g
       LEFT JOIN ${MEMBERS} m ON m.group_code = g.code
       LEFT JOIN ${CLIENTES} c ON c.id = m.cliente_id
      WHERE g.code = $1
      ORDER BY m.joined_at`,
    [code]
  );
  if (rows.length === 0) return null;
  return {
    code: rows[0].code,
    name: rows[0].name,
    members: rows
      .filter((r) => r.cliente_id)
      .map((r) => ({ clienteId: r.cliente_id, phone: r.celular, name: r.nome, joinedAt: r.joined_at })),
  };
}

export async function createGroup({ name, clienteId }) {
  return withTransaction(async (client) => {
    // Tenta códigos até achar um livre (ON CONFLICT evita corrida entre duas criações)
    let code;
    for (;;) {
      code = generateCode();
      const { rowCount } = await client.query(
        `INSERT INTO ${GROUPS} (code, name, owner_cliente_id) VALUES ($1, $2, $3) ON CONFLICT (code) DO NOTHING`,
        [code, name, clienteId]
      );
      if (rowCount === 1) break;
    }
    await client.query(`INSERT INTO ${MEMBERS} (group_code, cliente_id) VALUES ($1, $2)`, [code, clienteId]);
    return { ok: true, group: await loadGroup(code, client) };
  });
}

export async function joinGroup({ code, clienteId }) {
  code = normalizeCode(code);
  const { rows } = await query(`SELECT 1 FROM ${GROUPS} WHERE code = $1`, [code]);
  if (rows.length === 0) return { ok: false, error: 'NOT_FOUND' };

  // A chave primária (group_code, cliente_id) garante que não entra duas vezes
  const { rowCount } = await query(
    `INSERT INTO ${MEMBERS} (group_code, cliente_id) VALUES ($1, $2) ON CONFLICT DO NOTHING`,
    [code, clienteId]
  );
  const group = await loadGroup(code);
  if (!group) return { ok: false, error: 'NOT_FOUND' }; // grupo apagado no meio do caminho
  if (rowCount === 0) return { ok: false, error: 'ALREADY_MEMBER', group };
  return { ok: true, group };
}

export async function getGroup({ code, clienteId }) {
  code = normalizeCode(code);
  const group = await loadGroup(code);
  if (!group) return { ok: false, error: 'NOT_FOUND' };
  // Só quem é do grupo pode ver os membros
  if (!group.members.some((m) => m.clienteId === clienteId)) return { ok: false, error: 'NOT_MEMBER' };
  return { ok: true, group };
}

export async function leaveGroup({ code, clienteId }) {
  code = normalizeCode(code);
  return withTransaction(async (client) => {
    // Trava o grupo para duas saídas simultâneas não deixarem um grupo vazio para trás
    const { rows } = await client.query(`SELECT name FROM ${GROUPS} WHERE code = $1 FOR UPDATE`, [code]);
    if (rows.length === 0) return { ok: false, error: 'NOT_FOUND' };

    const { rowCount } = await client.query(
      `DELETE FROM ${MEMBERS} WHERE group_code = $1 AND cliente_id = $2`,
      [code, clienteId]
    );
    if (rowCount === 0) return { ok: false, error: 'NOT_MEMBER' };

    const group = await loadGroup(code, client);
    if (group.members.length === 0) await client.query(`DELETE FROM ${GROUPS} WHERE code = $1`, [code]);
    return { ok: true, group };
  });
}

export async function listGroupsOf(clienteId) {
  const { rows } = await query(`SELECT group_code FROM ${MEMBERS} WHERE cliente_id = $1`, [clienteId]);
  const groups = await Promise.all(rows.map((r) => loadGroup(r.group_code)));
  return groups.filter(Boolean);
}
