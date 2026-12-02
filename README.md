# FoundFriend

Projeto de IoT. Este repositório reúne todos os componentes do sistema e sua documentação.

## Estrutura

| Pasta | Conteúdo |
|---|---|
| [`firmware/`](firmware/) | Código do ESP |
| [`node-red/`](node-red/) | Fluxos do Node-RED (export JSON) |
| [`n8n/`](n8n/) | Workflows do n8n (export JSON) |
| [`servers/admin/`](servers/admin/) | Painel web de administração |
| [`servers/`](servers/) | Outros servidores externos |
| [`docs/`](docs/) | Arquitetura, setup e imagens |

Veja [docs/arquitetura.md](docs/arquitetura.md) para a visão geral de como as partes se conectam.

## Segredos
Nenhuma senha vai para o git. Cada componente tem um arquivo de exemplo
(`.env.example`, `secrets.example.h`) para copiar e preencher localmente.
