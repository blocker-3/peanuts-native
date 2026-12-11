// LAN play, the joining side (DM_LAN=1): travel the game's own local player to a host that listens on UDP (hle_lan.h, the host side's sockets).
// Minecraft Dungeons 1.17.0.0 only (main build 13f573e3...); its notes: dm/games/01006C100EC08000/README.md, "LAN play". Unset, nothing here runs.
//
// The address of the host to join comes from the same setting as the other local play, DM_COOP=join:<IPv4>[:port] (parsed by the co-op module's own parser, coop_cfg_parse): with
// LAN play on, no co-op node is made (hle_coop.c), and that address is the host this run prefers: the one the Online button's label names and its press joins, while it is heard.
// The port in it is the co-op module's, not the game's (the game's is 7777): it is not used. No travel happens at the start: the player presses Online or picks the host in the
// Players tab. A join comes by a request from the launcher's in-game panel (nxhost_lan_join, below) or by the Online button's gate (queued by it). The call is made in the pad path
// (hle_hid.c fill calls dm_lan_join_pad), on the
// thread that reads the controller: the game's own thread, in Unreal's input polling (FSwitchInputDevice::SendControllerEvents, main+0x566da0, IInputDevice vtable slot 3, called
// from Slate's PollGameDeviceState inside FEngineLoop::Tick), which runs outside rendering and outside a garbage collection. Game code is native ARM64 in this process, so the hook
// calls a function of main by its address, on that thread, as a function pointer: the way hle_guestthread.c calls the SDK. The function called only queues the travel (ClientTravel
// stores the URL, Engine's TickWorldTravel opens it on the next tick), as a Blueprint's call on the game thread does.
#include "hle.h"
#include "hle_lan_api.h"
#include "lan_sock.h"
#include "lan_find.h"
#include "../peanuts/coop/coop.h"   // coop_cfg_parse: DM_COOP's own grammar
#include <arpa/inet.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <pthread.h>
#include <time.h>
#include <uchar.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

// Per main build (the NSO build ID): offsets in main. All found by disassembly (README, "LAN play prototype"):
//   gengine_ptr: the global GEngine pointer (the GOT slot main+0x84981f0 holds its address; the game's own code reads it so, e.g. main+0x1199e64).
//   viewport_off: UEngine::GameViewport; gi_off: the viewport's game instance (main+0x2ca0240 is `ldr x0, [x0, #0x78]`, its caller main+0x119a01c reads [GEngine+0x750] first).
//   first_pc: UGameInstance::GetFirstLocalPlayerController(UWorld* = NULL) (main+0x2c76b90): the first local player whose PlayerController is set.
//   client_travel: APlayerController::ClientTravel(const FString& URL, ETravelType, bool bSeamless, FGuid) (main+0x2f7fee0).
typedef struct { const char *build; uint64_t title_id, gengine_ptr, viewport_off, gi_off, first_pc, client_travel; uint64_t lm_get, lm_find, lm_copy, lm_bump, lm_key, lm_trylock, lm_lock, lm_unlock; } join_build;
//   lm_get, lm_find, lm_copy, lm_bump, lm_key: FTextLocalizationManager::Get (main+0x1780850), FindDisplayString (0x1783600: its namespace and key are FTextKeys), the FString assign 0x10240, the text revision bump (0x1783cb0), FTextKey::FTextKey(const FString&) (0x177ed30); lm_trylock, lm_lock, lm_unlock: the manager's mutex at manager+8 (nn::os TryLockMutex 0x47ef480, LockMutex 0x47ef490, UnlockMutex 0x47ef4a0 through their imports; recursive: the constructor, main+0x1781d20, initialises it with recursive = 1): the Online button's label 
static const join_build k_builds[] = {
    { "13f573e3017996e41e3018a128ea6944", 0x01006C100EC08000ull, 0x8def788, 0x750, 0x78, 0x2c76b90, 0x2f7fee0,
      0x1780850, 0x1783600, 0x10240, 0x1783cb0, 0x177ed30, 0x47ef480, 0x47ef490, 0x47ef4a0 },
};
enum { PORT_DEFAULT = 7777, FIND_PORT = 47731, FIND_NAME = 24, FIND_MAX = 8, FIND_KEEP_MS = 15000, JOIN_WAIT_MS = 10000 };

typedef struct { uint16_t *data; int32_t num, max; } fstring;   // Unreal's FString: a TArray<TCHAR>, 16-bit characters, Num counts the terminator
typedef void (*client_travel_fn)(void *pc, const fstring *url, int travel_type, int seamless, uint64_t guid_lo, uint64_t guid_hi);   // an FGuid (16 bytes) travels in x4, x5
typedef void *(*first_pc_fn)(void *game_instance, void *world);

static struct { _Atomic int init; int on; const join_build *b; const module_t *m; } g;
static _Atomic uint32_t g_pick_ip, g_pick_port; static _Atomic int g_req_online; static _Atomic uint32_t g_last_ip;   // g_req_online: the request came from the Online button; g_last_*: the game the Online button joined last
static _Atomic uint32_t g_req_ip; static _Atomic unsigned g_req_port; static _Atomic int g_req, g_state; static _Atomic uint64_t g_join_at;   // the panel's request; state: 0 none, 1 waiting, 2 started, 3 not ready (4 answered, 5 no answer in 10 s: nxhost_lan_join_state)

