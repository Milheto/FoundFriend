# Servidor admin

Painel web para gerenciar os grupos do FoundFriend (Express + PostgreSQL).

## Como rodar

```bash
cd servers/admin
cp .env.example .env   # preencha com os dados do banco
npm install
npm start              # http://localhost:3000
```

Requer Node 20.6+ (usa `--env-file`).
