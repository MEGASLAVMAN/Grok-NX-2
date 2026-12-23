// Modulo de exemplo: GET /hello
#include "gb_module.h"
#include <cstring>
#include <cstdio>

static int g_calls = 0;
static const char* g_words[] = {"ola", "mundo"};  // exercita relocacoes

GB_EXPORT int gb_module_init(void) { gb_log("modulo de exemplo carregado"); return 0; }
GB_EXPORT void gb_module_exit(void) { gb_log("modulo de exemplo descarregado"); }
GB_EXPORT int gb_module_handle(GbRequest* r) {
    if (strcmp(r->path, "/hello")) return 0;
    int n = snprintf(r->out, r->cap, "{\"ok\":true,\"msg\":\"%s %s\",\"calls\":%d}", g_words[0], g_words[1], ++g_calls);
    r->len = n > 0 && static_cast<size_t>(n) < r->cap ? n : 0;
    return 200;
}
