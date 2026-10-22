# FoundFriend: Site Externo

Bot de pré-cadastro no WhatsApp (Node + Express + WhatsApp Cloud API).
Por enquanto os dados ficam num banco **mockado em memória** ([src/db/mockDb.js](src/db/mockDb.js)), que depois será trocado pelas chamadas ao ServerJan.

## Estrutura

```
src/
  server.js            Express: /health e /webhook
  whatsapp/webhook.js  Recebe mensagens da Meta (GET = verificação, POST = mensagens)
  whatsapp/client.js   Envia mensagens pela Graph API
  bot/bot.js           Fluxo do bot (menu, criar/entrar/listar/sair de grupo)
  bot/sessions.js      Contexto da conversa por telefone (expira em 10 min)
  db/mockDb.js         Banco falso em memória
scripts/chat.js        Simulador do bot no terminal
```

## Testar sem WhatsApp

```bash
npm install
npm run chat
```

Use `/eu 5511988887777 Leo` para trocar de usuário e testar vários amigos no mesmo grupo.

## Conectar ao WhatsApp

1. **App na Meta:** em [developers.facebook.com](https://developers.facebook.com/apps), crie um app do tipo *Empresa* e adicione o produto **WhatsApp**.
2. **Credenciais:** em *WhatsApp > Configuração da API*, copie o **token temporário** e o **Phone number ID**. Adicione seu número na lista de destinatários de teste.
3. **`.env`:** copie `.env.example` para `.env` e preencha `WHATSAPP_TOKEN`, `WHATSAPP_PHONE_NUMBER_ID`, `WHATSAPP_VERIFY_TOKEN` (qualquer texto), `NGROK_AUTHTOKEN` e `NGROK_DOMAIN`.
4. **Subir o servidor:** `npm run dev`. Com o ngrok configurado no `.env`, o próprio servidor abre o túnel HTTPS (a Meta só chama webhooks públicos) e mostra a URL do webhook no terminal.
5. **Webhook:** em *WhatsApp > Configuração*, cadastre:
   - URL de callback: `https://seu-dominio.ngrok-free.app/webhook`
   - Token de verificação: o mesmo `WHATSAPP_VERIFY_TOKEN` do `.env`

   Depois clique em *Gerenciar* e assine o campo **messages**.
6. Mande "oi" para o número de teste.

> Como o domínio do ngrok é fixo, o passo 5 só precisa ser feito uma vez. O token temporário da Meta expira em 24h; para não precisar renovar, gere um token permanente com um *usuário do sistema* no Gerenciador de Negócios.
