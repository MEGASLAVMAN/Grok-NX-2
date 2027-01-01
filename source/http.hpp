// Servidor HTTP minimo do grok-bridge (POSIX; tambem compila no PC para teste).
#pragma once
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <dirent.h>
#include <strings.h>
#include <cerrno>
#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <initializer_list>

#ifndef GB_ROOT
#define GB_ROOT "sdmc:"
#endif
#ifndef GB_VERSION
#define GB_VERSION "1.0.1"
#endif
#define GB_DEFAULT_LOG "/switch/Mugen-NX2/log.txt"
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#include "guard.hpp"

namespace gb {

// fornecidos por main.cpp (ou pelo teste)
std::string statusJson();
void logLine(const char* fmt, ...);
// tira um JPEG da tela no buffer do slot (0 = /screenshot, 1 = /stream); devolve 0 ou o Result do sistema
unsigned capture(int slot, const void** data, size_t* size);
// entrega o socket a uma thread que chama streamLoop e o fecha; false se ja ha um stream
bool startStream(int fd, int fps, const std::string& query);
bool startAudio(int fd);
bool streamStopping();
void streamResume();  // libera novos streams depois de parar os atuais
void sleepMs(int ms);
// prototipo do auto-reload: mapeia e chama uma funcao gerada em tempo de execucao
std::string jitTestJson();
std::string systemJson();
bool gameRunning();  // true tambem quando nao da para saber
std::string inputJson();
// teste do grc:d (H.264 da gravacao do jogo): grava uma amostra no SD e informa o andamento
std::string grcJson();
// ajusta a captura sem reiniciar: stack < 0 e timeout <= 0 mantem o atual
void captureConfig(long stack, long timeoutMs);
// tenta varias combinacoes de captura e guarda a primeira que funcionar
std::string captureTestJson();
// sondagem experimental dos comandos 3 e 5 do caps:sc (so codigos de resposta, sem imagem)
std::string captureSharedJson(bool forceFive);
// modulo recarregavel (grok-loader)
std::string moduleLoad(const std::string& path);    // vazio = caminho padrao
std::string moduleUnload();
std::string moduleInfo();
// false = o modulo nao trata esta rota
// a resposta vai para out; quiet = nao registrar as etapas no log
bool moduleRoute(const char* method, const char* url, const char* query, char* out, size_t cap, bool quiet, int& status, const char*& type, size_t& size);

static char g_buf[0x8000];
// contadores do batimento; so a thread do servidor mexe neles
struct NetStats { unsigned requests = 0, errors = 0, restarts = 0, inARow = 0; int lastErrno = 0; };
static NetStats g_net;
// registra a falha de rede; repeticoes iguais so a cada 30 s, para nao encher o log
inline void netError(const char* what) {
    const int e = errno;
    static const char* last = nullptr;
    static int lastE = 0;
    static time_t at = 0;
    const time_t now = time(nullptr);
    g_net.errors++;
    g_net.inARow++;
    g_net.lastErrno = e;
    if (what == last && e == lastE && now - at < 30) return;
    last = what; lastE = e; at = now;
    logLine("rede: %s falhou, errno %d (%s), %u seguidas", what, e, strerror(e), g_net.inARow);
}
// resposta de modulo na thread do servidor (rotas e MCP usam a mesma)
static char g_reply[0x100000];
// medidas do ultimo segundo de stream, mostradas no /status
static volatile int g_streamMeasuredFps = 0, g_captureMs = 0;
inline long long nowMs() {
    timespec t {};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

inline bool sendAll(int fd, const void* data, size_t n) {
    const char* p = static_cast<const char*>(data);
    while (n) {
        ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
        if (w <= 0) return false;
        p += w; n -= static_cast<size_t>(w);
    }
    return true;
}
inline bool sendStr(int fd, const std::string& s) { return sendAll(fd, s.data(), s.size()); }

inline void head(int fd, const char* status, const char* type, long long len) {
    std::string h = std::string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type + "\r\nConnection: close\r\n";
    if (len >= 0) h += "Content-Length: " + std::to_string(len) + "\r\n";
    sendStr(fd, h + "\r\n");
}
inline void reply(int fd, const char* status, const std::string& json) {
    head(fd, status, "application/json", static_cast<long long>(json.size()));
    sendStr(fd, json);
}
inline std::string quote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += static_cast<char>(c); }
        else if (c < 32) { char u[8]; snprintf(u, sizeof u, "\\u%04x", c); o += u; }
        else o += static_cast<char>(c);
    }
    return o + "\"";
}
inline void fail(int fd, const char* status, const char* msg) {
    reply(fd, status, std::string("{\"ok\":false,\"error\":") + quote(msg) + "}");
}
inline std::string urlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += static_cast<char>(strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2;
        } else o += s[i];
    }
    return o;
}
inline std::string param(const std::string& query, const char* name) {
    size_t i = 0;
    while (i <= query.size()) {
        size_t e = query.find('&', i);
        if (e == std::string::npos) e = query.size();
        std::string kv = query.substr(i, e - i);
        size_t eq = kv.find('=');
        if (eq != std::string::npos && kv.compare(0, eq, name) == 0) return urlDecode(kv.substr(eq + 1));
        i = e + 1;
    }
    return "";
}
// "/a/b", "a/b" ou "sdmc:/a/b" -> caminho no cartao (acesso total)
inline std::string sdPath(std::string p) {
    if (p.compare(0, 5, "sdmc:") == 0) p.erase(0, 5);
    if (p.empty() || p[0] != '/') p.insert(0, "/");
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    return std::string(GB_ROOT) + p;
}

