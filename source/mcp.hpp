// Apagar/renomear no SD e MCP (JSON-RPC 2.0 por HTTP, POST /mcp). Incluido por http.hpp.
#pragma once

// ---- apagar e renomear ----
// devolve false se o caminho for a raiz, /atmosphere, /kaihen ou tiver truque para chegar neles
inline bool safePath(std::string p, std::string& full) {
    if (p.compare(0, 5, "sdmc:") == 0) p.erase(0, 5);
    if (p.find('\\') != std::string::npos || p.find(':') != std::string::npos) return false;
    std::string out;
    size_t i = 0;
    while (i < p.size()) {
        size_t e = p.find('/', i);
        if (e == std::string::npos) e = p.size();
        std::string seg = p.substr(i, e - i);
        i = e + 1;
        if (seg.empty()) continue;
        // o FAT ignora ponto/espaco no fim e maiusculas: "Atmosphere." e a mesma pasta
        if (seg.back() == '.' || seg.back() == ' ') return false;
        if (out.empty() && (seg[0] == ' ' || seg.find('~') != std::string::npos || !strcasecmp(seg.c_str(), "atmosphere") ||
                            !strcasecmp(seg.c_str(), "kaihen")))
            return false;
        out += "/" + seg;
    }
    if (out.empty() || secretPath(out)) return false;
    full = std::string(GB_ROOT) + out;
    return true;
}
constexpr const char* kProtected = "caminho protegido (raiz, /atmosphere, /kaihen) ou invalido";
// devolve o status HTTP e a mensagem de erro ("" = deu certo)
inline int removePath(const std::string& path, std::string& error) {
    std::string full;
    struct stat st {};
    if (!safePath(path, full)) return error = kProtected, 403;
    if (stat(full.c_str(), &st) != 0) return error = "nao existe", 404;
    if (S_ISDIR(st.st_mode)) {
        if (rmdir(full.c_str()) != 0) return error = "a pasta nao esta vazia ou esta em uso", 409;
    } else if (remove(full.c_str()) != 0) return error = "nao apagou (em uso?)", 409;
    logLine("apagado %s", full.c_str());
    return 200;
}
inline int renamePath(const std::string& from, const std::string& to, std::string& error) {
    std::string a, b;
    struct stat st {};
    if (!safePath(from, a) || !safePath(to, b)) return error = kProtected, 403;
    if (stat(a.c_str(), &st) != 0) return error = "origem nao existe", 404;
    if (stat(b.c_str(), &st) == 0) return error = "o destino ja existe", 409;
    if (rename(a.c_str(), b.c_str()) != 0) return error = "nao renomeou (pasta de destino existe? arquivo em uso?)", 409;
    logLine("renomeado %s -> %s", a.c_str(), b.c_str());
    return 200;
}

