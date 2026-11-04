// Banco PostgreSQL: grupos e membros.
// Conexão configurada pelas variáveis PG* do .env. As tabelas já existem no banco.

import pg from 'pg';

export const pool = new pg.Pool({
  host: process.env.PGHOST,
  port: Number(process.env.PGPORT) || 5432,
  user: process.env.PGUSER,
  password: process.env.PGPASSWORD,
  database: process.env.PGDATABASE,
  ssl: process.env.PGSSL === 'true' ? { rejectUnauthorized: false } : undefined,
});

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

// Grupo com membros (ordem de entrada), ou null se não existir
async function loadGroup(code, client = pool) {
  const { rows } = await client.query(
    `SELECT g.code, g.name, m.phone, m.name AS member_name, m.joined_at
       FROM ${GROUPS} g
       LEFT JOIN ${MEMBERS} m ON m.group_code = g.code
      WHERE g.code = $1
      ORDER BY m.joined_at`,
    [code]
  );
  if (rows.length === 0) return null;
  return {
    code: rows[0].code,
    name: rows[0].name,
    members: rows
      .filter((r) => r.phone)
      .map((r) => ({ phone: r.phone, name: r.member_name, joinedAt: r.joined_at })),
  };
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

export async function createGroup({ name, owner }) {
  return withTransaction(async (client) => {
    // Tenta códigos até achar um livre (ON CONFLICT evita corrida entre duas criações)
    let code;
    for (;;) {
      code = generateCode();
      const { rowCount } = await client.query(
        `INSERT INTO ${GROUPS} (code, name, owner_phone) VALUES ($1, $2, $3) ON CONFLICT (code) DO NOTHING`,
        [code, name, owner.phone]
      );
      if (rowCount === 1) break;
    }
    await client.query(`INSERT INTO ${MEMBERS} (group_code, phone, name) VALUES ($1, $2, $3)`, [
      code,
      owner.phone,
      owner.name || owner.phone,
    ]);
    return { ok: true, group: await loadGroup(code, client) };
  });
}

export async function joinGroup({ code, member }) {
  code = normalizeCode(code);
  const { rows } = await query(`SELECT 1 FROM ${GROUPS} WHERE code = $1`, [code]);
  if (rows.length === 0) return { ok: false, error: 'NOT_FOUND' };

  // A chave primária (group_code, phone) garante que não entra duas vezes
  const { rowCount } = await query(
    `INSERT INTO ${MEMBERS} (group_code, phone, name) VALUES ($1, $2, $3) ON CONFLICT DO NOTHING`,
    [code, member.phone, member.name || member.phone]
  );
  const group = await loadGroup(code);
  if (!group) return { ok: false, error: 'NOT_FOUND' }; // grupo apagado no meio do caminho
  if (rowCount === 0) return { ok: false, error: 'ALREADY_MEMBER', group };
  return { ok: true, group };
}

export async function getGroup({ code, phone }) {
  code = normalizeCode(code);
  const group = await loadGroup(code);
  if (!group) return { ok: false, error: 'NOT_FOUND' };
  // Só quem é do grupo pode ver os membros
  if (!group.members.some((m) => m.phone === phone)) return { ok: false, error: 'NOT_MEMBER' };
  return { ok: true, group };
}

export async function leaveGroup({ code, phone }) {
  code = normalizeCode(code);
  return withTransaction(async (client) => {
    // Trava o grupo para duas saídas simultâneas não deixarem um grupo vazio para trás
    const { rows } = await client.query(`SELECT name FROM ${GROUPS} WHERE code = $1 FOR UPDATE`, [code]);
    if (rows.length === 0) return { ok: false, error: 'NOT_FOUND' };

    const { rowCount } = await client.query(`DELETE FROM ${MEMBERS} WHERE group_code = $1 AND phone = $2`, [code, phone]);
    if (rowCount === 0) return { ok: false, error: 'NOT_MEMBER' };

    const group = await loadGroup(code, client);
    if (group.members.length === 0) await client.query(`DELETE FROM ${GROUPS} WHERE code = $1`, [code]);
    return { ok: true, group };
  });
}

export async function listGroupsOf(phone) {
  const { rows } = await query(`SELECT group_code FROM ${MEMBERS} WHERE phone = $1`, [phone]);
  const groups = await Promise.all(rows.map((r) => loadGroup(r.group_code)));
  return groups.filter(Boolean);
}
