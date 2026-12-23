# Grok NX 2

[English](#english) · [Português](#português)

## English

A kaiHEN plugin for Nintendo Switch 2 that lets AI assistants (Grok, Claude) and scripts reach the console over the local network, even while a game is running.

> **Security warning:** there is **no password**. Any device on your local network can read and **write** files on the SD card and load code modules. Use it only on a network you trust, never expose port 8765 to the internet, and remove the plugin when you are not using it.

### Routes (HTTP, port 8765, by IP)
| Route | What it does |
|---|---|
| `GET /status` | plugin and console status |
| `GET /files`, `GET /file?path=`, `POST /file?path=` | list, download and upload SD files |
| `GET /reload`, `/unload`, `/module` | swap the capture module without rebooting |
| `GET /screenshot?size=720&q=70` | JPEG screenshot |
| `GET /stream?fps=N&q=N` | MJPEG live view, 720p, default 2 fps, up to 10 |
| `GET /audio-test?step=1..8` | step-by-step audio capture test |
| `GET /audio` | game sound as WAV, 48 kHz 16-bit stereo (experimental) |
| `GET /logs` | log file |

Video and audio use separate connections, so they are not guaranteed to be in sync. Call `/reload` once before using screenshot, stream or audio. Requests from web pages (with `Origin`) are refused. Risky diagnostic routes answer 409 while a game is running.

### Install
1. Copy `grok-loader.nso` to `/kaihen/plugins/grok-loader.nso`.
2. Copy `module.elf` to `/kaihen/grok/module.elf`.
3. Reboot the Switch and run kaiHEN.

### Build
devkitPro with libounce, then `sh build.sh`.

### Status
v0.3.5 is a **pre-release**: not yet tested on a console. Screenshot and live view were tested up to v0.3.3 (5 fps during a match). Audio and 10 fps are untested.

## Português

Plugin para kaiHEN no Nintendo Switch 2 que dá a assistentes de IA (Grok, Claude) e scripts acesso ao console pela rede local, inclusive com jogo aberto.

> **Aviso de segurança:** **não há senha**. Qualquer aparelho da sua rede local pode ler e **gravar** arquivos no cartão SD e carregar módulos de código. Use só em rede de confiança, nunca abra a porta 8765 para a internet e remova o plugin quando não estiver usando.

### Rotas (HTTP, porta 8765, pelo IP)
| Rota | O que faz |
|---|---|
| `GET /status` | situação do plugin e do console |
| `GET /files`, `GET /file?path=`, `POST /file?path=` | listar, baixar e enviar arquivos do SD |
| `GET /reload`, `/unload`, `/module` | trocar o módulo de captura sem reiniciar |
| `GET /screenshot?size=720&q=70` | print em JPEG |
| `GET /stream?fps=N&q=N` | ao vivo MJPEG 720p, padrão 2 fps, até 10 |
| `GET /audio-test?step=1..8` | teste do som por etapas |
| `GET /audio` | som do jogo em WAV 48 kHz 16 bits estéreo (experimental) |
| `GET /logs` | arquivo de log |

Imagem e som vão em conexões separadas, então a sincronia não é garantida. Chame `/reload` uma vez antes de usar print, ao vivo ou som. Pedidos de páginas web (com `Origin`) são recusados. Rotas de diagnóstico arriscadas respondem 409 com jogo aberto.

### Instalação
1. Copie `grok-loader.nso` para `/kaihen/plugins/grok-loader.nso`.
2. Copie `module.elf` para `/kaihen/grok/module.elf`.
3. Reinicie o Switch e rode o kaiHEN.

### Compilar
devkitPro com libounce, depois `sh build.sh`.

### Situação
A v0.3.5 é **pré-lançamento**: ainda não testada no console. Print e ao vivo foram testados até a v0.3.3 (5 fps numa luta). Som e 10 fps não foram testados.

---
Credits / Créditos: kaiHEN, [OunceDVR](https://github.com/calbeeb/OunceDVR) (MIT). Use at your own risk / Use por sua conta e risco.
