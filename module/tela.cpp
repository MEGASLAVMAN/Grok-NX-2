// Modulo de captura: GET /screenshot[?size=720|1080&q=70&step=1..7]
// Sequencia gsv:t + vi2 adaptada do OunceDVR (MIT, ver module/ounce). Abre, tira um quadro e fecha tudo.
// step=N para depois da etapa N e libera tudo, para testar no console aos poucos.
#include <switch.h>
#include <malloc.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define _Static_assert static_assert
#include "ounce/poc_tipc.h"
#include "tela_imagem.h"
#include "gb_module.h"

namespace {
constexpr u32 kSlots = 3, kBitmap = 0x1000;

void logf(const char* what, Result rc = 0, u32 ipc = 0) {
    char t[128];
    snprintf(t, sizeof t, "tela: %s rc=0x%X ipc=0x%X", what, rc, ipc);
    gb_log(t);
}

#include "ounce/s2_audio.h"

struct Fail { const char* what; u32 rc, ipc; };

struct Capture {
    Handle root = INVALID_HANDLE, user = INVALID_HANDLE, quick = INVALID_HANDLE, done = INVALID_HANDLE;
    Handle vi2 = INVALID_HANDLE, release = INVALID_HANDLE, tmemUser = INVALID_HANDLE;
    Handle tmem[kSlots] = {INVALID_HANDLE, INVALID_HANDLE, INVALID_HANDLE};
    u8 *userBuf = nullptr, *surf[kSlots] = {}, *bitmap = nullptr;
    u32 pool[kSlots] = {}, surfId[kSlots] = {};
    u32 w = 1920, h = 1080, stride = 0;
    size_t uvOffset = 0;
    bool opened = false, target = false, stream = false;
    Fail fail = {nullptr, 0, 0};
};

// envia e confere; parse devolve o codigo IPC
template <class P> bool send(Capture& c, Handle h, const char* what, P parse) {
    Result rc = svcSendSyncRequest(h);
    u32 ipc = R_SUCCEEDED(rc) ? parse() : 0;
    if (R_FAILED(rc) || ipc) { c.fail = {what, rc, ipc}; return false; }
    return true;
}
bool bad(Capture& c, const char* what, u32 rc = 0) { c.fail = {what, rc, 0}; return false; }

bool waitFence(Capture& c, void* tls, const PocSyncFence& f) {
    if (!f.syncpt_id_inv) return true;
    u64 cur = 0;
    auto read = [&] {
        poc_pack_quick_read_syncpt(tls, f.syncpt_id_inv);
        return send(c, c.quick, "syncpt 0x77", [&] { return poc_parse_quick_read_syncpt(tls, &cur); });
    };
    auto reached = [&] { return static_cast<s32>(static_cast<u32>(cur) - static_cast<u32>(f.threshold)) >= 0; };
    if (!read()) return false;
    if (reached()) return true;
    svcResetSignal(c.done);
    poc_pack_quick_wait_fence(tls, 0, &f);
    if (!send(c, c.quick, "syncpt 0xd9", [&] { return poc_parse_result(tls); })) return false;
    if (!read()) return false;
    Result rc = 0;
    if (!reached()) rc = svcWaitSynchronizationSingle(c.done, 1000000000ULL);
    svcResetSignal(c.done);
    return R_SUCCEEDED(rc) ? true : bad(c, "espera do quadro", rc);
}

// captura um quadro no slot dado
bool grab(Capture& c, void* tls, u8 slot) {
    PocVi2CaptureRequest req = {};
    req.surface_id = c.surfId[slot];
    req.target_buf_slot = slot;
    req.target_id = 1;
    PocSyncFence fence = {};
    poc_pack_vi2_queue_capture(tls, POC_VI2_FOURCC_TRA1, &req);
    if (!send(c, c.vi2, "vi2 0x84", [&] { return poc_parse_fence_reply(tls, &fence); })) return false;
    if (!waitFence(c, tls, fence)) return false;
    PocVi2CaptureFrameInfo info = {};
    poc_pack_vi2_get_frame_info(tls, 1, slot);
    if (!send(c, c.vi2, "vi2 0x93", [&] { return poc_parse_vi2_frame_info(tls, &info); })) return false;
    if (info.capture_result) return bad(c, "resultado do quadro", info.capture_result);
    if (R_SUCCEEDED(svcWaitSynchronizationSingle(c.release, 0))) {
        svcResetSignal(c.release);
        poc_pack_vi2_drain_release(tls, c.bitmap, 0x80);
        svcSendSyncRequest(c.vi2);
    }
    return true;
}

bool run(Capture& c, int last) {
    void* tls = armGetTls();
    u64 cookie = 0, qSize = 0, qAlign = 0;
    u32 n = 0;
    auto result = [&] { return poc_parse_result(tls); };
    auto handle = [&](Handle* h) { return [=] { return poc_parse_handle_reply(tls, h); }; };
    auto number = [&](u32* v) { return [=] { return poc_parse_u32_reply(tls, v); }; };
#define STEP(k, name) do { logf("etapa " #k " ok: " name); if (last == k) return true; } while (0)

    logf("abrindo gsv:t");
    Result rc = smGetServiceOriginal(&c.root, smEncodeName(POC_GSV_T_SERVICE));
    if (R_FAILED(rc)) { c.root = INVALID_HANDLE; return bad(c, "sm gsv:t", rc); }
    STEP(1, "servico gsv:t");

    poc_pack_gsv_t_open(tls, POC_GSV3_POOL_SELECTOR, POC_GSV_T_PARAM5_FULL);
    if (!send(c, c.root, "gsv:t 0x11", [&] { return poc_parse_gsv_t_open(tls, &c.user, &cookie); })) return false;
    STEP(2, "sessao de usuario");

    c.userBuf = static_cast<u8*>(memalign(0x1000, POC_USER_TMEM_SIZE));
    if (!c.userBuf) return bad(c, "sem memoria (usuario)");
    memset(c.userBuf, 0, POC_USER_TMEM_SIZE);
    rc = svcCreateTransferMemory(&c.tmemUser, c.userBuf, POC_USER_TMEM_SIZE, Perm_None);
    if (R_FAILED(rc)) return bad(c, "tmem usuario", rc);
    poc_pack_user_init(tls, POC_CUR_PROCESS_HANDLE, c.tmemUser, cookie, POC_USER_TMEM_SIZE);
    if (!send(c, c.user, "init 0x12", result)) return false;
    poc_pack_user_bind_proc(tls, POC_CUR_PROCESS_HANDLE);
    if (!send(c, c.user, "bind 0x1b", result)) return false;
    STEP(3, "usuario iniciado");

    poc_pack_cmd0(tls, 0xda);
    if (!send(c, c.user, "0xda", handle(&c.quick))) return false;
    poc_pack_cmd0(tls, 0x11);
    if (!send(c, c.quick, "quick 0x11", number(&n)) || !n) return n ? false : bad(c, "sem waiters");
    poc_pack_cmd_u32(tls, 0x25, 1);
    if (!send(c, c.quick, "quick 0x25", result)) return false;
    poc_pack_cmd_u32(tls, 0x26, 0);
    if (!send(c, c.quick, "quick 0x26", handle(&c.done))) return false;
    STEP(4, "sincronismo");

    poc_pack_cmd_u32(tls, 0x332, POC_VI2_ROLE_TRA1);
    if (!send(c, c.user, "0x332 vi2", handle(&c.vi2))) return false;
    c.opened = true;
    STEP(5, "sessao vi2");

    PocSurfaceDesc desc;
    auto query = [&] {
        poc_surface_desc_init_nv12(&desc, c.w, c.h);
        poc_pack_0083_query_nv12_size(tls, &desc, 1);
        return send(c, c.user, "0x38b tamanho", [&] { return poc_parse_query_surface_size(tls, &qSize, &qAlign); }) && qSize;
    };
    if (!query()) {
        c.w = 1280;
        c.h = 720;
        c.fail = {nullptr, 0, 0};
        if (!query()) return c.fail.what ? false : bad(c, "tamanho zero");
    }
    const size_t align = qAlign > 0x1000 ? qAlign : 0x1000;
    const size_t size = (qSize + align - 1) & ~(align - 1);
    c.stride = (c.w + 0xff) & ~0xffu;
    c.uvOffset = (static_cast<size_t>(c.stride) * ((c.h + 3) & ~3u) + 0x3ff) & ~static_cast<size_t>(0x3ff);
    if (c.uvOffset + static_cast<size_t>(c.stride) * (((c.h >> 1) + 3) & ~3u) > qSize) return bad(c, "layout NV12 maior que a superficie");
    for (u32 i = 0; i < kSlots; i++) {
        c.surf[i] = static_cast<u8*>(memalign(align, size));
        if (!c.surf[i]) return bad(c, "sem memoria (superficie)");
        memset(c.surf[i], 0, size);
        rc = svcCreateTransferMemory(&c.tmem[i], c.surf[i], size, Perm_Rw);
        if (R_FAILED(rc)) return bad(c, "tmem superficie", rc);
        poc_pack_alloc_mempool(tls, 3, size);
        if (!send(c, c.user, "0x7f mempool", number(&c.pool[i]))) return false;
        poc_pack_map_mempool_tmem(tls, c.tmem[i], c.pool[i], size, 0);
        if (!send(c, c.user, "0x81 map", result)) return false;
        poc_pack_0083_alloc_nv12_surface(tls, &desc, 1, c.pool[i]);
        if (!send(c, c.user, "0x33b superficie", number(&c.surfId[i]))) return false;
    }
    STEP(6, "superficies");

    poc_pack_cmd0(tls, 0x11);
    n = 0;
    if (!send(c, c.vi2, "vi2 0x11", number(&n))) return false;
    if (n < kSlots) return bad(c, "poucos slots vi2", n);
    poc_pack_cmd_u32(tls, 0x1b, n);
    if (!send(c, c.vi2, "vi2 0x1b", handle(&c.release))) return false;
    poc_pack_vi2_reg_target(tls, 1, kSlots, 1);
    if (!send(c, c.vi2, "vi2 0x89", result)) return false;
    c.target = true;
    poc_pack_vi2_reg_stream(tls, POC_VI2_FOURCC_TRA1, 1);
    if (!send(c, c.vi2, "vi2 0x77", result)) return false;
    c.stream = true;
    c.bitmap = static_cast<u8*>(memalign(0x1000, kBitmap));
    if (!c.bitmap) return bad(c, "sem memoria (bitmap)");
    STEP(7, "fluxo registrado");

    // o primeiro quadro pode ser antigo: usa o segundo
    if (!grab(c, tls, 0) || !grab(c, tls, 1)) return false;
    logf("quadro capturado");
    return true;
#undef STEP
}

void closeSession(Handle& h) {
    if (h == INVALID_HANDLE) return;
    poc_tls_put_u64(armGetTls(), 0, POC_TIPC_TYPE_CLOSE);
    svcSendSyncRequest(h);
    svcCloseHandle(h);
    h = INVALID_HANDLE;
}
void closeHandle(Handle& h) {
    if (h != INVALID_HANDLE) svcCloseHandle(h);
    h = INVALID_HANDLE;
}
// so libera memoria emprestada depois que o kernel devolve o acesso; senao prefere vazar
void freeShared(u8*& p) {
    if (!p) return;
    for (int i = 0; i < 100; i++) {
        MemoryInfo mi = {};
        u32 page = 0;
        if (R_SUCCEEDED(svcQueryMemory(&mi, &page, reinterpret_cast<u64>(p))) && mi.type == MemType_Heap &&
            (mi.perm & Perm_Rw) == Perm_Rw && !(mi.attr & MemAttr_IsBorrowed)) {
            free(p);
            p = nullptr;
            return;
        }
        svcSleepThread(5000000);
    }
    logf("AVISO: memoria ainda emprestada, nao liberada");
    p = nullptr;
}

// mesma ordem de desmontagem do original
void teardown(Capture& c) {
    void* tls = armGetTls();
    if (c.vi2 != INVALID_HANDLE && c.stream) {
        PocSyncFence f = {};
        poc_pack_cmd_u64(tls, 0x80, POC_VI2_FOURCC_TRA1);
        if (R_SUCCEEDED(svcSendSyncRequest(c.vi2)) && !poc_parse_fence_reply(tls, &f) && c.quick != INVALID_HANDLE && c.done != INVALID_HANDLE) {
            const Fail keep = c.fail;
            waitFence(c, tls, f);
            c.fail = keep;
        }
        poc_pack_cmd_u64(tls, 0x76, POC_VI2_FOURCC_TRA1);
        svcSendSyncRequest(c.vi2);
    }
    if (c.vi2 != INVALID_HANDLE && c.target) {
        poc_pack_cmd_u64(tls, 0x8a, 1);
        svcSendSyncRequest(c.vi2);
    }
    closeHandle(c.release);
    closeSession(c.vi2);
    if (c.user != INVALID_HANDLE) {
        for (int i = kSlots - 1; i >= 0; i--)
            if (c.surfId[i]) { poc_pack_cmd_u32(tls, 0x33c, c.surfId[i]); svcSendSyncRequest(c.user); }
        if (c.opened) { poc_pack_cmd0(tls, 0x333); svcSendSyncRequest(c.user); }
        for (int i = kSlots - 1; i >= 0; i--)
            if (c.pool[i]) { poc_pack_cmd_u32(tls, 0x80, c.pool[i]); svcSendSyncRequest(c.user); }
    }
    closeHandle(c.done);
    closeSession(c.quick);
    closeSession(c.user);
    closeSession(c.root);
    for (int i = kSlots - 1; i >= 0; i--) closeHandle(c.tmem[i]);
    closeHandle(c.tmemUser);
    free(c.bitmap);
    for (int i = kSlots - 1; i >= 0; i--) freeShared(c.surf[i]);
    freeShared(c.userBuf);
    logf("tudo fechado");
}

long number(const char* q, const char* key, long def) {
    const size_t k = strlen(key);
    for (const char* p = q; p && *p; p = strchr(p, '&'), p = p ? p + 1 : p)
        if (!strncmp(p, key, k) && p[k] == '=') return strtol(p + k + 1, nullptr, 10);
    return def;
}

int reply(GbRequest* r, const Capture& c, int step) {
    int n = c.fail.what
        ? snprintf(r->out, r->cap, "{\"ok\":false,\"stage\":\"%s\",\"result\":\"0x%X\",\"ipc\":\"0x%X\"}", c.fail.what, c.fail.rc, c.fail.ipc)
        : snprintf(r->out, r->cap, "{\"ok\":true,\"step\":%d,\"capture\":\"%ux%u\"}", step, c.w, c.h);
    r->len = n > 0 && static_cast<size_t>(n) < r->cap ? n : 0;
    return c.fail.what ? 500 : 200;
}
S2AudioSession g_audio;
bool g_audioOpen = false;

void audioClose() {
    s2_audio_session_close(&g_audio);
    g_audioOpen = false;
}

int answer(GbRequest* r, int status, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(r->out, r->cap, fmt, ap);
    va_end(ap);
    r->len = n < 0 ? 0 : static_cast<size_t>(n);
    return status;
}

// /audio-test[?step=1..8]: abre, (sem step: le 1 s e mede) e fecha tudo
int audioTest(GbRequest* r) {
    if (g_audioOpen) return answer(r, 409, "{\"ok\":false,\"error\":\"audio em uso pelo /audio\"}");
    const int step = static_cast<int>(number(r->query, "step", 0));
    const Result rc = s2_audio_session_open(&g_audio, step);
    size_t bytes = 0;
    int peak = 0;
    bool error = false;
    if (R_SUCCEEDED(rc) && !step) {
        static s16 pcm[9600];
        for (int i = 0; i < 100 && !error; i++) {
            bool idle = false;
            const size_t n = s2_audio_read_pcm(&g_audio, reinterpret_cast<u8*>(pcm), 4800, &error, &idle);
            for (size_t k = 0; k < n / 2; k++) peak = abs(pcm[k]) > peak ? abs(pcm[k]) : peak;
            bytes += n;
            svcSleepThread(10000000);
        }
    }
    audioClose();
    logf("audio: teste terminou", rc, 0);
    const bool ok = R_SUCCEEDED(rc) && !error;
    return answer(r, ok ? 200 : 500, "{\"ok\":%s,\"step\":%d,\"rc\":\"0x%X\",\"bytes\":%u,\"peak\":%d}", ok ? "true" : "false", step, rc,
                  static_cast<unsigned>(bytes), peak);
}

// rotas internas usadas pelo /audio do carregador
int audioRoute(GbRequest* r) {
    if (!strcmp(r->path, "/audio/open")) {
        if (g_audioOpen) return answer(r, 409, "{}");
        const Result rc = s2_audio_session_open(&g_audio, 0);
        if (R_FAILED(rc)) { audioClose(); logf("audio: falhou ao abrir", rc, 0); return answer(r, 500, "{\"ok\":false,\"rc\":\"0x%X\"}", rc); }
        g_audioOpen = true;
        return answer(r, 200, "{}");
    }
    if (!strcmp(r->path, "/audio/close")) { if (g_audioOpen) audioClose(); return answer(r, 200, "{}"); }
    if (!g_audioOpen) return answer(r, 409, "{}");
    bool error = false, idle = false;
    const u32 frames = r->cap / 4 < 4800 ? static_cast<u32>(r->cap / 4) : 4800;
    r->len = s2_audio_read_pcm(&g_audio, reinterpret_cast<u8*>(r->out), frames, &error, &idle);
    if (error) { audioClose(); logf("audio: anel invalido", 0, 0); return 500; }
    return r->len ? 200 : 204;
}
}  // namespace