static int parse_target(const char *e, uint32_t *ip_be, unsigned *port, char *text, size_t tn) {   // "<ip>[:port]", a local network address
    char host[40]; unsigned p = PORT_DEFAULT; const char *c = strchr(e, ':');
    size_t n = c ? (size_t)(c - e) : strlen(e);
    if (n == 0 || n >= sizeof host) return 0;
    memcpy(host, e, n); host[n] = 0;
    struct in_addr a;
    if (inet_pton(AF_INET, host, &a) != 1) return 0;
    if (c) { char *end; unsigned long v = strtoul(c + 1, &end, 10); if (*end || !v || v > 65535) return 0; p = (unsigned)v; }
    if (!lan_addr_ok(ntohl(a.s_addr))) return 0;
    *ip_be = a.s_addr; *port = p;
    if (text) snprintf(text, tn, "%s:%u", host, p);
    return 1;
}

static uint64_t now_ms(void);
static void find_start(void);
static void join_init(void) {
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mu);
    if (!atomic_load(&g.init)) {
        const char *bid = dm_main_build();
        for (size_t i = 0; i < sizeof k_builds / sizeof *k_builds; i++) if (!strcmp(bid, k_builds[i].build)) g.b = &k_builds[i];
        for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) g.m = &g_mod[i];
        g.on = dm_lan_on() && g.b && g.m;
        if (dm_lan_on() && !g.b) LOG("[RED] LAN: join: main build %.16s has no travel addresses (hle_lan_join.c)", bid);
        const char *dc = getenv("DM_COOP");   // the host this run prefers: DM_COOP=join:<IPv4>[:port], the setting Link Play and Peanuts Local use (the port in it is the co-op module's: unused here)
        if (g.on && dc && !strncmp(dc, "join:", 5)) {
            coop_cfg c; char err[200];
            if (coop_cfg_parse(&c, dc, NULL, err, sizeof err) == 1 && c.role == COOP_ROLE_JOIN && lan_addr_ok(c.addr)) { atomic_store(&g_pick_ip, htonl(c.addr)); LOG("LAN: DM_COOP names the host this run prefers (its port is the co-op module's, not the game's)"); }
            else LOG("[RED] LAN: DM_COOP is not join:<IPv4> of a local network address (%s): no preferred host", err);
        }
        atomic_store(&g.init, 1);
        if (g.on) find_start();
    }
    pthread_mutex_unlock(&mu);
}

static void *rd(const void *p, uint64_t off) {   // a pointer field of a game object; NULL when the object is
    if (!p) return NULL;
    void *v; memcpy(&v, (const uint8_t *)p + off, sizeof v);
    return v;
}

// 1 when the game's own ClientTravel was called, 0 when the game is not ready (no game instance or local player controller yet)
static int join_now(uint32_t ip_be, unsigned port) {
    char text[48]; unsigned a = ntohl(ip_be);
    snprintf(text, sizeof text, "%u.%u.%u.%u:%u", a >> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255, port);
    const uint8_t *base = g.m->base;
    void *engine = rd(base + g.b->gengine_ptr, 0), *vp = rd(engine, g.b->viewport_off), *gi = rd(vp, g.b->gi_off);
    if (!engine || !vp || !gi) { LOG("[RED] LAN: join: the game is not ready (GEngine %p, viewport %p, game instance %p)", engine, vp, gi); return 0; }
    void *pc = ((first_pc_fn)(base + g.b->first_pc))(gi, NULL);
    if (!pc) { LOG("[RED] LAN: join: no local player controller yet"); return 0; }
    uint64_t tid = dm_thread_id_self(); char who[96]; dm_thread_describe(tid, who, sizeof who);
    LOG("LAN: joining <lan>:%u (player controller %p, on thread %s)", port, pc, who);   // run logs are shared: a device's address is written <lan>, as the co-op module's lines do (hle_coop.c)
    uint16_t url[48]; size_t k = strlen(text); for (size_t i = 0; i <= k; i++) url[i] = (uint16_t)(unsigned char)text[i];
    static uint16_t keep[48]; memcpy(keep, url, sizeof url);   // the engine may keep the pointer a moment: a static copy
    fstring fs = { keep, (int32_t)k + 1, (int32_t)(sizeof keep / 2) };
    ((client_travel_fn)(base + g.b->client_travel))(pc, &fs, 0 /* TRAVEL_Absolute */, 0, 0, 0);
    LOG("LAN: ClientTravel returned; the engine opens the level on its next tick");
    dm_lan_join_watch(ip_be); atomic_store(&g_join_at, now_ms());   // an answer from this address within 10 s tells the panel the game was found
    return 1;
}

