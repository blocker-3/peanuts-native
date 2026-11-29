// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Peanuts Native contributors
// Standalone test of the co-op module (dm/peanuts/coop_eden): the codec, the zstd frames, a room of two nodes on loopback (one hosts it, both join), the LDN
// emulation and the virtual UDP sockets. Two nodes live in one process: coop_env_node copies its settings from the environment when it is called, so the
// test changes DM_COOP / DM_COOP_NICK between the two calls. Build: build_android.sh. Exit status 0 only when every case passed.
#include "../coop_eden.h"
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

// ---------- the harness ----------
static int g_case_fail, g_total_fail, g_cases;
#define CHECK(c) do { if (!(c)) { g_case_fail++; fprintf(stderr, "    check failed: %s (line %d)\n", #c, __LINE__); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); if (_a != _b) { g_case_fail++; \
    fprintf(stderr, "    check failed: %s == %s (%lld vs %lld, line %d)\n", #a, #b, _a, _b, __LINE__); } } while (0)
static void run_case(const char *name, void (*fn)(void)) {
    g_case_fail = 0; g_cases++;
    fprintf(stderr, "[ RUN  ] %s\n", name);
    fn();
    if (g_case_fail) { g_total_fail++; fprintf(stderr, "[ FAIL ] %s (%d failed checks)\n", name, g_case_fail); }
    else fprintf(stderr, "[ PASS ] %s\n", name);
}

// ---------- the hooks ----------
static void h_log(void *u, const char *line) { fprintf(stderr, "    [%s] %s\n", (const char *)u, line); }
static void h_sleep(void *u, int64_t ns) { (void)u; struct timespec t = {(time_t)(ns / 1000000000), (long)(ns % 1000000000)}; nanosleep(&t, NULL); }
static void h_state(void *u, int st) { (void)u; (void)st; }
static const char *h_build(void *u) { (void)u; return "0000000000000000"; }
static uint64_t h_mods(void *u, char *w, size_t n) { (void)u; if (n) w[0] = 0; return 0; }
static void h_game(void *u, char *name, size_t n, uint64_t *tid, char *ver, size_t vn) {
    (void)u; snprintf(name, n, "Test Game"); *tid = 0x0100000000001234ull; snprintf(ver, vn, "1.0.0");
}
static coop_hooks hooks(const char *tag) { coop_hooks h = {(void *)tag, h_log, h_sleep, h_state, h_build, h_mods, h_game}; return h; }

static void msleep(int ms) { h_sleep(NULL, (int64_t)ms * 1000000); }
static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }

// ---------- the nodes, shared by the room, LDN and socket cases ----------
static coop_node *g_host, *g_guest;
static uint16_t g_port;
static const uint64_t LCID = 0x0100000000001234ull;

static uint16_t free_udp_port(void) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a)) { perror("free_udp_port"); exit(2); }
    socklen_t l = sizeof a; getsockname(s, (struct sockaddr *)&a, &l);
    close(s);
    return ntohs(a.sin_port);
}
static int wait_ip(coop_node *n, int ms, uint32_t *ip) {   // joined once the room gave the node its fake address
    uint64_t t0 = now_ms();
    while (now_ms() - t0 < (uint64_t)ms) {
        uint32_t a = 0, m = 0;
        if (coop_ldn_ipv4(n, &a, &m) == 0) { *ip = a; return 1; }
        msleep(20);
    }
    return 0;
}