// ---- JSON minimo (sem excecoes) ----
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj };
    Type type = Null;
    bool boolean = false;
    std::string str;               // texto, ou o numero como veio
    std::vector<std::string> keys;  // Obj
    std::vector<Json> items;        // Obj e Arr
    const Json& at(const char* key) const {
        static const Json none;
        for (size_t i = 0; i < keys.size(); i++)
            if (keys[i] == key) return items[i];
        return none;
    }
};
struct JsonParser {
    const char *p, *end;
    int depth = 0, values = 0;
    void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; }
    bool lit(const char* s) {
        const size_t n = strlen(s);
        if (static_cast<size_t>(end - p) < n || memcmp(p, s, n)) return false;
        p += n;
        return true;
    }
    bool hex4(unsigned& v) {
        if (end - p < 4) return false;
        v = 0;
        for (int i = 0; i < 4; i++, p++) {
            if (!isxdigit(static_cast<unsigned char>(*p))) return false;
            v = v * 16 + (isdigit(static_cast<unsigned char>(*p)) ? *p - '0' : (*p | 32) - 'a' + 10);
        }
        return true;
    }
    static void utf8(std::string& o, unsigned c) {
        if (c < 0x80) o += static_cast<char>(c);
        else if (c < 0x800) { o += static_cast<char>(0xC0 | c >> 6); o += static_cast<char>(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += static_cast<char>(0xE0 | c >> 12); o += static_cast<char>(0x80 | (c >> 6 & 63)); o += static_cast<char>(0x80 | (c & 63)); }
        else { o += static_cast<char>(0xF0 | c >> 18); o += static_cast<char>(0x80 | (c >> 12 & 63)); o += static_cast<char>(0x80 | (c >> 6 & 63)); o += static_cast<char>(0x80 | (c & 63)); }
    }
    bool text(std::string& o) {
        if (p >= end || *p != '"') return false;
        for (p++; p < end; ) {
            const unsigned char c = *p++;
            if (c == '"') return true;
            if (c < 32) return false;
            if (c != '\\') { o += static_cast<char>(c); continue; }
            if (p >= end) return false;
            const char e = *p++;
            if (e == '"' || e == '\\' || e == '/') o += e;
            else if (e == 'n') o += '\n';
            else if (e == 't') o += '\t';
            else if (e == 'r') o += '\r';
            else if (e == 'b') o += '\b';
            else if (e == 'f') o += '\f';
            else if (e == 'u') {
                unsigned u = 0, low = 0;
                if (!hex4(u)) return false;
                if (u >= 0xD800 && u < 0xDC00) {
                    if (!lit("\\u") || !hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                    u = 0x10000 + ((u - 0xD800) << 10) + (low - 0xDC00);
                }
                if (!u) return false;  // um NUL cortaria nomes de arquivo
                utf8(o, u);
            } else return false;
        }
        return false;
    }
    bool value(Json& v) {
        ws();
        if (p >= end || ++values > 2000) return false;
        if (*p == '"') { v.type = Json::Str; return text(v.str); }
        if (*p == '{' || *p == '[') {
            const bool obj = *p++ == '{';
            v.type = obj ? Json::Obj : Json::Arr;
            if (++depth > 24) return false;
            ws();
            if (p < end && *p == (obj ? '}' : ']')) { p++; depth--; return true; }
            for (;;) {
                if (obj) {
                    std::string k;
                    ws();
                    if (!text(k)) return false;
                    ws();
                    if (p >= end || *p++ != ':') return false;
                    v.keys.push_back(k);
                }
                v.items.emplace_back();
                if (!value(v.items.back())) return false;
                ws();
                if (p >= end) return false;
                if (*p == ',') { p++; continue; }
                if (*p++ != (obj ? '}' : ']')) return false;
                depth--;
                return true;
            }
        }
        if (lit("true")) { v.type = Json::Bool; v.boolean = true; return true; }
        if (lit("false")) { v.type = Json::Bool; return true; }
        if (lit("null")) return true;
        const char* s = p;
        while (p < end && (isdigit(static_cast<unsigned char>(*p)) || strchr("+-.eE", *p)) && *p) p++;
        v.type = Json::Num;
        v.str.assign(s, p);
        return p > s;
    }
};

inline std::string base64(const char* d, size_t n) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    o.reserve((n + 2) / 3 * 4);
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = static_cast<unsigned char>(d[i]) << 16;
        if (i + 1 < n) v |= static_cast<unsigned char>(d[i + 1]) << 8;
        if (i + 2 < n) v |= static_cast<unsigned char>(d[i + 2]);
        o += t[v >> 18];
        o += t[v >> 12 & 63];
        o += i + 1 < n ? t[v >> 6 & 63] : '=';
        o += i + 2 < n ? t[v & 63] : '=';
    }
    return o;
}
inline bool unbase64(const std::string& s, std::string& o) {
    unsigned v = 0;
    int bits = 0;
    for (char c : s) {
        if (c == '=' || c == '\r' || c == '\n') continue;
        const int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (d < 0) return false;
        v = v << 6 | d;
        if ((bits += 6) >= 8) { bits -= 8; o += static_cast<char>(v >> bits); }
    }
    return true;
}
inline bool validUtf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = s[i];
        const int n = c < 0x80 ? (c ? 0 : -1) : c >= 0xC2 && c <= 0xDF ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : -1;
        if (n < 0 || i + n >= s.size()) return false;
        for (int k = 1; k <= n; k++)
            if ((s[i + k] & 0xC0) != 0x80) return false;
        const unsigned char d = n ? s[i + 1] : 0;
        if ((c == 0xE0 && d < 0xA0) || (c == 0xED && d > 0x9F) || (c == 0xF0 && d < 0x90) || (c == 0xF4 && d > 0x8F)) return false;
        i += n + 1;
    }
    return true;
}