// Where the launcher is told things (the Online button's no-game and several-games messages, and the game it joined)
static void (*g_notice)(void *, int); static void *g_notice_ctx;
__attribute__((visibility("default"))) void nxhost_lan_notice_callback(void (*fn)(void *ctx, int code), void *ctx) { g_notice = fn; g_notice_ctx = ctx; }
enum { NOTICE_NONE = 1, NOTICE_SEVERAL = 2, NOTICE_NOT_READY = 3, NOTICE_JOINED = 4 };   // the launcher's texts (LanNotice.java); JOINED has none: the launcher stores the address (nxhost_lan_last)
int dm_fs_save_mounted(void);   // hle_fs.c
static _Atomic uint32_t g_probe_ip; static _Atomic int g_probe_st;   // a host asked for with a unicast query before the join: 1 asking, 2 it answered, 3 it did not within 3 s (the discovery thread asks)
static _Atomic uint64_t g_probe_at;
static int heard_fresh(uint32_t ip_be);
// A join is made in three steps by the pad read (the game's thread): not before the game has its save data (its mount: dm_fs_save_mounted; a join at the first title screen, before the
// game's own A press, ran the game without its save and the hero was missing, a Thor run 2026-12-11), not to a host that does not answer (the discovery thread sends it a query, unicast,
// and waits up to 3 s: an address typed wrong, or a host gone, is not travelled to), then the call itself. The Online button's request carries its flag (g_req_online): its failures
// are the launcher's notices; the panel's are the join state it polls
static void join_go(uint32_t ip, unsigned port, int online) {
    int ok = join_now(ip, port);
    atomic_store(&g_state, ok ? 2 : 3);
    if (online && g_notice) {   // the Online button has no panel to report to: the launcher shows the failure, and stores the game for next time
        if (!ok) g_notice(g_notice_ctx, NOTICE_NOT_READY);
        else { atomic_store(&g_last_ip, ip); g_notice(g_notice_ctx, NOTICE_JOINED); }
    }
}
static void join_pad_step(void) {
    static int pend; static uint32_t ip; static unsigned port; static int online;
    if (!pend) {
        if (!atomic_load(&g_req) || !atomic_exchange(&g_req, 0)) return;
        ip = atomic_load(&g_req_ip); port = atomic_load(&g_req_port); online = atomic_exchange(&g_req_online, 0);
        if (!dm_fs_save_mounted()) {   // the game has not loaded its save: not ready, as for a game that is not up yet
            LOG("LAN: join waits: the game has not mounted its save data yet (the title menu has not loaded it)");
            atomic_store(&g_state, 3);
            if (online && g_notice) g_notice(g_notice_ctx, NOTICE_NOT_READY);
            return;
        }
        if (heard_fresh(ip)) { join_go(ip, port, online); return; }
        atomic_store(&g_probe_at, now_ms()); atomic_store(&g_probe_ip, ip); atomic_store(&g_probe_st, 1);
        pend = 1;
        return;
    }
    int st = atomic_load(&g_probe_st);
    if (st == 1) return;
    pend = 0; atomic_store(&g_probe_st, 0);
    if (st == 2) { join_go(ip, port, online); return; }
    LOG("LAN: no game answered at the address asked for: the join is not made");   // the panel says "No game answered at <ip>"
    atomic_store(&g_state, 5);
    if (online && g_notice) g_notice(g_notice_ctx, NOTICE_NONE);
}
static void label_tick(void);
// The buttons the game is about to read (NpadButton bits), once per read from player 1's state
void dm_lan_join_pad(uint64_t buttons) {
    (void)buttons;   // no button triggers a join: the address is DM_COOP's, a join is asked for by the panel or the Online button
    if (!atomic_load(&g.init)) join_init();
    if (!g.on) return;
    label_tick();   // the Online button's label as FText (below)
    join_pad_step();
}

