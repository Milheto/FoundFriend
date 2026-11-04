// Webhook que a Meta chama (precisa de URL pública com HTTPS, ex.: Cloudflare Tunnel)

import crypto from 'node:crypto';
import { Router } from 'express';
import { handleMessage } from '../bot/bot.js';
import { sendText, sendImage, markAsRead } from './client.js';

const { WHATSAPP_VERIFY_TOKEN, META_APP_SECRET } = process.env;

export const webhookRouter = Router();

// A Meta reenvia o mesmo evento se não responder rápido; guardamos os IDs já tratados
const processedIds = new Set();
const MAX_PROCESSED_IDS = 1000;

// Verificação feita uma vez, quando você cadastra a URL no painel da Meta
webhookRouter.get('/', (req, res) => {
  const mode = req.query['hub.mode'];
  const token = req.query['hub.verify_token'];
  const challenge = req.query['hub.challenge'];

  if (mode === 'subscribe' && token === WHATSAPP_VERIFY_TOKEN) {
    console.log('Webhook verificado pela Meta');
    return res.status(200).send(challenge);
  }
  return res.sendStatus(403);
});

webhookRouter.post('/', (req, res) => {
  if (META_APP_SECRET && !isValidSignature(req)) {
    console.warn('Assinatura inválida no webhook, ignorando');
    return res.sendStatus(401);
  }

  // Responde 200 na hora; o processamento segue em segundo plano
  res.sendStatus(200);

  for (const entry of req.body.entry ?? []) {
    for (const change of entry.changes ?? []) {
      const value = change.value ?? {};
      const contacts = value.contacts ?? [];
      for (const message of value.messages ?? []) {
        const contact = contacts.find((c) => c.wa_id === message.from);
        processMessage(message, contact?.profile?.name).catch((err) => console.error(err));
      }
    }
  }
});

async function processMessage(message, profileName) {
  if (processedIds.has(message.id)) return;
  processedIds.add(message.id);
  if (processedIds.size > MAX_PROCESSED_IDS) processedIds.delete(processedIds.values().next().value);

  const phone = message.from;
  markAsRead(message.id);

  if (message.type !== 'text') {
    await sendText(phone, 'Por enquanto só entendo mensagens de texto 🙂');
    return;
  }

  console.log(`<- ${phone} (${profileName}): ${message.text.body}`);
  const replies = await handleMessage({ phone, name: profileName, text: message.text.body });

  // Envia em sequência para manter a ordem no WhatsApp
  for (const reply of replies) {
    if (typeof reply === 'string') {
      await sendText(phone, reply);
      console.log(`-> ${phone}: ${reply.split('\n')[0]}`);
    } else if (reply.type === 'image') {
      await sendImage(phone, reply.image, reply.caption);
      console.log(`-> ${phone}: [imagem] ${reply.caption.split('\n')[0]}`);
    }
  }
}

function isValidSignature(req) {
  const signature = req.get('x-hub-signature-256');
  if (!signature || !req.rawBody) return false;
  const expected = 'sha256=' + crypto.createHmac('sha256', META_APP_SECRET).update(req.rawBody).digest('hex');
  return signature.length === expected.length && crypto.timingSafeEqual(Buffer.from(signature), Buffer.from(expected));
}