// ---------- 1. the codec ----------
static void t_codec(void) {
    ce_w w = {0};
    cw_u8(&w, 0xAB); cw_u16(&w, 0x1234); cw_u32(&w, 0xDEADBEEFu); cw_u64(&w, 0x0102030405060708ull);
    cw_str(&w, "hello"); const uint8_t raw[3] = {9, 8, 7}; cw_raw(&w, raw, 3); cw_vec(&w, raw, 3);
    CHECK(!w.bad);
    // big-endian on the wire
    static const uint8_t want[] = {0xAB, 0x12, 0x34, 0xDE, 0xAD, 0xBE, 0xEF, 1, 2, 3, 4, 5, 6, 7, 8, 0, 0, 0, 5, 'h', 'e', 'l', 'l', 'o', 9, 8, 7, 0, 0, 0, 3, 9, 8, 7};
    CHECK_EQ(w.n, sizeof want);
    CHECK(w.n == sizeof want && !memcmp(w.p, want, sizeof want));
    ce_r r = {w.p, w.n, 0, 0};
    CHECK_EQ(cr_u8(&r), 0xAB); CHECK_EQ(cr_u16(&r), 0x1234); CHECK(cr_u32(&r) == 0xDEADBEEFu); CHECK(cr_u64(&r) == 0x0102030405060708ull);
    char s[16]; cr_str(&r, s, sizeof s); CHECK(!strcmp(s, "hello"));
    uint8_t b[3]; cr_raw(&r, b, 3); CHECK(!memcmp(b, raw, 3));
    uint32_t len; const uint8_t *v = cr_vec(&r, &len); CHECK_EQ(len, 3); CHECK(v && !memcmp(v, raw, 3));
    CHECK(!r.bad); CHECK_EQ(r.at, w.n);
    char small[4]; ce_r r2 = {w.p + 15, w.n - 15, 0, 0}; cr_str(&r2, small, sizeof small);   // a string longer than the buffer is cut and terminated
    CHECK(!strcmp(small, "hel")); CHECK(!r2.bad);
    // truncated input sets bad, reads give zero
    ce_r t1 = {w.p, 3, 0, 0}; cr_u8(&t1); cr_u16(&t1); CHECK(!t1.bad); CHECK_EQ(cr_u32(&t1), 0); CHECK(t1.bad);
    ce_r t2 = {w.p, 2, 0, 0}; CHECK_EQ(cr_u16(&t2), 0xAB12); CHECK(!t2.bad); cr_u8(&t2); CHECK(t2.bad);
    ce_r t3 = {w.p, 12, 0, 0}; cr_u8(&t3); cr_u16(&t3); cr_u32(&t3); cr_u64(&t3); CHECK(t3.bad);
    const uint8_t lie[] = {0, 0, 0, 50, 'a'};   // a string that claims 50 bytes
    ce_r t4 = {lie, sizeof lie, 0, 0}; char o[8]; cr_str(&t4, o, sizeof o); CHECK(t4.bad); CHECK_EQ(o[0], 0);
    ce_r t5 = {lie, sizeof lie, 0, 0}; uint32_t l5; const uint8_t *v5 = cr_vec(&t5, &l5); CHECK(t5.bad); CHECK(!v5); CHECK_EQ(l5, 0);
    ce_r t6 = {w.p, 2, 0, 0}; uint8_t big[8]; cr_raw(&t6, big, 8); CHECK(t6.bad);
    free(w.p);
    // the packet parsers: a proxy packet and an LDN packet round trip, and a short one is refused
    ce_w p = {0};
    cw_u8(&p, ID_PROXY_PACKET); cw_u8(&p, 1); cw_raw(&p, "\xC0\xA8\x01\x01", 4); cw_u16(&p, 1234); cw_u8(&p, 1); cw_raw(&p, "\xC0\xA8\x01\x02", 4); cw_u16(&p, 5678);
    cw_u8(&p, EDEN_PROTO_UDP); cw_u8(&p, 1); cw_vec(&p, "xyz", 3);
    ce_proxy px; CHECK_EQ(ce_parse_proxy(p.p, p.n, &px), 0);
    CHECK_EQ(px.lport, 1234); CHECK_EQ(px.rport, 5678); CHECK(!memcmp(px.rip, "\xC0\xA8\x01\x02", 4)); CHECK_EQ(px.proto, EDEN_PROTO_UDP); CHECK_EQ(px.bcast, 1);
    CHECK_EQ(px.len, 3); CHECK(!memcmp(px.data, "xyz", 3));
    CHECK(ce_parse_proxy(p.p, p.n - 1, &px) != 0);
    free(p.p);
    ce_w q = {0};
    cw_u8(&q, ID_LDN_PACKET); cw_u8(&q, LDNP_CONNECT); cw_raw(&q, "\x01\x02\x03\x04", 4); cw_raw(&q, "\x05\x06\x07\x08", 4); cw_u8(&q, 0); cw_vec(&q, "ab", 2);
    ce_ldnp lp; CHECK_EQ(ce_parse_ldn(q.p, q.n, &lp), 0);
    CHECK_EQ(lp.type, LDNP_CONNECT); CHECK(!memcmp(lp.lip, "\x01\x02\x03\x04", 4)); CHECK(!memcmp(lp.rip, "\x05\x06\x07\x08", 4)); CHECK_EQ(lp.bcast, 0); CHECK_EQ(lp.len, 2);
    CHECK(ce_parse_ldn(q.p, 5, &lp) != 0);
    q.p[0] = ID_CHAT_MESSAGE; CHECK(ce_parse_ldn(q.p, q.n, &lp) != 0);
    free(q.p);
}

