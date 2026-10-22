import 'dotenv/config';
import express from 'express';
import { webhookRouter } from './whatsapp/webhook.js';
import { startTunnel } from './tunnel.js';

const app = express();
const PORT = process.env.PORT || 3000;

// Guarda o corpo bruto para validar a assinatura da Meta
app.use(express.json({ verify: (req, _res, buf) => { req.rawBody = buf; } }));

app.get('/health', (_req, res) => res.json({ ok: true }));
app.use('/webhook', webhookRouter);

app.listen(PORT, async () => {
  console.log(`Site externo rodando em http://localhost:${PORT}`);
  if (!process.env.WHATSAPP_TOKEN) console.warn('WHATSAPP_TOKEN não definido: o bot não conseguirá responder no WhatsApp');
  await startTunnel(PORT);
});
