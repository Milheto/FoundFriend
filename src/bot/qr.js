// QR code de retirada: a recepção escaneia e recebe código do grupo, nome e telefone.
// O conteúdo é um JSON: {"code":"ABC123","name":"Ana","phone":"5511999990001"}

import QRCode from 'qrcode';

export function receptionPayload({ code, name, phone }) {
  return JSON.stringify({ code, name: name || phone, phone });
}

// Resposta do tipo imagem: { type: 'image', image: Buffer PNG, caption, payload }
export async function receptionQr({ code, name, phone, groupName }) {
  const payload = receptionPayload({ code, name, phone });
  const image = await QRCode.toBuffer(payload, { type: 'png', width: 512, margin: 2, errorCorrectionLevel: 'M' });
  return {
    type: 'image',
    image,
    payload,
    caption: `🎟️ QR code de retirada do grupo *${groupName}* (${code}). Mostre na recepção no dia do evento.`,
  };
}
