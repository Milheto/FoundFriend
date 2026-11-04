// Lógica do bot de pré-cadastro. Não sabe nada de WhatsApp:
// recebe (telefone, nome, texto) e devolve a lista de mensagens de resposta.
// Cada resposta é um texto (string) ou uma imagem ({ type: 'image', image, caption }).
// Assim o mesmo código roda no webhook da Meta e no simulador de terminal (npm run chat).

import * as db from '../db/pgDb.js';
import { getSession, setStep, clearSession } from './sessions.js';
import { receptionQr } from './qr.js';

const STEPS = {
  MENU: 'MENU',
  AWAIT_GROUP_NAME: 'AWAIT_GROUP_NAME',
  AWAIT_JOIN_CODE: 'AWAIT_JOIN_CODE',
  AWAIT_LIST_CODE: 'AWAIT_LIST_CODE',
  AWAIT_LEAVE_CODE: 'AWAIT_LEAVE_CODE',
};

const CANCEL_WORDS = ['0', 'menu', 'voltar', 'cancelar', 'sair do menu'];
const MAX_GROUP_NAME = 30;

// Mensagem que o link de convite deixa pronta; funciona em qualquer ponto da conversa
const JOIN_COMMAND = /^entrar\s+([a-z0-9]{6})$/i;

function inviteLink(code) {
  const botNumber = process.env.WHATSAPP_BOT_NUMBER;
  if (!botNumber) return null;
  return `https://wa.me/${botNumber}?text=${encodeURIComponent(`ENTRAR ${code}`)}`;
}

function inviteText(code) {
  const link = inviteLink(code);
  return link
    ? `Envie este link para seus amigos entrarem no grupo:\n${link}`
    : 'Envie o código para seus amigos entrarem no grupo.';
}

function greeting(now = new Date()) {
  const hour = Number(
    new Intl.DateTimeFormat('pt-BR', { hour: 'numeric', hourCycle: 'h23', timeZone: 'America/Sao_Paulo' }).format(now)
  );
  if (hour >= 5 && hour < 12) return 'Bom dia';
  if (hour >= 12 && hour < 18) return 'Boa tarde';
  return 'Boa noite';
}

function menuText() {
  return [
    'Digite *1* para criar um grupo de amigos',
    'Digite *2* para entrar em um grupo de amigos',
    'Digite *3* para listar seu grupo de amigos',
    'Digite *4* para sair de um grupo',
  ].join('\n');
}

function welcome(name) {
  const who = name ? `, ${name}` : '';
  return [
    `${greeting()}${who}! Somos o *FoundFriend* 👋`,
    'Este é o *pré-cadastro* do rastreador de amigos do evento. Crie ou entre no grupo dos seus amigos por aqui e, no dia, é só ir à *recepção* e informar o *código do grupo* ou o *seu número de telefone* para retirar o seu aparelho. 📍',
    menuText(),
  ].join('\n\n');
}

function receptionReminder(code) {
  return `📍 No dia do evento, mostre o *QR code* abaixo na recepção (ou informe o código *${code}* ou seu telefone) para retirar o seu aparelho.`;
}

function backToMenu(phone) {
  setStep(phone, STEPS.MENU);
  return `O que deseja fazer agora?\n\n${menuText()}`;
}

// Encerra a conversa; a próxima mensagem da pessoa recomeça pela saudação.
// Com group, inclui o lembrete de ir à recepção e manda o QR code de retirada em seguida.
async function finish(phone, text, group) {
  clearSession(phone);
  const parts = [text];
  if (group) parts.push(receptionReminder(group.code));
  parts.push('Qualquer problema, mande uma mensagem novamente.');
  const replies = [parts.join('\n\n')];

  if (group) {
    const me = group.members.find((m) => m.phone === phone);
    replies.push(await receptionQr({ code: group.code, name: me?.name, phone, groupName: group.name }));
  }
  return replies;
}

function formatMembers(group) {
  return group.members.map((m, i) => `${i + 1}. ${m.name}`).join('\n');
}

