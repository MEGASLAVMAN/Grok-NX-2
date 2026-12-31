// Grok NX 2 (grok-loader): plugin do kaiHEN (Switch 2) com API HTTP na rede local, porta 8765.
#include <switch.h>
#include "../kaihen/include/kaihen/plugin.h"
#include <sys/select.h>
#include <cstdarg>
#include <malloc.h>
#include "http.hpp"

#define GB_PORT 8765
#define GB_DIR "sdmc:/kaihen/plugins/grok-bridge"
#define GB_LOG GB_DIR "/grok-bridge.log"

u32 __nx_applet_type = AppletType_None;
size_t __nx_heap_size = 0x2000000;
u32 __nx_fs_num_sessions = 1;
extern "C" void __appInit(void) {}
extern "C" void __appExit(void) {}

static u64 seconds() { return armTicksToNs(armGetSystemTick()) / 1000000000ULL; }
static u64 g_started = 0;

// o HEN antigo nao informa o jogo aberto; ai pergunta ao pm:dmnt
static u64 runningApplication() {
    u64 program = pluginRunningApplication(), pid = 0;
    if (program) return program;
    if (R_FAILED(pmdmntInitialize())) return 0;
    if (R_SUCCEEDED(pmdmntGetApplicationProcessId(&pid))) pmdmntGetProgramId(&program, pid);
    pmdmntExit();
    return program;
}

// tela: caps:sc devolve o JPEG pronto
alignas(0x1000) static u8 g_jpeg[2][0x100000];
static long g_capStack = ViLayerStack_Screenshot, g_capTimeoutMs = 100;
static Mutex g_capLock;
static bool g_capReady = false;
static Thread g_streamThread;
static bool g_streamUsed = false;
static volatile bool g_streamBusy = false;
static int g_streamFd = -1, g_streamFps = 2;
static std::string g_streamQuery;
static volatile bool g_streamStop = false;

static void streamEntry(void*) {
    gb::streamLoop(g_streamFd, g_streamFps, g_streamQuery);
    shutdown(g_streamFd, SHUT_WR);
    close(g_streamFd);
    g_streamBusy = false;
}