// ---- finding games (packets: lan_find.h). Port 47731. A listening game announces itself by broadcast once a second; a device whose panel is looking sends a query by broadcast once
// a second, and a listening game answers it to the asker alone (at most twice a second to one sender). The panel lists games from answers and announcements, each kept for 15 seconds.
// Why both: a phone that only listens does not get broadcasts reliably (Wi-Fi power saving filters them for an idle station; a lock helps on some phones, LanHold.java), while a
// unicast answer to a device that is itself sending is delivered. Only the title's own packets, only from private addresses, not from this device. Eden's room port is 24872
// (LinkPlayConfig.PORT) and the game's own is 7777: no overlap ----
typedef struct { uint32_t ip_be; uint16_t port; char name[FIND_NAME + 1]; uint64_t at_ms; } found_t;
static found_t g_found[FIND_MAX]; static pthread_mutex_t g_found_mu = PTHREAD_MUTEX_INITIALIZER;
static _Atomic uint64_t g_info_at;   // when the panel last asked nxhost_lan_info: queries go out while it is looking (3 s after the last ask)
static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }
static void device_name(char *out) {
    char n[92] = "";
#ifdef __ANDROID__
    __system_property_get("ro.product.model", n);
#endif
    if (!n[0]) gethostname(n, sizeof n);
    if (!n[0]) snprintf(n, sizeof n, "Device");
    size_t k = 0; for (size_t i = 0; n[i] && k < FIND_NAME; i++) if ((unsigned char)n[i] >= 32 && (unsigned char)n[i] < 127) out[k++] = n[i];
    out[k] = 0;
}
static int find_ok_source(uint32_t from_be, uint32_t own_be) { return from_be != own_be && lan_addr_ok(ntohl(from_be)) && (ntohl(from_be) >> 24) != 127; }
static void find_store(uint32_t from_be, unsigned port, const char *name) {
    pthread_mutex_lock(&g_found_mu);
    int slot = -1, old = 0;
    for (int i = 0; i < FIND_MAX; i++) { if (g_found[i].at_ms && g_found[i].ip_be == from_be) { slot = i; break; } if (!g_found[i].at_ms) { if (slot < 0) slot = i; } else if (g_found[i].at_ms < g_found[old].at_ms) old = i; }
    if (slot < 0) slot = old;
    g_found[slot].ip_be = from_be; g_found[slot].port = (uint16_t)port; memcpy(g_found[slot].name, name, FIND_NAME + 1); g_found[slot].at_ms = now_ms();
    pthread_mutex_unlock(&g_found_mu);
}
static int heard_fresh(uint32_t ip_be) {   // a datagram from the host in the last 3 seconds: it is there now
    uint64_t t = now_ms(); int r = 0;
    pthread_mutex_lock(&g_found_mu);
    for (int i = 0; i < FIND_MAX; i++) if (g_found[i].at_ms && g_found[i].ip_be == ip_be && t - g_found[i].at_ms < 3000) r = 1;
    pthread_mutex_unlock(&g_found_mu);
    return r;
}
static void *find_thread(void *arg) {
    (void)arg;
    int rx = socket(AF_INET, SOCK_DGRAM, 0), tx = socket(AF_INET, SOCK_DGRAM, 0);
    if (rx < 0 || tx < 0) { LOG("LAN: finding games is off (socket: errno %d)", errno); return NULL; }
    int one = 1; setsockopt(rx, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one); setsockopt(tx, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons(FIND_PORT);
    if (bind(rx, (struct sockaddr *)&a, sizeof a)) LOG("LAN: finding games cannot listen (errno %d): this device announces but does not list", errno);
    struct timeval tv = {0, 200000}; setsockopt(rx, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char name[FIND_NAME + 1]; device_name(name);
    uint8_t ann[LF_LEN], qry[LF_LEN];
    lan_find_build(qry, LF_QUERY, g.b->title_id, 0, name);
    const char *locks = getenv("DM_LAN_LOCKS");
    struct { uint32_t ip_be; uint64_t at; } last_ans[8] = {{0, 0}}; int nans = 0;
    uint64_t next = 0, report = 0; int announcing = 0; uint32_t bound_ip = 0;
    unsigned s_ann = 0, s_qry = 0, s_ans = 0, s_fail = 0, h_ann = 0, h_ans = 0, h_qry = 0, h_own = 0, h_bad = 0;
    unsigned l_ann = 0, l_qry = 0, l_ans = 0, l_hann = 0, l_hans = 0, l_hqry = 0, l_h_own = 0, l_bad = 0;
    for (;;) {
        uint32_t ip = 0, mask = 0, gw = 0; int have = dm_lan_ip_config(&ip, &mask, &gw);
        uint64_t t = now_ms();
        int port = dm_lan_listening(), asking = (int64_t)(t - atomic_load(&g_info_at)) < 3000;   // signed: find_start sets it ahead, for the first 20 seconds
        if ((port != 0) != announcing) {
            announcing = port != 0;
            if (announcing) LOG("LAN: announcing this game (port %d) on UDP %d once a second", port, FIND_PORT); else LOG("LAN: stopped announcing (the game closed its port)");
        }
        if (have && bound_ip != ip) {   // the sender is bound to the Wi-Fi address, so the Wi-Fi interface carries the packets; a new address, a new sender
            if (bound_ip) { close(tx); tx = socket(AF_INET, SOCK_DGRAM, 0); setsockopt(tx, SOL_SOCKET, SO_BROADCAST, &one, sizeof one); }
            struct sockaddr_in src = {0}; src.sin_family = AF_INET; src.sin_addr.s_addr = ip; bind(tx, (struct sockaddr *)&src, sizeof src);
            bound_ip = ip;
        }
        if (t >= next && have) {
            next = t + 1000;
            struct sockaddr_in d = {0}; d.sin_family = AF_INET; d.sin_port = htons(FIND_PORT);
            if (port) {
                lan_find_build(ann, LF_ANNOUNCE, g.b->title_id, (unsigned)port, name);
                d.sin_addr.s_addr = ip | ~mask; if (sendto(tx, ann, LF_LEN, 0, (struct sockaddr *)&d, sizeof d) == LF_LEN) s_ann++; else s_fail++;
                d.sin_addr.s_addr = htonl(0xffffffffu); if (sendto(tx, ann, LF_LEN, 0, (struct sockaddr *)&d, sizeof d) == LF_LEN) s_ann++; else s_fail++;
            }
            if (asking) {
                d.sin_addr.s_addr = ip | ~mask; if (sendto(tx, qry, LF_LEN, 0, (struct sockaddr *)&d, sizeof d) == LF_LEN) s_qry++; else s_fail++;
                d.sin_addr.s_addr = htonl(0xffffffffu); if (sendto(tx, qry, LF_LEN, 0, (struct sockaddr *)&d, sizeof d) == LF_LEN) s_qry++; else s_fail++;
            }
        }
        if (atomic_load(&g_probe_st) == 1 && have) {   // a join asked for a host that is not heard now: a query straight to it (it reaches a host on a network that drops broadcasts), every half second, for 3 seconds
            static uint64_t asked;
            uint32_t pip = atomic_load(&g_probe_ip); uint64_t at = atomic_load(&g_probe_at);
            pthread_mutex_lock(&g_found_mu);
            int got = 0; for (int i = 0; i < FIND_MAX; i++) if (g_found[i].at_ms >= at && g_found[i].ip_be == pip) got = 1;
            pthread_mutex_unlock(&g_found_mu);
            if (got) atomic_store(&g_probe_st, 2);
            else if (t - at >= 3000) atomic_store(&g_probe_st, 3);
            else if (t - asked >= 500 || asked < at) {
                asked = t;
                struct sockaddr_in d = {0}; d.sin_family = AF_INET; d.sin_port = htons(FIND_PORT); d.sin_addr.s_addr = pip;
                if (sendto(tx, qry, LF_LEN, 0, (struct sockaddr *)&d, sizeof d) == LF_LEN) s_qry++; else s_fail++;
            }
        }
        uint8_t in[64]; struct sockaddr_in from; socklen_t fl = sizeof from;
        ssize_t n = recvfrom(rx, in, sizeof in, 0, (struct sockaddr *)&from, &fl);
        if (n > 0 && have) {
            int type; uint64_t tid; unsigned pt; char nm[FIND_NAME + 1];
            if (from.sin_addr.s_addr == ip) h_own++;
            else if (!find_ok_source(from.sin_addr.s_addr, ip) || !lan_find_parse(in, n, &type, &tid, &pt, nm) || tid != g.b->title_id) h_bad++;
            else if (type == LF_QUERY) {
                h_qry++;
                int k = 0; for (; k < nans; k++) if (last_ans[k].ip_be == from.sin_addr.s_addr) break;
                if (port && (k == nans || t - last_ans[k].at >= 500)) {   // a listening game answers the asker alone, at most twice a second
                    if (k == nans && nans < 8) nans++; else if (k == nans) k = 0;
                    last_ans[k].ip_be = from.sin_addr.s_addr; last_ans[k].at = t;
                    lan_find_build(ann, LF_ANSWER, g.b->title_id, (unsigned)port, name);
                    struct sockaddr_in d = {0}; d.sin_family = AF_INET; d.sin_port = htons(FIND_PORT); d.sin_addr.s_addr = from.sin_addr.s_addr;
                    if (sendto(tx, ann, LF_LEN, 0, (struct sockaddr *)&d, sizeof d) == LF_LEN) s_ans++; else s_fail++;
                }
            } else { if (type == LF_ANSWER) h_ans++; else h_ann++; find_store(from.sin_addr.s_addr, pt, nm); }
        }
        else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) { struct timespec ts = {0, 200000000}; nanosleep(&ts, NULL); }
        if (t - report >= 10000) {   // at most every 10 seconds, and only while something happens: what this device sent and heard on each path, so a run shows which one works
            report = t;
            if (s_ann != l_ann || s_qry != l_qry || s_ans != l_ans || h_ann != l_hann || h_ans != l_hans || h_qry != l_hqry || h_own != l_h_own || h_bad != l_bad) {
                LOG("LAN: discovery: sent %u announcements, %u queries, %u answers (%u failed); heard %u announcements, %u answers, %u queries, %u own, %u other; locks %s",
                    s_ann, s_qry, s_ans, s_fail, h_ann, h_ans, h_qry, h_own, h_bad, locks && *locks ? locks : "unknown");
                l_ann = s_ann; l_qry = s_qry; l_ans = s_ans; l_hann = h_ann; l_hans = h_ans; l_hqry = h_qry; l_h_own = h_own; l_bad = h_bad;
            }
        }
    }
    return NULL;
}
static void find_start(void) {
    atomic_store(&g_info_at, now_ms() + 17000);   // queries go out for the first 20 seconds, so the title menu knows the games when it is built
    pthread_t th; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 128 << 10); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &at, find_thread, NULL)) LOG("LAN: finding games is off (thread)");
    pthread_attr_destroy(&at);
}