// ---------- 2. zstd ----------
static void zstd_round(size_t n) {
    uint8_t *src = malloc(n ? n : 1), *z = malloc(CE_ZSTD_BOUND(n)), *back = malloc(n ? n : 1);
    for (size_t i = 0; i < n; i++) src[i] = (uint8_t)(i * 131 + (i >> 8) * 7);
    size_t zn = ce_zstd_store(z, CE_ZSTD_BOUND(n), src, n);
    CHECK(zn > 0);
    long got = ce_zstd_load(back, n, z, zn);
    if (got != (long)n) fprintf(stderr, "    size %zu: stored %zu bytes, loaded %ld\n", n, zn, got);
    CHECK_EQ(got, (long)n);
    CHECK(!n || !memcmp(src, back, n));
    if (n) CHECK_EQ(ce_zstd_load(back, n - 1, z, zn), -1);   // a frame larger than the buffer
    CHECK_EQ(ce_zstd_store(z, CE_ZSTD_BOUND(n) - 1, src, n), 0);   // a buffer too small
    free(src); free(z); free(back);
}
static void t_zstd(void) {
    zstd_round(0); zstd_round(1); zstd_round(100); zstd_round(131072); zstd_round(131073); zstd_round(200000); zstd_round(300000); zstd_round(65507);
    uint8_t junk[16] = {1, 2, 3, 4, 5, 6, 7, 8}, out[64];
    CHECK_EQ(ce_zstd_load(out, sizeof out, junk, sizeof junk), -1);
}

// ---------- 3. the room ----------
static void t_room(void) {
    g_port = free_udp_port();
    char v[64];
    coop_hooks hh = hooks("host"), hg = hooks("guest");
    snprintf(v, sizeof v, "host:%u", g_port);
    setenv("DM_COOP", v, 1); setenv("DM_COOP_NICK", "HostNode", 1); unsetenv("DM_COOP_ROOM");
    g_host = coop_env_node(&hh);
    CHECK(g_host != NULL);
    if (!g_host) return;
    uint32_t ipa = 0;
    CHECK(wait_ip(g_host, 8000, &ipa));
    snprintf(v, sizeof v, "join:127.0.0.1:%u", g_port);
    setenv("DM_COOP", v, 1); setenv("DM_COOP_NICK", "GuestNode", 1);
    g_guest = coop_env_node(&hg);
    CHECK(g_guest != NULL);
    if (!g_guest) return;
    uint32_t ipb = 0;
    CHECK(wait_ip(g_guest, 8000, &ipb));
    fprintf(stderr, "    host %u.%u.%u.%u, guest %u.%u.%u.%u\n", ipa >> 24, ipa >> 16 & 255, ipa >> 8 & 255, ipa & 255, ipb >> 24, ipb >> 16 & 255, ipb >> 8 & 255, ipb & 255);
    CHECK_EQ(ipa >> 16, 0xC0A8); CHECK_EQ(ipb >> 16, 0xC0A8); CHECK(ipa != ipb);
    uint32_t a, m; coop_ldn_ipv4(g_host, &a, &m); CHECK(m == 0xFFFFFF00u);
    // the env checks: invalid settings give no node
    setenv("DM_COOP", "off", 1); CHECK(coop_env_node(&hh) == NULL);
    setenv("DM_COOP", "join:8.8.8.8", 1); CHECK(coop_env_node(&hh) == NULL);   // not a LAN address, no DM_COOP_INTERNET
    setenv("DM_COOP", "join:not-an-ip", 1); CHECK(coop_env_node(&hh) == NULL);
    setenv("DM_COOP", "bogus", 1); CHECK(coop_env_node(&hh) == NULL);
    unsetenv("DM_COOP"); CHECK(coop_env_node(&hh) == NULL);
}