namespace gb {
// nao da para saber = trata como jogo aberto
bool gameRunning() {
    if (pluginRunningApplication()) return true;
    u64 pid = 0;
    if (R_FAILED(pmdmntInitialize())) return true;
    const bool running = R_SUCCEEDED(pmdmntGetApplicationProcessId(&pid));
    pmdmntExit();
    return running;
}

// grc:d desativado: no Switch 2 o grcdInitialize nao retorna e trava o servidor junto
std::string grcJson() { return "{\"ok\":false,\"stage\":\"desativado: grc:d trava o servidor\"}"; }
unsigned capture(int slot, const void** data, size_t* size) {
    mutexLock(&g_capLock);
    Result rc = 0;
    u64 n = 0;
    if (!g_capReady) { rc = capsscInitialize(); g_capReady = R_SUCCEEDED(rc); }
    if (g_capReady) rc = capsscCaptureJpegScreenShot(&n, g_jpeg[slot], sizeof g_jpeg[slot], (ViLayerStack)g_capStack, g_capTimeoutMs * 1000000LL);
    mutexUnlock(&g_capLock);
    if (R_SUCCEEDED(rc) && (!n || n > sizeof g_jpeg[slot])) rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    *data = g_jpeg[slot];
    *size = R_SUCCEEDED(rc) ? n : 0;
    return rc;
}
// So roda quando /jit-test e chamado. Comandos do RO do kaiHEN (protocolo da 20261201.1):
// 65019 AttachProcess, 65017 MapJitImage, 65011 UnmapJitCode.
std::string jitTestJson() {
    struct Range { u64 offset, size; u32 permission, reserved; };
    constexpr size_t kSize = 0x1000;
    Service ro = {};
    void* source = nullptr;
    void* dest = nullptr;
    VirtmemReservation* reservation = nullptr;
    int value = 0;
    const char* stage = "ldr:ro";
    Result rc = smGetService(&ro, "ldr:ro"), unmapRc = 0;
    bool open = R_SUCCEEDED(rc);
    if (R_SUCCEEDED(rc)) {
        stage = "attach";
        const u64 pid = 0;
        rc = serviceDispatchIn(&ro, 65019, pid, .in_send_pid = true, .in_num_handles = 1,
                               .in_handles = {CUR_PROCESS_HANDLE});
    }
    if (R_SUCCEEDED(rc)) {
        stage = "memoria";
        source = memalign(kSize, kSize);
        if (!source) rc = MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    }
    if (R_SUCCEEDED(rc)) {
        stage = "map";
        memset(source, 0, kSize);
        u32* code = static_cast<u32*>(source);
        code[0] = 0x52800540;  // mov w0, #42
        code[1] = 0xD65F03C0;  // ret
        armDCacheFlush(source, kSize);
        virtmemLock();
        dest = virtmemFindCodeMemory(kSize, 0);
        if (dest) reservation = virtmemAddReservation(dest, kSize);
        virtmemUnlock();
        const Range range = {0, kSize, Perm_Rx, 0};
        const struct { u64 pid, destination, source, size, count; } in = {0, (u64)dest, (u64)source, kSize, 1};
        rc = dest ? serviceDispatchIn(&ro, 65017, in,
                        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
                        .buffers = {{&range, sizeof range}}, .in_send_pid = true)
                  : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
        if (R_SUCCEEDED(rc)) {
            logLine("jit-test: mapeado, chamando");
            armICacheInvalidate(dest, kSize);
            value = reinterpret_cast<int (*)()>(dest)();
            stage = value == 42 ? "ok" : "valor";
            const struct { u64 pid, destination, source, size; } un = {0, (u64)dest, (u64)source, kSize};
            unmapRc = serviceDispatchIn(&ro, 65011, un, .in_send_pid = true);
            if (R_FAILED(unmapRc)) source = nullptr;  // as paginas continuam presas
        }
    }
    if (reservation && R_SUCCEEDED(unmapRc)) {
        virtmemLock();
        virtmemRemoveReservation(reservation);
        virtmemUnlock();
    }
    free(source);
    if (open) serviceClose(&ro);
    char out[200];
    snprintf(out, sizeof out, "{\"ok\":%s,\"stage\":\"%s\",\"result\":\"0x%X\",\"unmap\":\"0x%X\",\"value\":%d}",
             value == 42 ? "true" : "false", stage, rc, unmapRc, value);
    logLine("jit-test: %s", out);
    return out;
}
// bateria e temperatura; cada servico abre so quando chamado, e o erro vem no campo "*_result"
std::string systemJson() {
    char out[400];
    u32 battery = 0;
    PsmChargerType charger = PsmChargerType_Unconnected;
    Result psm = psmInitialize();
    if (R_SUCCEEDED(psm)) {
        psm = psmGetBatteryChargePercentage(&battery);
        if (R_SUCCEEDED(psm)) psm = psmGetChargerType(&charger);
        psmExit();
    }
    float temp[2] = {0, 0};
    const u32 device[2] = {TsDeviceCode_LocationInternal, TsDeviceCode_LocationExternal};
    Result ts = tsInitialize();
    if (R_SUCCEEDED(ts)) {
        for (int i = 0; i < 2 && R_SUCCEEDED(ts); i++) {
            TsSession session;
            ts = tsOpenSession(&session, device[i]);
            if (R_SUCCEEDED(ts)) {
                ts = tsSessionGetTemperature(&session, &temp[i]);
                tsSessionClose(&session);
            }
        }
        tsExit();
    }
    snprintf(out, sizeof out,
             "{\"ok\":true,\"battery_percent\":%u,\"charger_type\":%d,\"psm_result\":\"0x%X\","
             "\"temp_pcb_c\":%.1f,\"temp_soc_c\":%.1f,\"ts_result\":\"0x%X\"}",
             battery, (int)charger, psm, temp[0], temp[1], ts);
    return out;
}

// botoes e analogicos do controle principal (so leitura)
std::string inputJson() {
    static bool ready = false;
    static PadState pad;
    if (!ready) {
        Result rc = hidInitialize();
        if (R_FAILED(rc)) {
            char err[80];
            snprintf(err, sizeof err, "{\"ok\":false,\"result\":\"0x%X\"}", rc);
            return err;
        }
        padConfigureInput(8, HidNpadStyleSet_NpadStandard);
        padInitializeAny(&pad);
        svcSleepThread(100000000LL);
        ready = true;
    }
    padUpdate(&pad);
    const HidAnalogStickState l = padGetStickPos(&pad, 0), r = padGetStickPos(&pad, 1);
    char out[240];
    snprintf(out, sizeof out,
             "{\"ok\":true,\"connected\":%s,\"buttons\":\"0x%llX\",\"left\":[%d,%d],\"right\":[%d,%d]}",
             padIsConnected(&pad) ? "true" : "false", (unsigned long long)padGetButtons(&pad), l.x, l.y, r.x, r.y);
    return out;
}
void sleepMs(int ms) { svcSleepThread(ms * 1000000LL); }
void captureConfig(long stack, long timeoutMs) {
    if (stack >= 0 && stack <= 16) g_capStack = stack;
    if (timeoutMs > 0 && timeoutMs <= 5000) g_capTimeoutMs = timeoutMs;
}
std::string captureTestJson() {
    static const long stacks[] = {ViLayerStack_Screenshot, ViLayerStack_Default, ViLayerStack_Lcd, ViLayerStack_Recording,
                                  ViLayerStack_LastFrame, ViLayerStack_Arbitrary, ViLayerStack_ApplicationForDebug};
    static const size_t sizes[] = {0x80000, 0x100000};
    static const long timeouts[] = {100, 1000};
    std::string out = "{\"ok\":true,\"tries\":[";
    bool first = true, found = false;
    mutexLock(&g_capLock);
    Result init = g_capReady ? 0 : capsscInitialize();
    g_capReady = R_SUCCEEDED(init);
    for (long stack : stacks)
        for (size_t size : sizes)
            for (long ms : timeouts) {
                if (!g_capReady || found) break;
                u64 n = 0;
                Result rc = capsscCaptureJpegScreenShot(&n, g_jpeg[0], size, (ViLayerStack)stack, ms * 1000000LL);
                char item[120];
                snprintf(item, sizeof item, "%s{\"stack\":%ld,\"size\":%zu,\"ms\":%ld,\"result\":\"0x%X\",\"bytes\":%llu}",
                         first ? "" : ",", stack, size, ms, rc, (unsigned long long)n);
                out += item;
                first = false;
                if (R_SUCCEEDED(rc) && n && n <= size) { found = true; g_capStack = stack; g_capTimeoutMs = ms; }
            }
    // captura crua (RGBA): so para saber se o sistema aceita
    u64 rawSize = 0, w = 0, h = 0;
    Result raw = g_capReady ? capsscOpenRawScreenShotReadStream(&rawSize, &w, &h, ViLayerStack_Screenshot, 1000000000LL) : init;
    if (R_SUCCEEDED(raw)) capsscCloseRawScreenShotReadStream();
    mutexUnlock(&g_capLock);
    char tail[220];
    snprintf(tail, sizeof tail, "],\"init\":\"0x%X\",\"found\":%s,\"stack\":%ld,\"raw_result\":\"0x%X\",\"raw\":\"%llux%llu\"}",
             init, found ? "true" : "false", g_capStack, raw, (unsigned long long)w, (unsigned long long)h);
    out += tail;
    logLine("capture-test: %s", out.c_str());
    return out;
}
// Nada disso roda no boot. Os parametros nao sao documentados: o 3 recebe 8 bytes (aqui um identificador de
// buffer 0, que nao existe) e o 5 recebe 0x10 bytes (palpite: layer stack + timeout).
std::string captureSharedJson(bool forceFive) {
    mutexLock(&g_capLock);
    Result init = g_capReady ? 0 : capsscInitialize(), rc3 = 0, rc5 = 0;
    g_capReady = R_SUCCEEDED(init);
    bool ran5 = false;
    if (g_capReady) {
        const u64 buffer = 0;
        logLine("capture-shared: chamando cmd 3");
        rc3 = serviceDispatchIn(capsscGetServiceSession(), 3, buffer);
        logLine("capture-shared: cmd 3 = 0x%X", rc3);
        if (R_SUCCEEDED(rc3) || forceFive) {
            const struct { u32 layer_stack, pad; s64 timeout; } in = {ViLayerStack_Screenshot, 0, 100000000LL};
            logLine("capture-shared: chamando cmd 5");
            rc5 = serviceDispatchIn(capsscGetServiceSession(), 5, in);
            logLine("capture-shared: cmd 5 = 0x%X", rc5);
            ran5 = true;
        }
    }
    mutexUnlock(&g_capLock);
    char out[220];
    snprintf(out, sizeof out,
             "{\"ok\":true,\"init\":\"0x%X\",\"cmd3\":\"0x%X\",\"cmd5_ran\":%s,\"cmd5\":\"0x%X\",\"image\":false}",
             init, rc3, ran5 ? "true" : "false", rc5);
    return out;
}
bool streamStopping() { return g_streamStop; }
void streamResume() { g_streamStop = false; }
// o audio tem thread propria para tocar junto com o video
static Thread g_audioThread;
static bool g_audioUsed = false;
static volatile bool g_audioBusy = false;
static int g_audioFd = -1;
static void audioEntry(void*) {
    gb::audioLoop(g_audioFd);
    shutdown(g_audioFd, SHUT_WR);
    close(g_audioFd);
    g_audioBusy = false;
}
bool startAudio(int fd) {
    if (g_audioBusy) return false;
    if (g_audioUsed) { threadWaitForExit(&g_audioThread); threadClose(&g_audioThread); g_audioUsed = false; }
    g_audioFd = fd;
    s32 prio = 0x2C;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    if (R_FAILED(threadCreate(&g_audioThread, audioEntry, nullptr, nullptr, 0x10000, prio, -2))) return false;
    g_audioBusy = true;
    if (R_FAILED(threadStart(&g_audioThread))) { threadClose(&g_audioThread); g_audioBusy = false; return false; }
    g_audioUsed = true;
    return true;
}
// pede para o stream parar e espera a thread sair (antes de descarregar o modulo)
void stopStream() {
    g_streamStop = true;
    if (g_audioUsed) { threadWaitForExit(&g_audioThread); threadClose(&g_audioThread); g_audioUsed = false; }
    if (g_streamUsed) { threadWaitForExit(&g_streamThread); threadClose(&g_streamThread); g_streamUsed = false; }
}
bool startStream(int fd, int fps, const std::string& query) {
    if (g_streamBusy) return false;
    if (g_streamUsed) { threadWaitForExit(&g_streamThread); threadClose(&g_streamThread); g_streamUsed = false; }
    g_streamFd = fd;
    g_streamFps = fps;
    g_streamQuery = query;
    s32 prio = 0x2C;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    if (R_FAILED(threadCreate(&g_streamThread, streamEntry, nullptr, nullptr, 0x20000, prio, -2))) return false;
    g_streamBusy = true;
    if (R_FAILED(threadStart(&g_streamThread))) { threadClose(&g_streamThread); g_streamBusy = false; return false; }
    g_streamUsed = true;
    return true;
}
void logLine(const char* fmt, ...) {
    struct stat st {};
    if (stat(GB_LOG, &st) == 0 && st.st_size > 0x40000) {  // log leve, guardando o anterior
        remove(GB_LOG ".old");
        rename(GB_LOG, GB_LOG ".old");
    }
    FILE* f = fopen(GB_LOG, "ab");
    if (!f) return;
    fprintf(f, "[%llu] ", (unsigned long long)seconds());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

std::string statusJson() {
    u64 total = 0, used = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    char out[420];
    snprintf(out, sizeof out,
             "{\"ok\":true,\"plugin\":\"Grok NX 2\",\"version\":\"" GB_VERSION "\",\"running_application\":\"%016llX\","
             "\"console_uptime_s\":%llu,\"plugin_uptime_s\":%llu,\"plugin_memory_total\":%llu,\"plugin_memory_used\":%llu,\"stream_fps\":%d,\"capture_ms\":%d}",
             (unsigned long long)runningApplication(), (unsigned long long)seconds(),
             (unsigned long long)(seconds() - g_started), (unsigned long long)total, (unsigned long long)used, g_streamMeasuredFps, g_captureMs);
    return out;
}
}  // namespace gb

namespace {
Handle g_exitEvent = INVALID_HANDLE;
bool exitRequested() { return g_exitEvent != INVALID_HANDLE && R_SUCCEEDED(svcWaitSynchronizationSingle(g_exitEvent, 0)); }
Result handleCommand(u32, const void*, size_t, void*, size_t*, void*) { return MAKERESULT(Module_Libnx, LibnxError_BadInput); }

// configuracao da rede do plugin; tambem usada pelo vigia para religar
Result netStart() {
    SocketInitConfig cfg = {};
    cfg.tcp_tx_buf_size = 0x8000;
    cfg.tcp_rx_buf_size = 0x8000;
    cfg.tcp_tx_buf_max_size = 0x20000;
    cfg.tcp_rx_buf_max_size = 0x20000;
    cfg.udp_tx_buf_size = 0x1000;
    cfg.udp_rx_buf_size = 0x1000;
    cfg.sb_efficiency = 2;
    cfg.num_bsd_sessions = 3;
    cfg.bsd_service_type = BsdServiceType_System;
    return socketInitialize(&cfg);
}

// sinal de vida a cada 30 s: se o log parar de receber, o processo morreu ou travou
void heartbeat(bool netUp, bool listening) {
    static u64 last = 0;
    const u64 now = seconds();
    if (now - last < 30) return;
    last = now;
    u64 used = 0, total = 0;
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    gb::logLine("vivo: %llus, memoria %llu/%llu KB, pedidos %u, erros %u, religadas %u, errno %d, rede %d, escuta %d",
                (unsigned long long)(now - g_started), (unsigned long long)(used >> 10), (unsigned long long)(total >> 10),
                gb::g_net.requests, gb::g_net.errors, gb::g_net.restarts, gb::g_net.lastErrno, netUp, listening);
}

void serverLoop(bool netUp) {
    constexpr unsigned kMaxInARow = 5;
    int listener = -1;
    u64 last = seconds();
    while (!exitRequested()) {
        heartbeat(netUp, listener >= 0);
        // vigia: falhas seguidas (ou rede que nao subiu) reiniciam os sockets do plugin
        if (!netUp || gb::g_net.inARow >= kMaxInARow) {
            gb::logLine("rede: reiniciando os sockets do plugin");
            gb::stopStream();  // as threads de video e audio usam sockets
            gb::streamResume();
            if (listener >= 0) { close(listener); listener = -1; }
            if (netUp) socketExit();
            svcSleepThread(2000000000LL);
            const Result rc = netStart();
            netUp = R_SUCCEEDED(rc);
            gb::logLine("rede: sockets %s (0x%X)", netUp ? "religados" : "nao subiram", rc);
            gb::g_net.restarts++;
            gb::g_net.inARow = 0;
            if (!netUp) { svcSleepThread(8000000000LL); continue; }
        }
        // um salto no relogio indica que o console dormiu: o socket antigo pode ter morrido
        u64 now = seconds();
        if (listener >= 0 && now - last > 30) { close(listener); listener = -1; }
        last = now;
        if (listener < 0) {
            listener = gb::listenOn(GB_PORT);
            if (listener < 0) { svcSleepThread(2000000000LL); continue; }
            gb::logLine("escutando na porta %d", GB_PORT);
        }
        fd_set set;
        FD_ZERO(&set);
        FD_SET(listener, &set);
        timeval tv { 1, 0 };
        int r = select(listener + 1, &set, nullptr, nullptr, &tv);
        if (r > 0) {
            if (!gb::serveOne(listener)) svcSleepThread(1000000000LL);
            last = seconds();
        } else if (r < 0) {
            gb::netError("select");
            close(listener);
            listener = -1;
            svcSleepThread(1000000000LL);
        }
    }
    if (listener >= 0) close(listener);
    gb::stopStream();
    gb::moduleUnload();
    if (netUp) socketExit();
}
}  // namespace

int main(int, char**) {
    Handle ready = INVALID_HANDLE, control = INVALID_HANDLE;
    Result rc = pluginRuntimeInitializeWithService(&ready, &control);
    if (R_FAILED(rc)) return rc;
    PluginService service = {};
    rc = pluginServiceStart(&service, control, handleCommand, nullptr);
    if (R_SUCCEEDED(rc)) rc = pluginServiceAcceptExit(&service, &g_exitEvent);
    if (R_FAILED(rc)) {
        if (service.started) pluginServiceStop(&service);
        pluginRuntimeExit();
        return rc;
    }
    g_started = seconds();
    Result fsRc = fsInitialize();
    if (R_SUCCEEDED(fsRc)) { fsdevMountSdmc(); mkdir(GB_DIR, 0777); }
    svcSignalEvent(ready);  // antes da rede, que pode demorar

    Result netRc = netStart();
    gb::logLine("Grok NX 2 " GB_VERSION " iniciado (fs 0x%X, rede 0x%X)", fsRc, netRc);
    serverLoop(R_SUCCEEDED(netRc));
    gb::logLine("encerrado");
    if (R_SUCCEEDED(fsRc)) { fsdevUnmountAll(); fsExit(); }
    pluginServiceStop(&service);
    pluginRuntimeExit();
    return 0;
}
