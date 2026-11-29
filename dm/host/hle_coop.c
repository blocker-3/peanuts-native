// The host side of local wireless over IP (hle_coop.h): the one co-op node of the process and the glue the nn::ldn / nn::socket hooks share.
#include "hle.h"
#include "dm.h"
#include "hle_coop.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#if NX_COOP_VENDOR
void dm_guest_sleep_ns(int64_t ns);   // hle_thread.c

static _Atomic uint64_t g_ldn_binding;
static coop_node *g_node;
static pthread_once_t g_node_once = PTHREAD_ONCE_INIT;
void dm_coop_set_event(void *ev) { atomic_store(&g_ldn_binding, ev ? hle_system_event_binding(ev) : 0); }
static void c_log(void *u, const char *line) { (void)u; if (!strncmp(line, "[RED] ", 6)) LOG("[RED] coop: %s", line + 6); else LOG("coop: %s", line); }   // red lines keep [RED] first
static void c_sleep(void *u, int64_t ns) { (void)u; dm_guest_sleep_ns(ns); }
static void c_state(void *u, int st) { (void)u; LOG("coop: ldn state %d", st); uint64_t binding = atomic_load(&g_ldn_binding); if (binding) hle_signal_system_event_binding(binding); }
static const char *c_build(void *u) { (void)u; return dm_main_build(); }
static uint64_t c_mods(void *u, char *what, size_t n) { (void)u; if (what && n) what[0] = 0; return 0; }   // the host applies no gameplay mods: peers compare "none"
// What the room shows the others: the profile's game name and title ID (none in a host built for no one title)
static void c_game(void *u, char *name, size_t n, uint64_t *id, char *ver, size_t vn) {
    (void)u; if (vn) ver[0] = 0;
#if defined(DM_GAME_NAME) && defined(DM_GAME_PROGRAM_ID)
    snprintf(name, n, "%s", DM_GAME_NAME); *id = DM_GAME_PROGRAM_ID;
#else
    if (n) name[0] = 0; *id = 0;
#endif
}

// DM_COOP unset, empty, "off" or "0": no node and no log line, so a run without it is the run it was before. The adapter does not echo the value; the dependency's diagnostics can contain addresses and room codes, so redact logs before sharing
static void node_make(void) {
    const char *e = getenv("DM_COOP");
    if (!e || !*e || !strcmp(e, "off") || !strcmp(e, "0")) return;
    coop_hooks h; memset(&h, 0, sizeof h);
    h.log = c_log; h.sleep_ns = c_sleep; h.on_state = c_state; h.build = c_build; h.mods = c_mods; h.game = c_game;
    g_node = coop_env_node(&h);
    if (g_node) LOG("coop: co-op node up (DM_COOP set), main build %.16s", dm_main_build());
    else LOG("[RED] coop: DM_COOP is set but not valid (join:<IPv4>[:port] | host[:port]; a non-LAN address needs DM_COOP_INTERNET=1): no co-op node, local wireless stays off");
}
coop_node *dm_coop_node(void) { pthread_once(&g_node_once, node_make); return g_node; }
int dm_coop_vfd(int fd) { coop_node *n = dm_coop_node(); return n && fd >= COOP_FD_BASE && coop_vnet_is(n, fd); }
int dm_coop_ret(int64_t r) { if (r < 0) { dm_sk_seterr((int)-r); return -1; } return (int)r; }

// nifm's view of the room (in_addr words, network byte order): the member's room address and its /24 mask, as Eden's nifm answers its IP queries while its
// room member is connected. 0 when there is no node or no address yet
int dm_coop_room_ip(uint32_t *ip, uint32_t *mask) {
    coop_node *n = dm_coop_node(); uint32_t a = 0, m = 0;
    if (!n || coop_ldn_ipv4(n, &a, &m) != 0) return 0;
    if (ip) *ip = __builtin_bswap32(a);
    if (mask) *mask = __builtin_bswap32(m);
    return 1;
}

// A call is logged when its answer differs from that function's last one: a game polls GetState every frame, and those repeats would use up
// the 400 lines before the calls that matter (Scan, CreateNetwork, Connect).
void dm_coop_trace(const char *fn, int64_t r) {
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static struct { const char *fn; int64_t r; } last[48];
    static int lines;
    if (!dm_coop_node()) return;
    pthread_mutex_lock(&mu);
    int i = 0, quiet = 0;
    while (i < 48 && last[i].fn && last[i].fn != fn) i++;
    if (i < 48) { quiet = last[i].fn == fn && last[i].r == r; last[i].fn = fn; last[i].r = r; }
    int log = !quiet && lines < 400;
    if (log) lines++;
    pthread_mutex_unlock(&mu);
    if (log) LOG("coop: %s -> %#llx", fn, (unsigned long long)r);
}
#endif