// ---------- 4. LDN ----------
static int wait_nodes(coop_node *n, int want, int ms) {
    uint64_t t0 = now_ms();
    while (now_ms() - t0 < (uint64_t)ms) {
        ldn_network_info ni;
        if (coop_ldn_network_info(n, &ni) == 0 && ni.ldn.node_count == want) return 1;
        msleep(20);
    }
    return 0;
}
static void t_ldn(void) {
    if (!g_host || !g_guest) { CHECK(0 && "needs the room case"); return; }
    CHECK_EQ(coop_ldn_state(g_host), LDN_NONE);   // not initialized: the SDK's State_None
    CHECK_EQ(coop_ldn_open_ap(g_host), LDN_R_BAD_STATE);   // before Initialize
    CHECK_EQ(coop_ldn_initialize(g_host), 0); CHECK_EQ(coop_ldn_initialize(g_guest), 0);
    CHECK_EQ(coop_ldn_state(g_host), LDN_INITIALIZED);
    CHECK_EQ(coop_ldn_open_ap(g_host), 0); CHECK_EQ(coop_ldn_state(g_host), LDN_AP_OPENED);
    ldn_network_config nc; memset(&nc, 0, sizeof nc);
    nc.intent.local_communication_id = LCID; nc.intent.scene_id = 3; nc.channel = 6; nc.node_count_max = 4; nc.local_communication_version = 2;
    ldn_security_config sc; memset(&sc, 0, sizeof sc); sc.security_mode = 1;
    ldn_user_config uh; memset(&uh, 0, sizeof uh); strcpy((char *)uh.user_name, "Hosty");
    nc.node_count_max = 9; CHECK_EQ(coop_ldn_create_network(g_host, &nc, &sc, &uh), LDN_R_INVALID_NODE_COUNT); nc.node_count_max = 4;
    // advertise data set while the access point is open is the created network's (Mario Kart 8 Deluxe's Pia sets it first)
    uint8_t pre[8] = "pre-adv"; CHECK_EQ(coop_ldn_set_advertise(g_host, pre, sizeof pre), 0);
    CHECK_EQ(coop_ldn_create_network(g_host, &nc, &sc, &uh), 0);
    CHECK_EQ(coop_ldn_state(g_host), LDN_AP_CREATED);
    { ldn_network_info pi; CHECK_EQ(coop_ldn_network_info(g_host, &pi), 0); CHECK_EQ(pi.ldn.advertise_data_size, 8); CHECK(!memcmp(pi.ldn.advertise_data, pre, 8)); }
    uint8_t adv[16] = "advertised-data"; CHECK_EQ(coop_ldn_set_advertise(g_host, adv, sizeof adv), 0);
    CHECK_EQ(coop_ldn_set_advertise(g_host, adv, 4096), LDN_R_ADVERTISE_TOO_LARGE);
    ldn_network_info hi; CHECK_EQ(coop_ldn_network_info(g_host, &hi), 0);
    CHECK_EQ(hi.ldn.node_count, 1); CHECK_EQ(hi.ldn.node_count_max, 4); CHECK_EQ(hi.ldn.nodes[0].is_connected, 1); CHECK(!strcmp((char *)hi.ldn.nodes[0].user_name, "Hosty"));
    CHECK(hi.network_id.intent.local_communication_id == LCID);

    // the station: scan with a wrong ID finds nothing, with the right one finds the host
    CHECK_EQ(coop_ldn_open_station(g_guest), 0); CHECK_EQ(coop_ldn_state(g_guest), LDN_STATION_OPENED);
    ldn_scan_filter f; memset(&f, 0, sizeof f);
    ldn_network_info found[8]; int count = -1;
    f.flag = LDN_FILTER_LCID; f.network_id.intent.local_communication_id = LCID ^ 0xFF;
    CHECK_EQ(coop_ldn_scan(g_guest, found, &count, 8, &f, 0), 0); CHECK_EQ(count, 0);
    f.network_id.intent.local_communication_id = LCID;
    CHECK_EQ(coop_ldn_scan(g_guest, found, &count, 8, &f, 0), 0); CHECK_EQ(count, 1);
    // network type: the network is an Ldn one (2), as Eden's; a filter on General (1) skips it, on Ldn or All (3) finds it
    f.flag |= LDN_FILTER_NETWORK_TYPE; f.network_type = 1; CHECK_EQ(coop_ldn_scan(g_guest, found, &count, 8, &f, 0), 0); CHECK_EQ(count, 0);
    f.network_type = 3; CHECK_EQ(coop_ldn_scan(g_guest, found, &count, 8, &f, 0), 0); CHECK_EQ(count, 1);
    f.network_type = 2; CHECK_EQ(coop_ldn_scan(g_guest, found, &count, 8, &f, 0), 0); CHECK_EQ(count, 1);
    if (count != 1) return;
    CHECK_EQ(found[0].common.network_type, 2); CHECK_EQ(found[0].common.link_level, 2);
    CHECK(found[0].network_id.intent.local_communication_id == LCID); CHECK_EQ(found[0].network_id.intent.scene_id, 3);
    CHECK(!memcmp(found[0].common.ssid.raw, "YuzuFakeSsidForLdn", 18)); CHECK_EQ(found[0].ldn.advertise_data_size, 16);
    CHECK(!memcmp(found[0].ldn.advertise_data, adv, 16));

    ldn_user_config ug; memset(&ug, 0, sizeof ug); strcpy((char *)ug.user_name, "Guesty");
    CHECK_EQ(coop_ldn_connect(g_guest, &found[0], &sc, &ug, 2, 0), 0);
    CHECK_EQ(coop_ldn_state(g_guest), LDN_STATION_CONNECTED);
    CHECK(wait_nodes(g_host, 2, 3000)); CHECK(wait_nodes(g_guest, 2, 3000));
    ldn_network_info gi; CHECK_EQ(coop_ldn_network_info(g_guest, &gi), 0); CHECK_EQ(coop_ldn_network_info(g_host, &hi), 0);
    CHECK_EQ(gi.ldn.node_count, 2); CHECK_EQ(hi.ldn.node_count, 2);
    CHECK(!strcmp((char *)hi.ldn.nodes[1].user_name, "Guesty")); CHECK(!strcmp((char *)gi.ldn.nodes[0].user_name, "Hosty"));
    uint32_t ipa, ipb, mk; coop_ldn_ipv4(g_host, &ipa, &mk); coop_ldn_ipv4(g_guest, &ipb, &mk);
    CHECK(hi.ldn.nodes[0].ipv4 == ipa); CHECK(hi.ldn.nodes[1].ipv4 == ipb); CHECK(gi.ldn.nodes[1].ipv4 == ipb);
    CHECK_EQ(hi.ldn.nodes[1].node_id, 1);
    ldn_network_config gc; CHECK_EQ(coop_ldn_network_config(g_guest, &gc), 0);
    CHECK(gc.intent.local_communication_id == LCID); CHECK_EQ(gc.node_count_max, 4);
    ldn_security_parameter sp; CHECK_EQ(coop_ldn_security_parameter(g_guest, &sp), 0); CHECK(sp.session_id.high == hi.network_id.session.high && sp.session_id.low == hi.network_id.session.low);

    // the station leaves: the access point sees one node again
    CHECK_EQ(coop_ldn_disconnect(g_guest), 0);
    CHECK_EQ(coop_ldn_state(g_guest), LDN_STATION_OPENED); CHECK_EQ(coop_ldn_disconnect_reason(g_guest), LDN_DR_BY_USER);
    CHECK(wait_nodes(g_host, 1, 3000));
    CHECK_EQ(coop_ldn_disconnect(g_guest), LDN_R_BAD_STATE);

    // connect again, then the host destroys its network: the station falls back to StationOpened
    CHECK_EQ(coop_ldn_scan(g_guest, found, &count, 8, &f, 0), 0); CHECK_EQ(count, 1);
    CHECK_EQ(coop_ldn_connect(g_guest, &found[0], &sc, &ug, 2, 0), 0);
    CHECK(wait_nodes(g_host, 2, 3000));
    CHECK_EQ(coop_ldn_destroy_network(g_host), 0); CHECK_EQ(coop_ldn_state(g_host), LDN_AP_OPENED);
    uint64_t t0 = now_ms(); while (coop_ldn_state(g_guest) == LDN_STATION_CONNECTED && now_ms() - t0 < 3000) msleep(20);
    CHECK_EQ(coop_ldn_state(g_guest), LDN_STATION_OPENED); CHECK_EQ(coop_ldn_disconnect_reason(g_guest), LDN_DR_DESTROYED_BY_USER);
    // with the network gone a scan finds nothing
    CHECK_EQ(coop_ldn_scan(g_guest, found, &count, 8, &f, 0), 0); CHECK_EQ(count, 0);
    CHECK_EQ(coop_ldn_close_station(g_guest), 0);
}