static int live_list(found_t *live) {   // the games heard in the last 15 seconds
    uint64_t t = now_ms(); int nl = 0;
    pthread_mutex_lock(&g_found_mu);
    for (int i = 0; i < FIND_MAX; i++) if (g_found[i].at_ms && t - g_found[i].at_ms < FIND_KEEP_MS) live[nl++] = g_found[i];
    pthread_mutex_unlock(&g_found_mu);
    return nl;
}
// ---- The game's own Online button (Minecraft Dungeons 1.17.0.0). The Blueprint of the main menu calls StartOnlinePrivilegeCheck through its native thunk (main+0x14d9360);
// the rewriter's observation gate OBS_MCD_ONLINE (dm/games/01006C100EC08000/patches.py) runs this on the game's thread at the thunk's first instruction, then the thunk goes on to
// the function (main+0x5e3240), which the DM_LAN option_patch makes return at once (no sign-in check, no dialog). With LAN play off nothing here runs. The host to join: the one
// the player picked last in the panel while it is heard, else the only game heard in the last 15 seconds, else none: the player is told (dm_lan_notice), and the panel's query
// goes out for a few seconds so a second press finds what answers. The thunk can be called again by the widget's rebind: presses within 4 seconds of the last are ignored ----
// One choice of host for the Online button's label and for its press, so the label names the game a press joins: the one picked last (this run's panel pick, or DM_COOP=join:, the
// game joined last in an earlier run) while it is heard, else the only game heard. Returns the number of games heard (live[]) and sets *pick to the one chosen, or -1 (none heard, or
// several and none picked)
static int pick_host(found_t *live, int *pick) {
    int nl = live_list(live); *pick = -1;
    uint32_t want = atomic_load(&g_pick_ip);
    for (int i = 0; i < nl; i++) if (want && live[i].ip_be == want) *pick = i;
    if (*pick < 0 && nl == 1) *pick = 0;
    return nl;
}
static void online_gate(uint64_t *regs, int param) {
    (void)regs; (void)param;
    if (!atomic_load(&g.init)) join_init();
    if (!g.on) return;
    static _Atomic uint64_t last; uint64_t t = now_ms(), l = atomic_load(&last);
    if (l && t - l < 4000) return;
    atomic_store(&last, t);
    if (atomic_load(&g_req)) return;   // a join the panel asked for is on its way
    found_t live[FIND_MAX]; int pick; int nl = pick_host(live, &pick);
    if (pick < 0) {
        atomic_store(&g_info_at, t);   // look for a few seconds more
        LOG("LAN: Online button: %s", nl ? "several games heard and none picked" : "no game heard");
        if (g_notice) g_notice(g_notice_ctx, nl ? NOTICE_SEVERAL : NOTICE_NONE);
        return;
    }
    LOG("LAN: Online button: joining a host heard on the Wi-Fi (queued: the pad read makes the call)");
    // A gate handler must not run game code (a gate entered again stops the host, entry.S), and ClientTravel is game code: the pad read, on the game's thread, makes the call. g_pick_ip is
    // the player's own pick and stays
    atomic_store(&g_state, 1); atomic_store(&g_req_ip, live[pick].ip_be); atomic_store(&g_req_port, live[pick].port); atomic_store(&g_req_online, 1); atomic_store(&g_req, 1);
}
__attribute__((constructor)) static void online_attach(void) { gate_obs_set(OBS_MCD_ONLINE, online_gate); }

