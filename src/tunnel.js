// Abre o túnel do ngrok para a Meta alcançar o webhook (só se NGROK_AUTHTOKEN estiver no .env)

import ngrok from '@ngrok/ngrok';

export async function startTunnel(port) {
  const { NGROK_AUTHTOKEN, NGROK_DOMAIN } = process.env;
  if (!NGROK_AUTHTOKEN) {
    console.log('NGROK_AUTHTOKEN não definido: túnel desligado (só acesso local)');
    return null;
  }

  try {
    const listener = await ngrok.forward({
      addr: port,
      authtoken: NGROK_AUTHTOKEN,
      domain: NGROK_DOMAIN || undefined,
    });
    console.log(`Túnel ngrok ativo. Webhook da Meta: ${listener.url()}/webhook`);
    return listener;
  } catch (err) {
    // Comum logo após reiniciar no modo --watch: a sessão anterior ainda não foi liberada
    console.error(`Falha ao abrir o túnel ngrok: ${err.message}`);
    return null;
  }
}