inline void listDir(int fd, const std::string& path) {
    std::string full = sdPath(path);
    DIR* d = opendir((full + "/").c_str());
    if (!d) return fail(fd, "404 Not Found", "pasta nao encontrada");
    head(fd, "200 OK", "application/json", -1);
    sendStr(fd, "{\"ok\":true,\"entries\":[");
    bool first = true;
    while (dirent* e = readdir(d)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat st {};
        stat((full + "/" + e->d_name).c_str(), &st);
        std::string item = first ? "" : ",";
        item += "{\"name\":" + quote(e->d_name) + ",\"dir\":" + (S_ISDIR(st.st_mode) ? "true" : "false") +
                ",\"size\":" + std::to_string(static_cast<long long>(st.st_size)) + "}";
        first = false;
        if (!sendStr(fd, item)) break;
    }
    closedir(d);
    sendStr(fd, "]}");
}

// tail > 0: so as ultimas N linhas (olha no maximo os ultimos 256 KB)
inline void getFile(int fd, const std::string& path, long tail) {
    std::string full = sdPath(path);
    struct stat st {};
    if (stat(full.c_str(), &st) != 0 || S_ISDIR(st.st_mode)) return fail(fd, "404 Not Found", "arquivo nao encontrado");
    FILE* f = fopen(full.c_str(), "rb");
    if (!f) return fail(fd, "500 Internal Server Error", "nao abriu (em uso?)");
    long size = static_cast<long>(st.st_size), start = 0;
    if (tail > 0 && size > 0) {
        long low = size > 0x40000 ? size - 0x40000 : 0, pos = size, lines = 0;
        start = low;
        while (pos > low) {
            long n = pos - low < (long)sizeof g_buf ? pos - low : (long)sizeof g_buf;
            pos -= n;
            fseek(f, pos, SEEK_SET);
            if (fread(g_buf, 1, n, f) != (size_t)n) break;
            long i = n - 1;
            for (; i >= 0; i--)
                if (g_buf[i] == '\n' && pos + i != size - 1 && ++lines == tail) break;
            if (i >= 0) { start = pos + i + 1; break; }
        }
    }
    fseek(f, start, SEEK_SET);
    head(fd, "200 OK", "application/octet-stream", size - start);
    for (long left = size - start; left > 0;) {
        size_t n = fread(g_buf, 1, left < (long)sizeof g_buf ? left : sizeof g_buf, f);
        if (!n || !sendAll(fd, g_buf, n)) break;
        left -= static_cast<long>(n);
    }
    fclose(f);
}

inline void makeParents(const std::string& full) {
    for (size_t i = strlen(GB_ROOT) + 1; (i = full.find('/', i)) != std::string::npos; i++)
        mkdir(full.substr(0, i).c_str(), 0777);
}