// ---- ferramentas MCP ----
#define GB_STR "{\"type\":\"string\"}"
#define GB_TOOL(name, desc, props, req) \
    "{\"name\":\"" name "\",\"description\":\"" desc "\",\"inputSchema\":{\"type\":\"object\",\"properties\":{" props "},\"required\":[" req "]}}"
constexpr const char* kTools =
    "[" GB_TOOL("status", "Status of the plugin and the console", "", "") ","
    GB_TOOL("list_files", "List a folder on the SD card", "\"path\":" GB_STR, "") ","
    GB_TOOL("read_file", "Read an SD file (up to 64 KB; offset for more). Binary comes back as base64", "\"path\":" GB_STR ",\"offset\":{\"type\":\"integer\"}", "\"path\"") ","
    GB_TOOL("write_file", "Create or overwrite an SD file with text, or base64 for binary", "\"path\":" GB_STR ",\"text\":" GB_STR ",\"base64\":" GB_STR, "\"path\"") ","
    GB_TOOL("delete", "Delete a file or an EMPTY folder. Root, /atmosphere and /kaihen are protected", "\"path\":" GB_STR, "\"path\"") ","
    GB_TOOL("rename", "Rename or move; never overwrites", "\"path\":" GB_STR ",\"to\":" GB_STR, "\"path\",\"to\"") ","
    GB_TOOL("screenshot", "720p JPEG of the screen (call reload_module once first)", "", "") ","
    GB_TOOL("reload_module", "Load the screen capture module from its default path", "", "") "]";

inline std::string textResult(const std::string& text, bool error) {
    return "{\"resultType\":\"complete\",\"content\":[{\"type\":\"text\",\"text\":" + quote(text) + "}],\"isError\":" + (error ? "true" : "false") + "}";
}

inline std::string callTool(const std::string& name, const Json& a) {
    const std::string path = a.at("path").str;
    std::string error;
    if (name == "status") return textResult(statusJson(), false);
    if (name == "reload_module") return textResult(moduleLoad(""), false);
    if (name == "delete") return removePath(path, error) == 200 ? textResult("apagado", false) : textResult(error, true);
    if (name == "rename") return renamePath(path, a.at("to").str, error) == 200 ? textResult("renomeado", false) : textResult(error, true);
    if (!path.empty() && secretPath(path)) return textResult("arquivo protegido", true);
    if (name == "list_files") {
        const std::string full = sdPath(path.empty() ? "/" : path);
        DIR* d = opendir((full + "/").c_str());
        if (!d) return textResult("pasta nao encontrada", true);
        std::string out;
        int n = 0;
        while (dirent* e = readdir(d)) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            if (++n > 500) { out += "... (lista cortada em 500)\n"; break; }
            struct stat st {};
            stat((full + "/" + e->d_name).c_str(), &st);
            out += S_ISDIR(st.st_mode) ? std::string(e->d_name) + "/\n" : std::string(e->d_name) + "  " + std::to_string(static_cast<long long>(st.st_size)) + "\n";
        }
        closedir(d);
        return textResult(out.empty() ? "(vazia)" : out, false);
    }
    if (name == "read_file") {
        const std::string full = sdPath(path);
        struct stat st {};
        if (path.empty() || stat(full.c_str(), &st) != 0 || S_ISDIR(st.st_mode)) return textResult("arquivo nao encontrado", true);
        FILE* f = fopen(full.c_str(), "rb");
        if (!f) return textResult("nao abriu (em uso?)", true);
        const long offset = strtol(a.at("offset").str.c_str(), nullptr, 10);
        std::string data(0x10000, 0);
        fseek(f, offset > 0 ? offset : 0, SEEK_SET);
        data.resize(fread(&data[0], 1, data.size(), f));
        fclose(f);
        const bool text = validUtf8(data);
        std::string note = "size=" + std::to_string(static_cast<long long>(st.st_size)) + " offset=" + std::to_string(offset > 0 ? offset : 0) +
                           " lidos=" + std::to_string(data.size()) + (text ? "" : " (base64)") + "\n";
        return textResult(note + (text ? data : base64(data.data(), data.size())), false);
    }
    if (name == "write_file") {
        const Json &t = a.at("text"), &b = a.at("base64");
        std::string data;
        if (path.empty() || (t.type != Json::Str && b.type != Json::Str)) return textResult("informe path e text ou base64", true);
        if (t.type == Json::Str) data = t.str;
        else if (!unbase64(b.str, data)) return textResult("base64 invalido", true);
        const std::string full = sdPath(path), tmp = full + ".gbtmp";
        struct stat st {};
        if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return textResult("destino e uma pasta", true);
        makeParents(full);
        FILE* f = fopen(tmp.c_str(), "wb");
        if (!f) return textResult("nao criou o arquivo", true);
        bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
        ok = (fclose(f) == 0) && ok;
        if (!ok || !replaceFile(tmp, full)) { remove(tmp.c_str()); return textResult("nao gravou (destino em uso?)", true); }
        logLine("gravado %s (%u bytes)", full.c_str(), static_cast<unsigned>(data.size()));
        return textResult("gravado " + std::to_string(data.size()) + " bytes", false);
    }
    if (name == "screenshot") {
        int status = 0;
        const char* type = nullptr;
        size_t size = 0;
        if (!moduleRoute("GET", "/screenshot", "size=720&q=60", g_reply, sizeof g_reply, true, status, type, size))
            return textResult("modulo de captura nao carregado: chame reload_module", true);
        if (status != 200 || !size) return textResult("captura falhou: " + std::string(g_reply, size < 300 ? size : 300), true);
        return "{\"resultType\":\"complete\",\"content\":[{\"type\":\"image\",\"mimeType\":\"image/jpeg\",\"data\":\"" + base64(g_reply, size) + "\"}],\"isError\":false}";
    }
    return "";
}