// ---- The Online button's label. The title menu's button (UMG_StartGameButton) takes its text from the string table entry ButtonLabels/game_playOnline, whose display string the
// game's localization manager (FTextLocalizationManager, main+0x1780850 Get) holds once for that (namespace, key); the button's own SetText does not pass through a gate that sees it (a
// Thor trace showed 176 other title texts and not this one). So the label is changed at its source, from the pad read (the game's thread, outside the gate stack: guest calls
// are allowed, as join_now's), twice a second at most while LAN play is on: with the host's name ("Play LAN · AYN Thor"), the number of games ("Play LAN · 2 games") or nothing
// ("Play LAN"), by the same host choice as the press (pick_host). The calls, all the game's own:
//   mgr = Get() (main+0x1780850); Find = FindDisplayString (0x1783600: x0 = manager, x1 = namespace FTextKey*, x2 = key FTextKey*, x3 = NULL source, x8 = the result {FString*, shared
//   controller*}, both 0 when absent; a found result carries one reference of its controller, released by dropping controller+8); CopyString (0x10240: x0 = the FString, x1 = source
//   UTF-16, w2 = count with the NUL, w3 = the FString's max, w4 = 0: it reallocates through the game's allocator and copies); Bump (0x1783cb0: x0 = manager, x1 = a shared reference
//   {FString*, controller*}, the manager's own entry shape: the text's revision, which the next paint compares; it adds the pair to its revision map with a counted reference). The FString* is looked up every time and never kept; the two keys are FTextKeys made once by the game's constructor (Find
//   only reads them); the new text is copied from this stack by CopyString, so no host memory is ever handed to the game. The original text is read (through the host's guest reader)
//   and kept on first sight, for the log. Reads of the result go through that reader too, and any value that is not as expected (a count that would reach 0, a length out of range)
//   leaves the label alone with one [RED] line.
// The namespace is exactly "ButtonLabels" and the key "game_playOnline" (the string table asset). Find takes FTextKeys, not FStrings (the first version passed FStrings, which the function takes as 16-byte keys, and found nothing): each is made once by the game's own constructor (main+0x177ed30), and the interned pointers it gives never change. Without the entry for about 60 seconds: one [RED] line, and the tries go on at a slower pace.
// Nothing runs without LAN play, and nothing needs restoring: a run with LAN play shows the label from its first tick on
enum { TXT_LABEL_MAX = 48 };
typedef struct { void *p, *ctrl, *pad; } ref3_t;   // 24 bytes: the compiler passes the result's address in x8 (AAPCS64), the callee writes 16
typedef struct { void *data; int32_t num, max; } fstr_t;
typedef ref3_t (*lm_find_fn)(void *mgr, const fstr_t *ns, const fstr_t *key, const fstr_t *src);
typedef void *(*lm_get_fn)(void);
typedef void (*lm_copy_fn)(fstr_t *dest, const char16_t *src, int32_t count, int32_t oldmax, int32_t align);
typedef void (*lm_bump_fn)(void *mgr, void *entry);
static int grd(void *dst, uint64_t a, size_t n) { return a >= 0x10000 && dm_guest_read_mapped(dst, (uintptr_t)a, n) == 0; }   // 0 pages unmapped or unreadable: a plain read of one would stop the host
static void label_red(const char *why) { static _Atomic int once; if (!atomic_exchange(&once, 1)) LOG("[RED] LAN: Online button label: %s: the label is left as it is", why); }
// "Play LAN" and the host's name, as UTF-16; returns its length
static int build_label(char16_t *out) {
    found_t live[FIND_MAX]; int pick; int nl = pick_host(live, &pick);
    char text[96]; const char sep[] = " \xc2\xb7 ";   // " · " in UTF-8
    int n = snprintf(text, sizeof text, "Play LAN");
    if (pick >= 0) n += snprintf(text + n, sizeof text - (size_t)n, "%s%s", sep, live[pick].name);
    else if (nl > 1) n += snprintf(text + n, sizeof text - (size_t)n, "%s%d games", sep, nl);
    int k = 0;
    for (const unsigned char *c = (const unsigned char *)text; *c && k < TXT_LABEL_MAX - 1; ) {   // UTF-8 to UTF-16 (the names are ASCII; the separator is two bytes)
        if (c[0] == 0xc2 && c[1] == 0xb7) { out[k++] = 0xb7; c += 2; }
        else if (c[0] < 0x80) out[k++] = c[0], c++;
        else out[k++] = '?', c++;
    }
    out[k] = 0;
    return k;
}
static void label_shown(const char16_t *t, int len, char *out, size_t cap) {   // printable ASCII as it is, the rest as a backslash, u and four hex digits, for the log
    size_t k = 0;
    for (int i = 0; i < len && k + 8 < cap; i++) {
        if (t[i] >= 0x20 && t[i] < 0x7f) out[k++] = (char)t[i]; else k += (size_t)snprintf(out + k, cap - k, "\\u%04x", t[i]);
    }
    out[k] = 0;
}
typedef struct { const char16_t *p; uint32_t hash, pad; } ftextkey_t;   // FTextKey: an interned, never-freed UTF-16 string and its hash (16 bytes)
typedef void (*lm_key_fn)(ftextkey_t *out, const fstr_t *in);
// An FTextKey's text as read back through the guest reader, for the log (the key's pointer must lead to the characters)
static void key_text(const ftextkey_t *k, char *out, size_t cap) {
    char16_t b[40]; out[0] = 0;
    if (!grd(b, (uint64_t)(uintptr_t)k->p, 2)) { snprintf(out, cap, "(unreadable)"); return; }
    size_t n = 0; for (; n < 39; n++) { if (!grd(&b[n], (uint64_t)(uintptr_t)(k->p + n), 2) || !b[n]) break; }
    b[n] = 0; label_shown(b, (int)n, out, cap);
}
// FindDisplayString for a key; the caller drops the reference of a found result
static ref3_t lm_find(void *mgr, const ftextkey_t *ns, const ftextkey_t *key) { return ((lm_find_fn)((const uint8_t *)g.m->base + g.b->lm_find))(mgr, (const fstr_t *)ns, (const fstr_t *)key, NULL); }
static void label_tick(void) {
    static uint64_t at, first; static int tries, red_done, found_logged, keys_ok; static ftextkey_t nsK, keyK; static char16_t orig[TXT_LABEL_MAX]; static int have_orig;
    uint64_t t = now_ms();
    if (!first) first = t;
    if (at && t - at < (!found_logged && t - first > 60000 ? 5000 : 500)) return;
    at = t;
    const uint8_t *base = g.m->base;
    void *engine = rd(base + g.b->gengine_ptr, 0);
    if (!engine || !rd(engine, g.b->viewport_off) || !rd(rd(engine, g.b->viewport_off), g.b->gi_off)) return;   // the game is not ready: the engine's text system may not be
    char16_t want[TXT_LABEL_MAX]; int wlen = build_label(want);
    void *mgr = ((lm_get_fn)(base + g.b->lm_get))();
    if (!mgr) return;
    if (!keys_ok) {   // the manager's lookups take FTextKeys, built by the game's own constructor (main+0x177ed30: an FString in, the interned pointer and hash out; it takes its own lock)
        static const char16_t ns[] = u"ButtonLabels", key[] = u"game_playOnline";
        fstr_t nsS = { (void *)ns, 13, 13 }, keyS = { (void *)key, 16, 16 };
        ((lm_key_fn)(base + g.b->lm_key))(&nsK, &nsS); ((lm_key_fn)(base + g.b->lm_key))(&keyK, &keyS);
        char a[64], b[64]; key_text(&nsK, a, sizeof a); key_text(&keyK, b, sizeof b);
        LOG("LAN: Online button label: keys: namespace %p hash %#x \"%s\", key %p hash %#x \"%s\"", (const void *)nsK.p, nsK.hash, a, (const void *)keyK.p, keyK.hash, b);
        if (!nsK.p || !keyK.p || !nsK.hash || !keyK.hash || strcmp(a, "ButtonLabels") || strcmp(b, "game_playOnline")) { label_red("the keys the game's constructor made are not as expected"); keys_ok = -1; return; }
        keys_ok = 1;
    }
    if (keys_ok < 0) return;
    // The manager's own lock (its mutex at +8, recursive: Find and the bump take it again) is held from the lookup to the end, as the engine holds it when it changes a display string (GetDisplayString,
    // main+0x17838dc..0x1783914: the assign and the bump happen between its lock and unlock): the string is not reallocated under another thread's read
    void *lock = (uint8_t *)mgr + 8;
    if (!((int (*)(void *))(base + g.b->lm_trylock))(lock)) ((void (*)(void *))(base + g.b->lm_lock))(lock);
    ref3_t r = lm_find(mgr, &nsK, &keyK);
    if (!r.p) {   // the string table is not loaded yet: later
        if (!found_logged && ++tries >= 120 && !red_done) { red_done = 1; LOG("[RED] LAN: Online button label: no entry ButtonLabels/game_playOnline in the localization manager: the label stays"); }
        goto unlock;
    }
    if (!found_logged) { found_logged = 1; LOG("LAN: Online button label: found the entry ButtonLabels/game_playOnline"); }
    // the result carries one reference: read the count first (it must stay above 0 after dropping it: the manager holds its own)
    int32_t refs = 0; fstr_t cur;
    if (!r.ctrl || !grd(&refs, (uint64_t)(uintptr_t)r.ctrl + 8, 4) || refs < 2) { label_red("the entry's reference count is not as expected"); keys_ok = -2; goto unlock; }   // no more lookups this run: at most this one reference is ever kept
    if (!grd(&cur, (uint64_t)(uintptr_t)r.p, sizeof cur) || cur.num < 1 || cur.num > 64 || cur.max < cur.num) { label_red("the entry's string is not as expected"); goto drop; }
    char16_t now[64];
    if (!grd(now, (uint64_t)(uintptr_t)cur.data, (size_t)cur.num * 2) || now[cur.num - 1] != 0) { label_red("the entry's text is not readable"); goto drop; }
    static const char16_t own[] = u"Play LAN";
    if (!have_orig && cur.num <= TXT_LABEL_MAX && !(cur.num >= 9 && !memcmp(now, own, 16))) { memcpy(orig, now, (size_t)cur.num * 2); have_orig = 1; char sh[160]; label_shown(orig, cur.num - 1, sh, sizeof sh); LOG("LAN: Online button label: the game's own text is \"%s\"", sh); }
    if (cur.num - 1 == wlen && !memcmp(now, want, (size_t)wlen * 2)) goto drop;   // the label stands
    {
        fstr_t *s = (fstr_t *)r.p;
        ((lm_copy_fn)(base + g.b->lm_copy))(s, want, wlen + 1, cur.max, 0);   // copied by the game's own string code, into its own allocation
        ((lm_bump_fn)(base + g.b->lm_bump))(mgr, (void *)&r);   // the text's revision: the next paint builds it again. Its argument is the entry as the manager holds it, a shared reference {FString*, controller*}: Find's result has that pair first (GetDisplayString passes its table entry at main+0x1783910; a pointer to a word holding the FString* crashed the host at main+0x17a6a8c, which copies the pair into the revision map and counts the second word as a controller)
        char shown[160]; label_shown(want, wlen, shown, sizeof shown);
        LOG("LAN: Online button label: \"%s\"", shown);
    }
drop:
    atomic_fetch_sub((_Atomic int32_t *)r.ctrl + 2, 1);   // the reference Find took (controller + 8)
unlock:
    ((void (*)(void *))(base + g.b->lm_unlock))(lock);
}