// troca full por tmp sem perder o antigo se algo falhar
inline bool replaceFile(const std::string& tmp, const std::string& full) {
    const std::string bak = full + ".gbbak";
    struct stat st {};
    remove(bak.c_str());
    const bool had = stat(full.c_str(), &st) == 0;
    if (had && rename(full.c_str(), bak.c_str()) != 0) return false;
    const bool ok = rename(tmp.c_str(), full.c_str()) == 0;
    if (had) { if (ok) remove(bak.c_str()); else rename(bak.c_str(), full.c_str()); }
    return ok;
}

// grava em .gbtmp e so troca quando chegou tudo; o antigo fica em .gbbak ate a troca dar certo
inline void putFile(int fd, const std::string& path, long long len, const char* extra, size_t extraLen, bool expect) {
    std::string full = sdPath(path), tmp = full + ".gbtmp";
    struct stat st {};
    if (len < 0) return fail(fd, "411 Length Required", "falta Content-Length");
    if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return fail(fd, "400 Bad Request", "destino e uma pasta");
    makeParents(full);
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return fail(fd, "500 Internal Server Error", "nao criou o arquivo");
    if (expect) sendStr(fd, "HTTP/1.1 100 Continue\r\n\r\n");
    long long got = static_cast<long long>(extraLen) < len ? static_cast<long long>(extraLen) : len;
    bool ok = !got || fwrite(extra, 1, got, f) == (size_t)got;
    while (ok && got < len) {
        ssize_t n = recv(fd, g_buf, len - got < (long long)sizeof g_buf ? len - got : sizeof g_buf, 0);
        if (n <= 0) { ok = false; break; }
        ok = fwrite(g_buf, 1, n, f) == (size_t)n;
        got += n;
    }
    ok = (fclose(f) == 0) && ok;
    ok = ok && replaceFile(tmp, full);
    if (!ok) { remove(tmp.c_str()); return fail(fd, "500 Internal Server Error", "envio incompleto ou destino em uso"); }
    logLine("gravado %s (%lld bytes)", full.c_str(), got);
    reply(fd, "200 OK", "{\"ok\":true,\"size\":" + std::to_string(got) + "}");
}

inline std::string headerValue(const std::string& h, const char* name) {
    size_t n = strlen(name), i = 0;
    while ((i = h.find("\r\n", i)) != std::string::npos) {
        i += 2;
        if (strncasecmp(h.c_str() + i, name, n) == 0 && h[i + n] == ':') {
            size_t b = h.find_first_not_of(" \t", i + n + 1), e = h.find("\r\n", i);
            return b < e ? h.substr(b, e - b) : "";
        }
    }
    return "";
}

inline std::string hex(unsigned v) { char b[16]; snprintf(b, sizeof b, "0x%X", v); return b; }
inline void captureFail(int fd, unsigned rc) {
    reply(fd, "500 Internal Server Error", "{\"ok\":false,\"error\":\"captura falhou\",\"result\":\"" + hex(rc) + "\"}");
}
inline void screenshot(int fd) {
    const void* data = nullptr;
    size_t size = 0;
    unsigned rc = capture(0, &data, &size);
    if (rc) return captureFail(fd, rc);
    head(fd, "200 OK", "image/jpeg", static_cast<long long>(size));
    sendAll(fd, data, size);
}
// MJPEG com a mesma captura do /screenshot (modulo): um quadro por vez, devagar, e para na primeira falha.
// A captura antiga (caps:sc) nunca e usada aqui.
inline void streamLoop(int fd, int fps, const std::string& query) {
    static char frame[0x100000];
    int frames = 0, total = 0;
    long long window = nowMs(), spent = 0;
    for (;;) {
        const long long start = nowMs();
        int status = 0;
        const char* type = nullptr;
        size_t size = 0;
        const bool found = !streamStopping() && moduleRoute("GET", "/screenshot", query.c_str(), frame, sizeof frame, total > 0, status, type, size);
        const long long took = nowMs() - start;
        if (!found || status != 200 || !size || strcmp(type, "image/jpeg")) {
            logLine("stream parou no quadro %d: status %d %.*s", total, status, status >= 400 ? static_cast<int>(size < 200 ? size : 200) : 0, frame);
            if (!total) fail(fd, "503 Service Unavailable", found ? "captura falhou (veja /screenshot)" : "modulo de captura nao carregado: chame /reload");
            break;
        }
        if (!total) head(fd, "200 OK", "multipart/x-mixed-replace; boundary=gbframe", -1);
        std::string part = "--gbframe\r\nContent-Type: image/jpeg\r\nContent-Length: " + std::to_string(size) + "\r\n\r\n";
        if (!sendStr(fd, part) || !sendAll(fd, frame, size) || !sendAll(fd, "\r\n", 2)) break;
        total++;
        frames++;
        spent += took;
        const long long now = nowMs();
        if (now - window >= 1000) {
            g_streamMeasuredFps = static_cast<int>(frames * 1000 / (now - window));
            g_captureMs = static_cast<int>(spent / frames);
            window = now; frames = 0; spent = 0;
        }
        // folga minima de 30 ms: cabe 10 fps (captura ~60 ms) e sobra tempo para o audio usar o modulo
        long long rest = 1000 / fps - (now - start);
        sleepMs(rest > 30 ? static_cast<int>(rest) : 30);
    }
    g_streamMeasuredFps = 0;
}

