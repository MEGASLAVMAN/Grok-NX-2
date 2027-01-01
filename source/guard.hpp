// Quem pode falar com a porta 8765 e que arquivos nunca saem por ela.
#pragma once
#include <arpa/inet.h>
#include <strings.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

#ifndef GB_IPS_FILE
#define GB_IPS_FILE GB_ROOT "/config/grok-nx2/ips.txt"
#endif

namespace gb {

// o proprio console sempre; os outros so se estiverem na lista (um IP por linha).
// Sem lista (ou vazia), vale como antes: a rede local toda.
inline bool allowedPeer(unsigned host) {
    if ((host >> 24) == 127) return true;
    FILE* f = fopen(GB_IPS_FILE, "r");
    if (!f) return true;
    char line[64];
    bool any = false, ok = false;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, " \t\r\n#")] = 0;
        in_addr a{};
        if (!line[0] || inet_pton(AF_INET, line, &a) != 1) continue;
        any = true;
        if (ntohl(a.s_addr) == host) ok = true;
    }
    fclose(f);
    return ok || !any;
}

// Com nx2.token no cartao, quem vem da rede manda o cabecalho X-NX2-Token.
// Sem o arquivo, vale como antes. Arquivo estragado: nega (conserta-se pelo FTP do LinkPC).
#ifndef GB_TOKEN_FILE
#define GB_TOKEN_FILE GB_ROOT "/config/grok-nx2/nx2.token"
#endif
inline bool tokenOk(const std::string& value) {
    FILE* f = fopen(GB_TOKEN_FILE, "rb");
    if (!f) return errno == ENOENT;
    char key[66] = {};
    const size_t n = fread(key, 1, sizeof key, f);
    fclose(f);
    if (n != 64 || value.size() != 64) return false;
    unsigned diff = 0;
    for (size_t i = 0; i < 64; ++i) diff |= static_cast<unsigned char>(key[i] ^ value[i]);
    return diff == 0;
}

// senhas, tokens e chaves: nem ler, nem gravar, apagar ou renomear pela porta
inline bool secretPath(std::string p) {
    while (!p.empty() && (p.back() == '/' || p.back() == '.' || p.back() == ' ')) p.pop_back();
    const size_t cut = p.find_last_of("/:");
    const std::string name = cut == std::string::npos ? p : p.substr(cut + 1);
    if (name.find('~') != std::string::npos) return true;   // nome curto do FAT
    for (const char* s : {"nx2.token", "servidor.json", "github.token", "prod.keys", "title.keys", "switchrpc_token"}) {
        const size_t n = strlen(s);
        // cobre tambem as copias (.bak, .old, .gbbak) do mesmo arquivo
        if (strncasecmp(name.c_str(), s, n) == 0) return true;
    }
    return false;
}

}  // namespace gb