// devolve o corpo da resposta ("" = notificacao, responder 202) e o status HTTP
inline std::string mcpHandle(const std::string& body, bool newClient, int& http) {
    Json req;
    JsonParser parser{body.data(), body.data() + body.size()};
    const bool parsed = parser.value(req);
    parser.ws();
    http = 200;
    auto error = [](const std::string& id, int code, const char* msg) {
        return "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"error\":{\"code\":" + std::to_string(code) + ",\"message\":\"" + msg + "\"}}";
    };
    if (!parsed || parser.p != parser.end) return http = 400, error("null", -32700, "parse error");
    const Json &idv = req.at("id"), &method = req.at("method");
    if (req.type != Json::Obj || method.type != Json::Str) return http = 400, error("null", -32600, "invalid request");
    if (idv.type == Json::Null) { http = 202; return ""; }
    const std::string id = idv.type == Json::Str ? quote(idv.str) : idv.type == Json::Num && idv.str.find_first_not_of("0123456789-.") == std::string::npos ? idv.str : "null";
    const std::string& m = method.str;
    const Json& params = req.at("params");
    const std::string info = "{\"name\":\"grok-nx-2\",\"version\":\"" GB_VERSION "\"}";
    std::string result;
    if (m == "initialize") {
        std::string v = params.at("protocolVersion").str;
        if (v != "2025-11-25" && v != "2025-06-18" && v != "2025-03-26" && v != "2024-11-05") v = "2025-11-25";
        result = "{\"protocolVersion\":\"" + v + "\",\"capabilities\":{\"tools\":{}},\"serverInfo\":" + info + "}";
    } else if (m == "server/discover") {
        result = "{\"resultType\":\"complete\",\"supportedVersions\":[\"2026-07-28\"],\"capabilities\":{\"tools\":{}},\"ttlMs\":0,\"cacheScope\":\"private\",\"_meta\":{\"io.modelcontextprotocol/serverInfo\":" + info + "}}";
    } else if (m == "ping") {
        result = "{\"resultType\":\"complete\"}";
    } else if (m == "tools/list") {
        result = std::string("{\"resultType\":\"complete\",\"tools\":") + kTools + ",\"ttlMs\":0,\"cacheScope\":\"private\"}";
    } else if (m == "tools/call") {
        result = callTool(params.at("name").str, params.at("arguments"));
        if (result.empty()) return error(id, -32602, "unknown tool");
    } else {
        http = newClient ? 404 : 200;
        return error(id, -32601, "method not found");
    }
    return "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":" + result + "}";
}