// WAV sem fim (48 kHz, 16 bits, estereo) com o som do sistema, lido do modulo; para na primeira falha
inline void audioLoop(int fd) {
    static char pcm[0x8000];
    int status = 0;
    const char* type = nullptr;
    size_t size = 0;
    const bool found = moduleRoute("GET", "/audio/open", "", pcm, sizeof pcm, false, status, type, size);
    if (!found || status != 200) {
        fail(fd, "503 Service Unavailable", found ? "audio nao abriu (veja /logs)" : "modulo sem audio: chame /reload");
        return;
    }
    static const unsigned char wav[44] = {'R','I','F','F', 0xff,0xff,0xff,0xff, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 2,0,
                                          0x80,0xbb,0,0, 0,0xee,2,0, 4,0, 16,0, 'd','a','t','a', 0xff,0xff,0xff,0xff};
    head(fd, "200 OK", "audio/wav", -1);
    bool ok = sendAll(fd, wav, sizeof wav);
    long long last = nowMs();
    while (ok && !streamStopping()) {
        if (!moduleRoute("GET", "/audio/read", "", pcm, sizeof pcm, true, status, type, size) || (status != 200 && status != 204)) {
            logLine("audio parou: status %d", status);
            break;
        }
        if (status == 200 && size) {
            ok = sendAll(fd, pcm, size);
            last = nowMs();
        } else if (nowMs() - last > 10000) {
            logLine("audio parou: 10 s sem som");
            break;
        }
        sleepMs(10);
    }
    moduleRoute("GET", "/audio/close", "", pcm, sizeof pcm, false, status, type, size);
}

#include "mcp.hpp"

// corpo do POST /mcp (ate 256 KB)
inline void mcpRequest(int fd, const std::string& h, const char* extra, size_t extraLen) {
    const std::string cl = headerValue(h, "Content-Length");
    const long long len = cl.empty() ? -1 : strtoll(cl.c_str(), nullptr, 10);
    if (len < 0) return fail(fd, "411 Length Required", "falta Content-Length");
    if (len > 0x40000) return fail(fd, "413 Content Too Large", "max 256 KB; para arquivo grande use POST /file");
    std::string body(extra, extraLen < static_cast<size_t>(len) ? extraLen : static_cast<size_t>(len));
    if (!strcasecmp(headerValue(h, "Expect").c_str(), "100-continue")) sendStr(fd, "HTTP/1.1 100 Continue\r\n\r\n");
    const long long deadline = nowMs() + 15000;
    while (body.size() < static_cast<size_t>(len)) {
        const size_t left = static_cast<size_t>(len) - body.size();
        const ssize_t n = nowMs() > deadline ? -1 : recv(fd, g_buf, left < sizeof g_buf ? left : sizeof g_buf, 0);
        if (n <= 0) return fail(fd, "400 Bad Request", "corpo incompleto");
        body.append(g_buf, n);
    }
    int status = 200;
    const std::string out = mcpHandle(body, headerValue(h, "MCP-Protocol-Version") >= "2026", status);
    head(fd, status == 200 ? "200 OK" : status == 202 ? "202 Accepted" : status == 404 ? "404 Not Found" : "400 Bad Request",
         "application/json", static_cast<long long>(out.size()));
    sendStr(fd, out);
}

