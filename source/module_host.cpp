// Carrega, troca e descarrega o modulo recarregavel usando o RO do kaiHEN (65019, 65017, 65011).
// Nada e carregado sozinho no boot: se um modulo derrubar o plugin, reiniciar volta ao carregador limpo.
#include <switch.h>
#include <malloc.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "module_loader.hpp"
#include "../module/gb_module.h"

#define GB_MODULE_DEFAULT "sdmc:/kaihen/grok/module.elf"
constexpr size_t kMaxModule = 0x80000;

namespace gb { void logLine(const char* fmt, ...); }
extern "C" const gbm::Export g_gbExports[];
extern "C" const u64 g_gbExportCount;
namespace {
struct Loaded {
    void* source = nullptr;
    u8* dest = nullptr;
    VirtmemReservation* reservation = nullptr;
    gbm::Image img;
};
Loaded g_mod;
Service g_ro;
bool g_roReady = false;
unsigned g_loads = 0;
RMutex g_lock;  // o stream roda em outra thread: modulo so e usado ou trocado por uma de cada vez
volatile bool g_quiet = false;
struct Lock { Lock() { rmutexLock(&g_lock); } ~Lock() { rmutexUnlock(&g_lock); } };

Result openRo() {
    if (g_roReady) return 0;
    Result rc = smGetService(&g_ro, "ldr:ro");
    if (R_FAILED(rc)) return rc;
    const u64 pid = 0;
    rc = serviceDispatchIn(&g_ro, 65019, pid, .in_send_pid = true, .in_num_handles = 1, .in_handles = {CUR_PROCESS_HANDLE});
    if (R_FAILED(rc)) serviceClose(&g_ro);
    else g_roReady = true;
    return rc;
}

void release(Loaded& m) {
    if (!m.dest) return;
    const struct { u64 pid, destination, source, size; } un = {0, (u64)m.dest, (u64)m.source, m.img.size};
    Result rc = serviceDispatchIn(&g_ro, 65011, un, .in_send_pid = true);
    if (R_SUCCEEDED(rc)) {
        virtmemLock();
        virtmemRemoveReservation(m.reservation);
        virtmemUnlock();
        free(m.source);
    } else {
        gb::logLine("modulo: unmap falhou 0x%X", rc);  // as paginas continuam presas
    }
    m = Loaded();
}

std::string jsonText(const std::string& s) {
    std::string o;
    for (unsigned char c : s) o += (c == '"' || c == '\\' || c < 32) ? '_' : static_cast<char>(c);
    return o;
}
std::string failure(const std::string& why, Result rc = 0) {
    char code[16];
    snprintf(code, sizeof code, "0x%X", rc);
    gb::logLine("modulo: falhou: %s %s", why.c_str(), code);
    return "{\"ok\":false,\"error\":\"" + jsonText(why) + "\",\"result\":\"" + code + "\",\"previous_kept\":" +
           (g_mod.dest ? "true" : "false") + "}";
}
}  // namespace

GB_EXPORT void gb_log(const char* text) {
    if (!g_quiet || strstr(text, "AVISO")) gb::logLine("modulo: %s", text);
}

namespace gb {
std::string moduleInfo() {
    char out[200];
    snprintf(out, sizeof out, "{\"ok\":true,\"loaded\":%s,\"size\":%llu,\"loads\":%u,\"exports\":%llu}",
             g_mod.dest ? "true" : "false", (unsigned long long)g_mod.img.size, g_loads, (unsigned long long)g_gbExportCount);
    return out;
}

std::string moduleUnload() {
    Lock lock;
    if (g_mod.dest && g_mod.img.stop != gbm::kNone) reinterpret_cast<void (*)()>(g_mod.dest + g_mod.img.stop)();
    release(g_mod);
    return moduleInfo();
}

// o modulo novo so substitui o antigo depois de mapeado e iniciado
std::string moduleLoad(const std::string& path) {
    Lock lock;
    std::string file = path.empty() ? GB_MODULE_DEFAULT : "sdmc:" + path;
    FILE* f = fopen(file.c_str(), "rb");
    if (!f) return failure("arquivo nao encontrado");
    u8* raw = static_cast<u8*>(malloc(kMaxModule + 1));
    size_t n = raw ? fread(raw, 1, kMaxModule + 1, f) : 0;
    fclose(f);
    Loaded m;
    std::string err;
    Result rc = 0;
    const u64 size = n && n <= kMaxModule ? gbm::measure(raw, n) : 0;
    if (!size || size > kMaxModule) { free(raw); return failure("modulo invalido ou maior que 512 KB"); }
    if (R_FAILED(rc = openRo())) { free(raw); return failure("ldr:ro", rc); }
    m.source = memalign(gbm::kPage, size);
    if (!m.source) { free(raw); return failure("sem memoria"); }
    virtmemLock();
    m.dest = static_cast<u8*>(virtmemFindCodeMemory(size, 0));
    if (m.dest) m.reservation = virtmemAddReservation(m.dest, size);
    virtmemUnlock();
    if (!m.dest || !m.reservation) err = "sem endereco livre";
    else err = gbm::load(raw, n, static_cast<uint8_t*>(m.source), (u64)m.dest, g_gbExports, g_gbExportCount, m.img);
    free(raw);
    if (err.empty()) {
        armDCacheFlush(m.source, size);
        const struct { u64 pid, destination, source, size, count; } in = {0, (u64)m.dest, (u64)m.source, size, m.img.count};
        rc = serviceDispatchIn(&g_ro, 65017, in, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
                               .buffers = {{m.img.ranges, m.img.count * sizeof(gbm::Range)}}, .in_send_pid = true);
        if (R_FAILED(rc)) err = "mapear";
    }
    if (!err.empty()) {
        if (m.reservation) { virtmemLock(); virtmemRemoveReservation(m.reservation); virtmemUnlock(); }
        free(m.source);
        return failure(err, rc);
    }
    armICacheInvalidate(m.dest, size);
    logLine("modulo: mapeado em %p, iniciando", m.dest);
    const u64* init = reinterpret_cast<const u64*>(m.dest + m.img.init);
    for (u64 i = 0; i < m.img.initSize / 8; i++)
        if (init[i]) reinterpret_cast<void (*)()>(init[i])();
    if (m.img.start != gbm::kNone) {
        int r = reinterpret_cast<int (*)()>(m.dest + m.img.start)();
        if (r) { release(m); return failure("gb_module_init devolveu " + std::to_string(r)); }
    }
    moduleUnload();
    g_mod = m;
    g_loads++;
    return moduleInfo();
}

bool moduleRoute(const char* method, const char* url, const char* query, char* out, size_t cap, bool quiet, int& status, const char*& type, size_t& size) {
    Lock lock;
    if (!g_mod.dest) return false;
    GbRequest r = {method, url, query, out, cap, 0, "application/json"};
    g_quiet = quiet;
    status = reinterpret_cast<int (*)(GbRequest*)>(g_mod.dest + g_mod.img.handle)(&r);
    g_quiet = false;
    if (!status) return false;
    // o tipo aponta para dentro do modulo, que pode ser trocado depois: copia para texto fixo
    type = r.type && !strcmp(r.type, "image/jpeg") ? "image/jpeg" : r.type && !strcmp(r.type, "text/plain") ? "text/plain" : "application/json";
    size = r.len <= cap ? r.len : 0;
    return true;
}
}  // namespace gb