GB_EXPORT int gb_module_init(void) { gb_log("tela: modulo carregado"); return 0; }

GB_EXPORT int gb_module_handle(GbRequest* r) {
    if (!strcmp(r->path, "/audio-test")) return audioTest(r);
    if (!strncmp(r->path, "/audio/", 7)) return audioRoute(r);
    if (strcmp(r->path, "/screenshot")) return 0;
    const int step = static_cast<int>(number(r->query, "step", 0));
    int quality = static_cast<int>(number(r->query, "q", 70));
    quality = quality < 20 ? 20 : quality > 90 ? 90 : quality;
    const bool full = number(r->query, "size", 720) == 1080;

    Capture c;
    const bool ok = run(c, step);
    size_t jpeg = 0;
    if (ok && !step) {
        u8* y = c.surf[1];
        u8* uv = y + c.uvOffset;
        armDCacheFlush(y, c.uvOffset + static_cast<size_t>(c.stride) * ((c.h + 1) / 2));
        u8* out = reinterpret_cast<u8*>(r->out);
        if (full || c.w == 1280) {
            jpeg = jpegNv12(y, uv, c.stride, c.w, c.h, quality, out, r->cap);
        } else if (u8* small = static_cast<u8*>(malloc(1280 * 720 * 3 / 2))) {
            escalaPlano(y, c.stride, c.w, c.h, small, 1280, 1280, 720, 1);
            escalaPlano(uv, c.stride, c.w / 2, c.h / 2, small + 1280 * 720, 1280, 640, 360, 2);
            jpeg = jpegNv12(small, small + 1280 * 720, 1280, 1280, 720, quality, out, r->cap);
            free(small);
        }
        if (!jpeg) c.fail = {"jpeg nao gerado", 0, 0};
    }
    teardown(c);
    if (!jpeg) return reply(r, c, step);
    r->len = jpeg;
    r->type = "image/jpeg";
    return 200;
}

GB_EXPORT void gb_module_exit(void) { if (g_audioOpen) audioClose(); }
