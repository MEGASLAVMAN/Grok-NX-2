# Grok NX 2

[English](#english) · [Português](#português)

## English

A kaiHEN plugin for Nintendo Switch 2 that lets AI assistants (Grok, Claude or any other) and scripts have full access to the console, even while a game is running.

> **Security:** by default there is no password. Since 1.0.1 you can require a token: put it in `/config/grok-nx2/nx2.token` and send it in the `X-NX2-Token` header; `/config/grok-nx2/ips.txt` optionally limits which IPs may connect. Personal files such as `prod.keys` are blocked. Use only on a network you trust and never expose port 8765 to the internet.

### Routes (HTTP, port 8765, by IP)
| Route | What it does |
|---|---|
| `GET /status` | plugin and console status |
| `GET /files`, `GET /file?path=`, `POST /file?path=` | list, download and upload SD files |
| `POST /delete?path=` | delete a file or an **empty** folder |
| `POST /rename?path=&to=` | rename or move; never overwrites |
| `POST /mcp` | MCP server (see below) |
| `GET /reload`, `/unload`, `/module` | swap the capture module without rebooting |
| `GET /screenshot?size=720&q=70` | JPEG screenshot |
| `GET /stream?fps=N&q=N` | MJPEG live view, 720p, default 2 fps, up to 10 |
| `GET /audio-test?step=1..8` | step-by-step audio capture test |
| `GET /audio` | game sound as an endless WAV, 48 kHz 16-bit stereo |
| `GET /logs` | log file |

Delete and rename refuse the SD root, `/atmosphere` and `/kaihen`. **Upload (`/file` and `write_file`) can still overwrite files inside those folders.**

### MCP
Endpoint: `http://SWITCH-IP:8765/mcp` (POST only; GET answers 405). Eight tools: `status`, `list_files` (up to 500 entries), `read_file` (64 KB per call, with offset), `write_file`, `delete`, `rename`, `screenshot`, `reload_module`. Request body up to 256 KB. In Windows PowerShell 5, `curl.exe` may strip the quotes from inline JSON; send it from a file or use a script.

Video and audio use separate connections, so they are not guaranteed to be in sync. The WAV from `/audio` has no final size (`0xFFFFFFFF`), so some file players will not open a saved copy. Call `/reload` once after boot before using screenshot, stream or audio. Requests from web pages (with `Origin`) are refused. Risky diagnostic routes answer 409 while a game is running. Controller input is **not** supported yet.

### Install
1. With kaiHEN 1.0.0, copy `grok-loader.nso` to `/kaihen/plugins/grok-loader/grok-loader.nso`, or extract the release zip to the SD card root.
2. Copy `module.elf` to `/kaihen/grok/module.elf`.
3. Reboot the Switch and run kaiHEN.

**Coming from 0.3.x:** remove the old `grok-bridge.nso` (both in `/kaihen/plugins/` and in `/kaihen/plugins/grok-bridge/`), or two plugins will fight for port 8765. The log is still written to `/kaihen/plugins/grok-bridge/grok-bridge.log`.

See [CHANGELOG.md](CHANGELOG.md) for the version history.

### Build
devkitPro with libounce, then `sh build.sh`.

### Status
v1.0.1 adds the optional token and was tested on 23.0.1 with kaiHEN 1.0.0. v1.0.0 was the first official release. Tested on firmware 23.0.1 with kaiHEN 20261201.1:
- MCP with all 8 tools (`status`, `list_files`, `read_file`, `write_file`, `delete`, `rename`, `screenshot`, `reload_module`)
- hot reload of `module.elf` without rebooting
- `/audio` in real time, clean sound
- `/stream` and `/audio` at the same time during a Mugen-NX2 match, about 9 fps

## Português

Plugin para kaiHEN no Nintendo Switch 2 que dá a assistentes de IA (Grok, Claude ou qualquer outra) e scripts acesso total ao console, inclusive com jogo aberto.

> **Segurança:** por padrão não há senha. Desde a 1.0.1 você pode exigir um token: grave-o em `/config/grok-nx2/nx2.token` e envie no cabeçalho `X-NX2-Token`; `/config/grok-nx2/ips.txt` limita, se quiser, quais IPs podem conectar. Arquivos pessoais como `prod.keys` são bloqueados. Use só em rede de confiança e nunca abra a porta 8765 para a internet.

### Rotas (HTTP, porta 8765, pelo IP)
| Rota | O que faz |
|---|---|
| `GET /status` | situação do plugin e do console |
| `GET /files`, `GET /file?path=`, `POST /file?path=` | listar, baixar e enviar arquivos do SD |
| `POST /delete?path=` | apagar um arquivo ou uma pasta **vazia** |
| `POST /rename?path=&to=` | renomear ou mover; nunca sobrescreve |
| `POST /mcp` | servidor MCP (veja abaixo) |
| `GET /reload`, `/unload`, `/module` | trocar o módulo de captura sem reiniciar |
| `GET /screenshot?size=720&q=70` | print em JPEG |
| `GET /stream?fps=N&q=N` | ao vivo MJPEG 720p, padrão 2 fps, até 10 |
| `GET /audio-test?step=1..8` | teste do som por etapas |
| `GET /audio` | som do jogo em WAV sem fim, 48 kHz 16 bits estéreo |
| `GET /logs` | arquivo de log |

Apagar e renomear recusam a raiz do SD, `/atmosphere` e `/kaihen`. **O envio (`/file` e `write_file`) ainda pode sobrescrever arquivos dentro dessas pastas.**

### MCP
Endereço: `http://IP-DO-SWITCH:8765/mcp` (só POST; GET responde 405). Oito ferramentas: `status`, `list_files` (até 500 itens), `read_file` (64 KB por vez, com offset), `write_file`, `delete`, `rename`, `screenshot`, `reload_module`. Corpo do pedido até 256 KB. No PowerShell 5 do Windows, o `curl.exe` pode comer as aspas do JSON escrito na linha; envie de um arquivo ou use um script.

Imagem e som vão em conexões separadas, então a sincronia não é garantida. O WAV do `/audio` não tem tamanho final (`0xFFFFFFFF`), por isso alguns players não abrem uma cópia salva. Chame `/reload` uma vez depois do boot antes de usar print, ao vivo ou som. Pedidos de páginas web (com `Origin`) são recusados. Rotas de diagnóstico arriscadas respondem 409 com jogo aberto. Controle do console **ainda não existe**.

### Instalação
1. No kaiHEN 1.0.0, copie `grok-loader.nso` para `/kaihen/plugins/grok-loader/grok-loader.nso`, ou extraia o zip da release na raiz do cartão.
2. Copie `module.elf` para `/kaihen/grok/module.elf`.
3. Reinicie o Switch e rode o kaiHEN.

**Vindo da 0.3.x:** remova o `grok-bridge.nso` antigo (em `/kaihen/plugins/` e em `/kaihen/plugins/grok-bridge/`), senão dois plugins disputam a porta 8765. O log continua em `/kaihen/plugins/grok-bridge/grok-bridge.log`.

Histórico de versões em [CHANGELOG.md](CHANGELOG.md).

### Compilar
devkitPro com libounce, depois `sh build.sh`.

### Situação
A 1.0.1 traz o token opcional e foi testada no 23.0.1 com kaiHEN 1.0.0. A v1.0.0 foi a primeira versão oficial. Testada no firmware 23.0.1 com kaiHEN 20261201.1:
- MCP com as 8 ferramentas (`status`, `list_files`, `read_file`, `write_file`, `delete`, `rename`, `screenshot`, `reload_module`)
- recarga do `module.elf` sem reiniciar o console
- `/audio` em tempo real, som limpo
- `/stream` e `/audio` ao mesmo tempo numa luta do Mugen-NX2, cerca de 9 fps

---
Credits / Créditos: kaiHEN, [OunceDVR](https://github.com/calbeeb/OunceDVR) (MIT). Use at your own risk / Use por sua conta e risco.
