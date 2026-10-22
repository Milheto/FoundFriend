// Banco em memória enquanto o ServerJan não está disponível.
// As funções são async e têm a mesma assinatura que a versão real (chamadas HTTP ao ServerJan),
// então o bot não precisa mudar quando trocarmos a implementação.

const groups = new Map(); // code -> { code, name, ownerPhone, members: Map<phone, { name, joinedAt }> }

// Sem 0/O e 1/I/L para o código não ser digitado errado
const CODE_ALPHABET = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789';
const CODE_LENGTH = 6;

function generateCode() {
  let code;
  do {
    code = Array.from({ length: CODE_LENGTH }, () =>
      CODE_ALPHABET[Math.floor(Math.random() * CODE_ALPHABET.length)]
    ).join('');
  } while (groups.has(code));
  return code;
}

// Remove tudo que não é letra ou número: o WhatsApp copia o negrito junto (*ABC123*)
export function normalizeCode(code) {
  return String(code).toUpperCase().replace(/[^A-Z0-9]/g, '');
}

function toPublicGroup(group) {
  return {
    code: group.code,
    name: group.name,
    members: [...group.members].map(([phone, m]) => ({ phone, name: m.name, joinedAt: m.joinedAt })),
  };
}

export async function createGroup({ name, owner }) {
  const code = generateCode();
  const group = {
    code,
    name,
    ownerPhone: owner.phone,
    members: new Map([[owner.phone, { name: owner.name, joinedAt: new Date() }]]),
  };
  groups.set(code, group);
  return { ok: true, group: toPublicGroup(group) };
}

export async function joinGroup({ code, member }) {
  const group = groups.get(normalizeCode(code));
  if (!group) return { ok: false, error: 'NOT_FOUND' };
  if (group.members.has(member.phone)) return { ok: false, error: 'ALREADY_MEMBER', group: toPublicGroup(group) };

  group.members.set(member.phone, { name: member.name, joinedAt: new Date() });
  return { ok: true, group: toPublicGroup(group) };
}

export async function getGroup({ code, phone }) {
  const group = groups.get(normalizeCode(code));
  if (!group) return { ok: false, error: 'NOT_FOUND' };
  // Só quem é do grupo pode ver os membros
  if (!group.members.has(phone)) return { ok: false, error: 'NOT_MEMBER' };
  return { ok: true, group: toPublicGroup(group) };
}

export async function leaveGroup({ code, phone }) {
  const group = groups.get(normalizeCode(code));
  if (!group) return { ok: false, error: 'NOT_FOUND' };
  if (!group.members.has(phone)) return { ok: false, error: 'NOT_MEMBER' };

  group.members.delete(phone);
  if (group.members.size === 0) groups.delete(group.code);
  return { ok: true, group: toPublicGroup(group) };
}

export async function listGroupsOf(phone) {
  return [...groups.values()].filter((g) => g.members.has(phone)).map(toPublicGroup);
}