// true = o socket passou para a thread do stream
inline bool handle(int fd, bool loopback = false) {
    static char req[0x2000];
    size_t used = 0;
    char* end = nullptr;
    while (!end) {
        if (used >= sizeof req - 1) return fail(fd, "431 Request Header Fields Too Large", "cabecalho grande"), false;
        ssize_t n = recv(fd, req + used, sizeof req - 1 - used, 0);
        if (n <= 0) return false;
        used += static_cast<size_t>(n);
        req[used] = 0;
        end = strstr(req, "\r\n\r\n");
    }
    std::string h(req, end + 2);
    if (!loopback && !tokenOk(headerValue(h, "X-NX2-Token")))
        return fail(fd, "401 Unauthorized", "token necessario"), false;
    size_t a = h.find(' '), b = h.find(' ', a + 1);
    if (a == std::string::npos || b == std::string::npos) return fail(fd, "400 Bad Request", "pedido invalido"), false;
    std::string method = h.substr(0, a), url = h.substr(a + 1, b - a - 1), query;
    size_t q = url.find('?');
    if (q != std::string::npos) { query = url.substr(q + 1); url.resize(q); }
    // pagina aberta num navegador nao pode mexer no console: navegadores mandam Origin / nome no Host
    std::string host = headerValue(h, "Host");
    if (!headerValue(h, "Origin").empty() || host.find_first_not_of("0123456789.:") != std::string::npos)
        return fail(fd, "403 Forbidden", "use curl ou script, pelo IP do console"), false;
    std::string path = param(query, "path");
    if (!path.empty() && secretPath(path)) return fail(fd, "403 Forbidden", "arquivo protegido"), false;
    if (method == "GET" && url == "/status") return reply(fd, "200 OK", statusJson()), false;
    if (method == "GET" && url == "/files") return listDir(fd, path.empty() ? "/" : path), false;
    if (method == "GET" && (url == "/file" || url == "/logs")) {
        if (url == "/logs" && path.empty()) path = GB_DEFAULT_LOG;
        if (path.empty()) return fail(fd, "400 Bad Request", "falta path"), false;
        return getFile(fd, path, strtol(param(query, "tail").c_str(), nullptr, 10)), false;
    }
    if (method == "GET" && url == "/reload") return reply(fd, "200 OK", moduleLoad(path)), false;
    if (method == "GET" && url == "/unload") return reply(fd, "200 OK", moduleUnload()), false;
    if (method == "GET" && url == "/module") return reply(fd, "200 OK", moduleInfo()), false;
    // diagnosticos arriscados: nunca com jogo aberto (/system/memory derrubou o jogo e foi removida). Vem antes do modulo.
    static const char* const risky[] = {"/system", "/input", "/grc-test", "/jit-test", "/capture-test"};
    bool blocked = url == "/capture-shared-test";
    for (const char* r : risky) blocked = blocked || url == r;
    if (url == "/system/memory") return fail(fd, "410 Gone", "rota removida: derrubava o jogo"), false;
    if (blocked && gameRunning()) return fail(fd, "409 Conflict", "bloqueado: ha um jogo aberto"), false;
    // /screenshot sem as linhas de etapa por quadro (com step= continua detalhado, para diagnostico)
    const bool quiet = url == "/screenshot" && param(query, "step").empty();
    // o modulo pode trocar qualquer outra rota, menos as de recuperacao (/status /file /reload /unload /module)
    if (url != "/file") {
        int status = 0;
        const char* type = nullptr;
        size_t size = 0;
        if (url.rfind("/audio/", 0) == 0) return fail(fd, "404 Not Found", "rota interna"), false;
        if (url != "/stream" && url != "/audio" && moduleRoute(method.c_str(), url.c_str(), query.c_str(), g_reply, sizeof g_reply, quiet, status, type, size)) {
            if (quiet && status >= 400) logLine("screenshot falhou: %d %.*s", status, static_cast<int>(size < 200 ? size : 200), g_reply);
            head(fd, (std::to_string(status) + (status < 400 ? " OK" : " Error")).c_str(), type, static_cast<long long>(size));
            sendAll(fd, g_reply, size);
            return false;
        }
    }
    if (method == "GET" && url == "/system") return reply(fd, "200 OK", systemJson()), false;
    if (method == "GET" && url == "/input") return reply(fd, "200 OK", inputJson()), false;
    if (method == "GET" && url == "/grc-test") return reply(fd, "200 OK", grcJson()), false;
    if (method == "GET" && url == "/jit-test") return reply(fd, "200 OK", jitTestJson()), false;
    if (method == "GET" && url == "/capture-test") return reply(fd, "200 OK", captureTestJson()), false;
    if (method == "GET" && url == "/audio") {
        if (startAudio(fd)) return true;
        return fail(fd, "503 Service Unavailable", "ja existe um /audio aberto"), false;
    }
    if (method == "GET" && url == "/screenshot") {
        std::string st = param(query, "stack"), to = param(query, "timeout");
        captureConfig(st.empty() ? -1 : strtol(st.c_str(), nullptr, 10), strtol(to.c_str(), nullptr, 10));
    }
    if (method == "GET" && url == "/screenshot") return screenshot(fd), false;
    if (method == "GET" && url == "/stream") {
        const long fps = strtol(param(query, "fps").c_str(), nullptr, 10);
        std::string q = param(query, "q");
        const std::string shot = "size=720&q=" + std::to_string(q.empty() ? 50 : strtol(q.c_str(), nullptr, 10));
        if (startStream(fd, fps <= 0 ? 2 : fps > 10 ? 10 : static_cast<int>(fps), shot)) return true;
        return fail(fd, "503 Service Unavailable", "ja existe um stream aberto"), false;
    }
    if (url == "/mcp") {
        if (method != "POST") return fail(fd, "405 Method Not Allowed", "use POST"), false;
        return mcpRequest(fd, h, end + 4, used - (end + 4 - req)), false;
    }
    if (method == "POST" && (url == "/delete" || url == "/rename")) {
        std::string error;
        const int status = url == "/delete" ? removePath(path, error) : renamePath(path, param(query, "to"), error);
        if (status == 200) return reply(fd, "200 OK", "{\"ok\":true}"), false;
        return fail(fd, status == 403 ? "403 Forbidden" : status == 404 ? "404 Not Found" : "409 Conflict", error.c_str()), false;
    }
    if (method == "POST" && url == "/file") {
        if (path.empty()) return fail(fd, "400 Bad Request", "falta path"), false;
        std::string cl = headerValue(h, "Content-Length");
        return putFile(fd, path, cl.empty() ? -1 : strtoll(cl.c_str(), nullptr, 10), end + 4,
                       used - (end + 4 - req), strcasecmp(headerValue(h, "Expect").c_str(), "100-continue") == 0), false;
    }
    fail(fd, "404 Not Found", "rota: /reload /unload /module /status /files /file /logs /delete /rename /mcp /screenshot /stream /audio /audio-test /capture-test /capture-shared-test /system /input /grc-test /jit-test");
    return false;
}

inline int listenOn(int port) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return netError("socket"), -1;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) { netError("bind"); close(s); return -1; }
    if (listen(s, 2) != 0) { netError("listen"); close(s); return -1; }
    return s;
}

// so aceita enderecos de rede local
inline bool isLan(uint32_t ip) {
    return (ip >> 24) == 10 || (ip >> 24) == 127 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8 || (ip >> 16) == 0xA9FE;
}

// false = o accept falhou
inline bool serveOne(int listener) {
    sockaddr_in peer {};
    socklen_t len = sizeof peer;
    int c = accept(listener, reinterpret_cast<sockaddr*>(&peer), &len);
    if (c < 0) return netError("accept"), false;
    g_net.requests++;
    g_net.inARow = 0;
    timeval tv { 10, 0 };
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (isLan(ntohl(peer.sin_addr.s_addr)) && allowedPeer(ntohl(peer.sin_addr.s_addr)) &&
        handle(c, (ntohl(peer.sin_addr.s_addr) >> 24) == 127)) return true;
    shutdown(c, SHUT_WR);
    close(c);
    return true;
}

}  // namespace gb
