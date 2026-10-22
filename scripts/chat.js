// Simulador do bot no terminal, sem WhatsApp: npm run chat
// Comandos: /eu <telefone> <nome>  troca de usuário (para testar vários amigos no mesmo grupo)
//           /sair                  encerra

import readline from 'node:readline/promises';
import { handleMessage } from '../src/bot/bot.js';

let user = { phone: '5511999990001', name: 'Ana' };

const rl = readline.createInterface({ input: process.stdin, output: process.stdout });
console.log('Simulador FoundFriend. Comandos: /eu <telefone> <nome>, /sair\n');

while (true) {
  const text = await rl.question(`[${user.name}] > `);

  if (text === '/sair') break;
  if (text.startsWith('/eu ')) {
    const [, phone, ...name] = text.split(' ');
    user = { phone, name: name.join(' ') || phone };
    console.log(`Agora você é ${user.name} (${user.phone})\n`);
    continue;
  }

  const replies = await handleMessage({ ...user, text });
  for (const reply of replies) console.log(`\n🤖 ${reply.replace(/\n/g, '\n   ')}`);
  console.log();
}

rl.close();
