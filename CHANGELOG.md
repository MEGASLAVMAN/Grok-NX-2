# Changelog

[English](#english) · [Português](#português)

## English

### 1.0.0 — 2026-12-23
First official release. Same code as 0.4.0 with the version number changed.

- MCP server at `POST /mcp` with 8 tools: `status`, `list_files`, `read_file`, `write_file`, `delete`, `rename`, `screenshot`, `reload_module`
- `POST /delete` and `POST /rename`; the SD root, `/atmosphere` and `/kaihen` are protected from both
- Module source renamed to `module/module.cpp`; the build now produces `module.elf`
- The `/hello` test route used to check hot reload is not in the production module
- Plugin installs as `/kaihen/plugins/grok-loader.nso`; remove the old `grok-bridge.nso`

Tested on firmware 23.0.1 with kaiHEN 20261201.1, on the same code numbered 0.4.0: the 8 MCP tools, hot reload of `module.elf` without rebooting, `/audio` in real time with clean sound, and `/stream` plus `/audio` together during a Mugen-NX2 match (about 9 fps).

Known limits: no password or token; upload can still overwrite files inside `/atmosphere` and `/kaihen`; no controller input.

### 0.3.5 — pre-release
Screenshot and live view from a reloadable capture module, game audio at `/audio` (experimental), live view up to 10 fps.

## Português

### 1.0.0 — 2026-12-23
Primeira versão oficial. Mesmo código da 0.4.0, só com o número trocado.

- Servidor MCP em `POST /mcp` com 8 ferramentas: `status`, `list_files`, `read_file`, `write_file`, `delete`, `rename`, `screenshot`, `reload_module`
- `POST /delete` e `POST /rename`; a raiz do SD, `/atmosphere` e `/kaihen` são protegidas nas duas
- Fonte do módulo renomeado para `module/module.cpp`; o build agora gera `module.elf`
- A rota de teste `/hello`, usada para conferir o hot-reload, não está no módulo de produção
- O plugin é instalado em `/kaihen/plugins/grok-loader.nso`; remova o `grok-bridge.nso` antigo

Testado no firmware 23.0.1 com kaiHEN 20261201.1, no mesmo código numerado 0.4.0: as 8 ferramentas MCP, recarga do `module.elf` sem reiniciar, `/audio` em tempo real com som limpo, e `/stream` junto com `/audio` numa luta do Mugen-NX2 (cerca de 9 fps).

Limites conhecidos: sem senha nem token; o envio ainda pode sobrescrever arquivos dentro de `/atmosphere` e `/kaihen`; sem controle do console.

### 0.3.5 — pré-lançamento
Print e ao vivo por um módulo de captura recarregável, som do jogo em `/audio` (experimental), ao vivo até 10 fps.