export async function handleMessage({ phone, name, text }) {
  const input = (text ?? '').trim();
  const session = getSession(phone);

  const joinCommand = input.replace(/[*_~]/g, '').match(JOIN_COMMAND);
  if (joinCommand) return handleJoinCode(phone, joinCommand[1], name);

  // Primeira mensagem (ou sessão expirada): sempre começa pela saudação
  if (!session) {
    setStep(phone, STEPS.MENU);
    return [welcome(name)];
  }

  if (session.step !== STEPS.MENU && CANCEL_WORDS.includes(input.toLowerCase())) {
    return [`Operação cancelada.\n\n${backToMenu(phone)}`];
  }

  switch (session.step) {
    case STEPS.MENU:
      return handleMenu(phone, input, name);
    case STEPS.AWAIT_GROUP_NAME:
      return handleGroupName(phone, input, name);
    case STEPS.AWAIT_JOIN_CODE:
      return handleJoinCode(phone, input, name);
    case STEPS.AWAIT_LIST_CODE:
      return handleListCode(phone, input);
    case STEPS.AWAIT_LEAVE_CODE:
      return handleLeaveCode(phone, input);
    default:
      clearSession(phone);
      return [welcome(name)];
  }
}

const CANCEL_HINT = '_(digite 0 para voltar ao menu)_';

function handleMenu(phone, input, name) {
  switch (input) {
    case '1':
      setStep(phone, STEPS.AWAIT_GROUP_NAME);
      return [`Qual o nome do grupo? ${CANCEL_HINT}`];
    case '2':
      setStep(phone, STEPS.AWAIT_JOIN_CODE);
      return [`Qual o código do grupo? ${CANCEL_HINT}`];
    case '3':
      setStep(phone, STEPS.AWAIT_LIST_CODE);
      return [`Qual o código do grupo que você quer listar? ${CANCEL_HINT}`];
    case '4':
      setStep(phone, STEPS.AWAIT_LEAVE_CODE);
      return [`Qual o código do grupo que você quer sair? ${CANCEL_HINT}`];
    default:
      return [welcome(name)];
  }
}

async function handleGroupName(phone, input, name) {
  if (!input) return ['Envie o nome do grupo em texto.'];
  if (input.length > MAX_GROUP_NAME) {
    return [`O nome pode ter no máximo ${MAX_GROUP_NAME} caracteres. Tente outro:`];
  }

  const { group } = await db.createGroup({ name: input, owner: { phone, name } });
  return finish(
    phone,
    `Grupo *${group.name}* criado com sucesso! ✅\nEsse é o código: *${group.code}*\n\n${inviteText(group.code)}`,
    group
  );
}

async function handleJoinCode(phone, input, name) {
  const result = await db.joinGroup({ code: input, member: { phone, name } });

  if (!result.ok && result.error === 'NOT_FOUND') {
    return [`Não encontrei o grupo *${db.normalizeCode(input)}*. Confira o código e envie de novo ${CANCEL_HINT}`];
  }
  if (!result.ok && result.error === 'ALREADY_MEMBER') {
    return finish(phone, `Você já faz parte do grupo *${result.group.name}*.`, result.group);
  }
  return finish(
    phone,
    `Você entrou no grupo *${result.group.name}* com sucesso! ✅ (${result.group.members.length} membro(s))`,
    result.group
  );
}

async function handleListCode(phone, input) {
  const result = await db.getGroup({ code: input, phone });

  if (!result.ok && result.error === 'NOT_FOUND') {
    return [`Não encontrei o grupo *${db.normalizeCode(input)}*. Confira o código e envie de novo ${CANCEL_HINT}`];
  }
  if (!result.ok && result.error === 'NOT_MEMBER') {
    return finish(phone, 'Você não faz parte desse grupo, então não pode ver os membros.');
  }
  const { group } = result;
  return finish(
    phone,
    `👥 *${group.name}* (${group.code})\n\n${formatMembers(group)}\n\n${inviteText(group.code)}`,
    group
  );
}

async function handleLeaveCode(phone, input) {
  const result = await db.leaveGroup({ code: input, phone });

  if (!result.ok && result.error === 'NOT_FOUND') {
    return [`Não encontrei o grupo *${db.normalizeCode(input)}*. Confira o código e envie de novo ${CANCEL_HINT}`];
  }
  if (!result.ok && result.error === 'NOT_MEMBER') {
    return finish(phone, 'Você não faz parte desse grupo.');
  }
  return finish(phone, `Você saiu do grupo *${result.group.name}*.`);
}
