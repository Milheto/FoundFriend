// Contexto da conversa de cada telefone: em que passo do fluxo a pessoa está.
// Fica em memória; se o servidor reiniciar, todo mundo volta para o menu.

const SESSION_TTL_MS = 10 * 60 * 1000;

const sessions = new Map(); // phone -> { step, updatedAt }

export function getSession(phone) {
  const session = sessions.get(phone);
  if (!session) return null;
  if (Date.now() - session.updatedAt > SESSION_TTL_MS) {
    sessions.delete(phone);
    return null;
  }
  return session;
}

export function setStep(phone, step) {
  sessions.set(phone, { step, updatedAt: Date.now() });
}

export function clearSession(phone) {
  sessions.delete(phone);
}