// ---------- 5. virtual UDP ----------
static void sa(uint8_t b[16], uint32_t ip, uint16_t port) {   // Horizon's sockaddr_in
    memset(b, 0, 16); b[0] = 16; b[1] = 2; b[2] = (uint8_t)(port >> 8); b[3] = (uint8_t)port;
    b[4] = (uint8_t)(ip >> 24); b[5] = (uint8_t)(ip >> 16); b[6] = (uint8_t)(ip >> 8); b[7] = (uint8_t)ip;
}
static uint32_t sa_ip(const uint8_t b[16]) { return (uint32_t)b[4] << 24 | (uint32_t)b[5] << 16 | (uint32_t)b[6] << 8 | b[7]; }
static uint16_t sa_port(const uint8_t b[16]) { return (uint16_t)(b[2] << 8 | b[3]); }
static int64_t recv_wait(coop_node *n, int fd, void *buf, size_t len, uint8_t from[16], int ms) {
    uint64_t t0 = now_ms(); int64_t r;
    for (;;) {
        unsigned al = 16;
        r = coop_vnet_recvfrom(n, fd, buf, len, 0x80 /* MSG_DONTWAIT */, from, &al);
        if (r != -COOP_EAGAIN || now_ms() - t0 > (uint64_t)ms) return r;
        msleep(5);
    }
}
static void t_udp(void) {
    if (!g_host || !g_guest) { CHECK(0 && "needs the room case"); return; }
    uint32_t ipa, ipb, mk; coop_ldn_ipv4(g_host, &ipa, &mk); coop_ldn_ipv4(g_guest, &ipb, &mk);
    CHECK_EQ(coop_vnet_socket(g_host, 2, 1, 0), -100);          // a stream socket: ENETDOWN
    CHECK_EQ(coop_vnet_socket(g_host, 1, 2, 0), -97);          // AF_UNIX: EAFNOSUPPORT
    int64_t fa = coop_vnet_socket(g_host, 2, 2, 0), fb = coop_vnet_socket(g_guest, 2, 2, 0);
    CHECK(fa >= COOP_FD_BASE && fb >= COOP_FD_BASE);
    CHECK(coop_vnet_is(g_host, (int)fa)); CHECK(!coop_vnet_is(g_host, 5));
    uint8_t ad[16], bd[16], from[16]; unsigned al;
    sa(ad, 0, 7000); sa(bd, 0, 7001);
    CHECK_EQ(coop_vnet_bind(g_host, (int)fa, ad, 16), 0); CHECK_EQ(coop_vnet_bind(g_guest, (int)fb, bd, 16), 0);
    CHECK_EQ(coop_vnet_bind(g_host, (int)fa, ad, 16), -22);    // already bound
    int64_t fa2 = coop_vnet_socket(g_host, 2, 2, 0);
    CHECK_EQ(coop_vnet_bind(g_host, (int)fa2, ad, 16), -98);   // EADDRINUSE
    coop_vnet_close(g_host, (int)fa2);
    CHECK_EQ(coop_vnet_close(g_host, (int)fa2), -9);

    // non-blocking with nothing queued: EAGAIN; FIONREAD 0
    int32_t on = 1; int32_t avail = -1;
    CHECK_EQ(coop_vnet_ioctl(g_guest, (int)fb, 0x8004667Eu, &on), 0);          // FIONBIO
    CHECK_EQ(coop_vnet_fcntl(g_guest, (int)fb, 3, 0) & 0x800, 0x800);                // F_GETFL shows O_NONBLOCK
    al = 16; uint8_t buf[256];
    CHECK_EQ(coop_vnet_recvfrom(g_guest, (int)fb, buf, sizeof buf, 0, from, &al), -COOP_EAGAIN);
    CHECK_EQ(coop_vnet_ioctl(g_guest, (int)fb, 0x4004667Fu, &avail), 0); CHECK_EQ(avail, 0);
    coop_pollfd pf = {(int32_t)fb, 1, 0};
    coop_vnet_poll(g_guest, &pf, 1, 0);
    CHECK_EQ(pf.revents & 1, 0);

    // A -> B, to B's fake address
    uint8_t to[16]; sa(to, ipb, 7001);
    const char msg[] = "hello from host";
    CHECK_EQ(coop_vnet_sendto(g_host, (int)fa, msg, sizeof msg, 0, to, 16), (int64_t)sizeof msg);
    int64_t r = recv_wait(g_guest, (int)fb, buf, sizeof buf, from, 3000);
    CHECK_EQ(r, (int64_t)sizeof msg); CHECK(r == (int64_t)sizeof msg && !memcmp(buf, msg, sizeof msg));
    CHECK(sa_ip(from) == ipa); CHECK_EQ(sa_port(from), 7000); CHECK_EQ(from[1], 2);
    // B -> A, and FIONREAD reports the next datagram's size, poll reports readable
    sa(to, ipa, 7000);
    uint8_t big[1000]; for (size_t i = 0; i < sizeof big; i++) big[i] = (uint8_t)i;
    CHECK_EQ(coop_vnet_sendto(g_guest, (int)fb, big, sizeof big, 0, to, 16), (int64_t)sizeof big);
    uint64_t t0 = now_ms(); do { msleep(5); coop_vnet_ioctl(g_host, (int)fa, 0x4004667Fu, &avail); } while (!avail && now_ms() - t0 < 3000);
    CHECK_EQ(avail, 1000);
    pf.fd = (int32_t)fa; pf.events = 1; CHECK_EQ(coop_vnet_poll(g_host, &pf, 1, 100), 1); CHECK_EQ(pf.revents & 1, 1);
    al = 16; CHECK_EQ(coop_vnet_recvfrom(g_host, (int)fa, buf, 100, 0x2 /* MSG_PEEK */, from, &al), 100);   // peek: the datagram stays, cut to the buffer
    CHECK_EQ(coop_vnet_ioctl(g_host, (int)fa, 0x4004667Fu, &avail), 0); CHECK_EQ(avail, 1000);
    uint8_t big2[1000]; r = recv_wait(g_host, (int)fa, big2, sizeof big2, from, 1000);
    CHECK_EQ(r, 1000); CHECK(!memcmp(big, big2, 1000)); CHECK(sa_ip(from) == ipb); CHECK_EQ(sa_port(from), 7001);
    al = 16; CHECK_EQ(coop_vnet_recvfrom(g_host, (int)fa, buf, sizeof buf, 0x80, from, &al), -COOP_EAGAIN);
    // a larger datagram
    size_t huge_n = 60000; uint8_t *huge = malloc(huge_n), *huge2 = malloc(huge_n);
    for (size_t i = 0; i < huge_n; i++) huge[i] = (uint8_t)(i * 31);
    CHECK_EQ(coop_vnet_sendto(g_guest, (int)fb, huge, huge_n, 0, to, 16), (int64_t)huge_n);
    r = recv_wait(g_host, (int)fa, huge2, huge_n, from, 3000); CHECK_EQ(r, (int64_t)huge_n); CHECK(r == (int64_t)huge_n && !memcmp(huge, huge2, huge_n));
    free(huge); free(huge2);

    // broadcast with SO_BROADCAST to the subnet's .255, and the limited broadcast address; only the other node gets it
    sa(to, (ipa & 0xFFFFFF00u) | 255, 7001);
    int32_t bc = 1;
    CHECK_EQ(coop_vnet_setsockopt(g_host, (int)fa, 0xFFFF, 0x20, &bc, 4), 0);
    int32_t got = 0; unsigned gl4 = 4; CHECK_EQ(coop_vnet_getsockopt(g_host, (int)fa, 0xFFFF, 0x20, &got, &gl4), 0); CHECK(got != 0);
    const char bm[] = "broadcast!";
    CHECK_EQ(coop_vnet_sendto(g_host, (int)fa, bm, sizeof bm, 0, to, 16), (int64_t)sizeof bm);
    r = recv_wait(g_guest, (int)fb, buf, sizeof buf, from, 3000);
    CHECK_EQ(r, (int64_t)sizeof bm); CHECK(r == (int64_t)sizeof bm && !memcmp(buf, bm, sizeof bm)); CHECK(sa_ip(from) == ipa); CHECK_EQ(sa_port(from), 7000);
    al = 16; CHECK_EQ(coop_vnet_recvfrom(g_host, (int)fa, buf, sizeof buf, 0x80, from, &al), -COOP_EAGAIN);   // not echoed to the sender
    sa(to, 0xFFFFFFFFu, 7000);
    CHECK_EQ(coop_vnet_sendto(g_guest, (int)fb, bm, sizeof bm, 0, to, 16), (int64_t)sizeof bm);
    r = recv_wait(g_host, (int)fa, buf, sizeof buf, from, 3000); CHECK_EQ(r, (int64_t)sizeof bm); CHECK(sa_ip(from) == ipb);

    // a send to a port nobody bound is dropped; a send to ourselves loops back without the room
    sa(to, ipb, 9999); CHECK_EQ(coop_vnet_sendto(g_host, (int)fa, msg, sizeof msg, 0, to, 16), (int64_t)sizeof msg);
    CHECK_EQ(recv_wait(g_guest, (int)fb, buf, sizeof buf, from, 300), -COOP_EAGAIN);
    sa(to, ipa, 7000); CHECK_EQ(coop_vnet_sendto(g_host, (int)fa, msg, sizeof msg, 0, to, 16), (int64_t)sizeof msg);
    r = recv_wait(g_host, (int)fa, buf, sizeof buf, from, 500); CHECK_EQ(r, (int64_t)sizeof msg); CHECK(sa_ip(from) == ipa);

    // a blocking socket with a receive timeout gives EAGAIN after it; sendto with no address and no connect: EDESTADDRREQ
    int64_t fc = coop_vnet_socket(g_guest, 2, 2, 0); uint8_t cd[16]; sa(cd, 0, 7002);
    CHECK_EQ(coop_vnet_bind(g_guest, (int)fc, cd, 16), 0);
    int64_t tv[2] = {0, 150000}; CHECK_EQ(coop_vnet_setsockopt(g_guest, (int)fc, 0xFFFF, 0x1006, tv, 16), 0);
    t0 = now_ms(); al = 16; CHECK_EQ(coop_vnet_recvfrom(g_guest, (int)fc, buf, sizeof buf, 0, from, &al), -COOP_EAGAIN);
    uint64_t dt = now_ms() - t0; CHECK(dt >= 100 && dt < 2000);
    CHECK_EQ(coop_vnet_sendto(g_guest, (int)fc, msg, sizeof msg, 0, NULL, 0), -89);
    unsigned gl = 16; CHECK_EQ(coop_vnet_getsockname(g_guest, (int)fc, from, &gl), 0); CHECK_EQ(sa_port(from), 7002);
    CHECK_EQ(coop_vnet_getpeername(g_guest, (int)fc, from, &gl), -107);
    // connect() sets the destination, an unbound socket gets a port; getpeername answers
    int64_t fd2 = coop_vnet_socket(g_host, 2, 2, 0); sa(to, ipb, 7001);
    CHECK_EQ(coop_vnet_connect(g_host, (int)fd2, to, 16), 0);
    gl = 16; CHECK_EQ(coop_vnet_getpeername(g_host, (int)fd2, from, &gl), 0); CHECK(sa_ip(from) == ipb);
    gl = 16; CHECK_EQ(coop_vnet_getsockname(g_host, (int)fd2, from, &gl), 0); CHECK(sa_port(from) >= 49152);
    CHECK_EQ(coop_vnet_sendto(g_host, (int)fd2, msg, sizeof msg, 0, NULL, 0), (int64_t)sizeof msg);
    r = recv_wait(g_guest, (int)fb, buf, sizeof buf, from, 3000); CHECK_EQ(r, (int64_t)sizeof msg); CHECK(sa_ip(from) == ipa);
    // closed descriptors answer EBADF
    CHECK_EQ(coop_vnet_close(g_host, (int)fd2), 0); CHECK_EQ(coop_vnet_sendto(g_host, (int)fd2, msg, 4, 0, to, 16), -9);
    CHECK_EQ(coop_vnet_recvfrom(g_host, (int)fd2, buf, 4, 0, NULL, NULL), -9);
    coop_vnet_close(g_host, (int)fa); coop_vnet_close(g_guest, (int)fb); coop_vnet_close(g_guest, (int)fc);
}

int main(void) {
    setvbuf(stderr, NULL, _IONBF, 0);
    run_case("codec", t_codec);
    run_case("zstd", t_zstd);
    run_case("room", t_room);
    run_case("ldn", t_ldn);
    run_case("virtual_udp", t_udp);
    fprintf(stderr, "%s: %d of %d cases passed\n", g_total_fail ? "FAILED" : "OK", g_cases - g_total_fail, g_cases);
    fflush(NULL);
    _exit(g_total_fail ? 1 : 0);   // the nodes' network threads run for the life of the process
}
