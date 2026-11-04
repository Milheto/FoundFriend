// Envio de mensagens pela WhatsApp Cloud API (requisição de saída: não precisa de URL pública)

const { WHATSAPP_TOKEN, WHATSAPP_PHONE_NUMBER_ID, GRAPH_API_VERSION = 'v23.0' } = process.env;

export async function sendText(to, body) {
  const url = `https://graph.facebook.com/${GRAPH_API_VERSION}/${WHATSAPP_PHONE_NUMBER_ID}/messages`;
  const res = await fetch(url, {
    method: 'POST',
    headers: {
      Authorization: `Bearer ${WHATSAPP_TOKEN}`,
      'Content-Type': 'application/json',
    },
    body: JSON.stringify({
      messaging_product: 'whatsapp',
      to,
      type: 'text',
      text: { body },
    }),
  });

  if (!res.ok) {
    const error = await res.text();
    throw new Error(`Falha ao enviar mensagem para ${to}: ${res.status} ${error}`);
  }
  return res.json();
}

// Envia uma imagem PNG (Buffer): sobe a mídia para a Meta e manda a mensagem com o ID dela
export async function sendImage(to, png, caption) {
  const base = `https://graph.facebook.com/${GRAPH_API_VERSION}/${WHATSAPP_PHONE_NUMBER_ID}`;

  const form = new FormData();
  form.append('messaging_product', 'whatsapp');
  form.append('type', 'image/png');
  form.append('file', new Blob([png], { type: 'image/png' }), 'qrcode.png');

  const upload = await fetch(`${base}/media`, {
    method: 'POST',
    headers: { Authorization: `Bearer ${WHATSAPP_TOKEN}` },
    body: form,
  });
  if (!upload.ok) {
    throw new Error(`Falha ao subir imagem para ${to}: ${upload.status} ${await upload.text()}`);
  }
  const { id } = await upload.json();

  const res = await fetch(`${base}/messages`, {
    method: 'POST',
    headers: {
      Authorization: `Bearer ${WHATSAPP_TOKEN}`,
      'Content-Type': 'application/json',
    },
    body: JSON.stringify({
      messaging_product: 'whatsapp',
      to,
      type: 'image',
      image: { id, caption },
    }),
  });
  if (!res.ok) {
    throw new Error(`Falha ao enviar imagem para ${to}: ${res.status} ${await res.text()}`);
  }
  return res.json();
}

export async function markAsRead(messageId) {
  const url = `https://graph.facebook.com/${GRAPH_API_VERSION}/${WHATSAPP_PHONE_NUMBER_ID}/messages`;
  await fetch(url, {
    method: 'POST',
    headers: {
      Authorization: `Bearer ${WHATSAPP_TOKEN}`,
      'Content-Type': 'application/json',
    },
    body: JSON.stringify({ messaging_product: 'whatsapp', status: 'read', message_id: messageId }),
  }).catch(() => {});
}