// ---- for the launcher's in-game panel (libnxlaunch: Native.lanInfo, lanJoin, lanJoinState) ----
// Text for the panel: line 1 this device's address (empty when it has none), then one line per game heard: "<name>\t<ip>:<port>". size 0 when LAN play is off here
__attribute__((visibility("default"))) size_t nxhost_lan_info(char *out, size_t cap) {
    if (!atomic_load(&g.init)) join_init();
    if (!g.on || !cap) return 0;
    atomic_store(&g_info_at, now_ms());   // the panel is looking: queries go out for the next 3 seconds
    uint32_t ip = 0, m = 0, gw = 0; int have = dm_lan_ip_config(&ip, &m, &gw);
    size_t n = 0; unsigned a = ntohl(ip);
    if (have) n += (size_t)snprintf(out + n, cap - n, "%u.%u.%u.%u", a >> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255);
    if (n < cap) out[n++] = '\n';
    found_t live[FIND_MAX]; int nl = live_list(live);
    for (int i = 1; i < nl; i++) for (int j = i; j > 0 && ntohl(live[j].ip_be) < ntohl(live[j - 1].ip_be); j--) { found_t x = live[j]; live[j] = live[j - 1]; live[j - 1] = x; }   // a stable order: by address
    for (int i = 0; i < nl && n + 80 < cap; i++) {
        unsigned f = ntohl(live[i].ip_be);
        n += (size_t)snprintf(out + n, cap - n, "%s\t%u.%u.%u.%u:%u\n", live[i].name, f >> 24, (f >> 16) & 255, (f >> 8) & 255, f & 255, live[i].port);
    }
    if (n >= cap) n = cap - 1;
    out[n] = 0;
    return n ? n : 1;
}
// Ask to join "<ip>[:port]": the game's thread does it at its next controller read. 1 asked, 0 LAN play is not on here (or this build has no addresses), -1 not an address of this network
__attribute__((visibility("default"))) int nxhost_lan_join(const char *addr) {
    if (!atomic_load(&g.init)) join_init();
    if (!g.on) return 0;
    uint32_t ip; unsigned port;
    if (!addr || !parse_target(addr, &ip, &port, NULL, 0)) return -1;
    if (!dm_fs_save_mounted()) return 0;   // the game has not loaded its save: "not ready" for the panel (its toast says to wait for the title menu)
    atomic_store(&g_pick_ip, ip); atomic_store(&g_pick_port, port);   // the Online button joins this one while it is heard
    atomic_store(&g_req_online, 0); atomic_store(&g_state, 1); atomic_store(&g_req_ip, ip); atomic_store(&g_req_port, port); atomic_store(&g_req, 1);
    return 1;
}
// The game the Online button joined last, "<ip>" (the game's port is 7777: the address is the one DM_COOP=join:<ip> takes), for the launcher to keep (LanNotice, on NOTICE_JOINED); 0 when none
__attribute__((visibility("default"))) size_t nxhost_lan_last(char *out, size_t cap) {
    uint32_t ip = atomic_load(&g_last_ip), a = ntohl(ip);
    if (!ip || !cap) return 0;
    int n = snprintf(out, cap, "%u.%u.%u.%u", a >> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255);
    return n > 0 ? (size_t)n : 0;
}
// 0 nothing asked, 1 waiting for the game's thread, 2 started, 3 the game was not ready, 4 the address has answered, 5 it has not within 10 seconds
__attribute__((visibility("default"))) int nxhost_lan_join_state(void) {
    int st = atomic_load(&g_state);
    if (st != 2) return st;
    if (dm_lan_join_heard()) return 4;
    return now_ms() - atomic_load(&g_join_at) >= JOIN_WAIT_MS ? 5 : 2;
}
