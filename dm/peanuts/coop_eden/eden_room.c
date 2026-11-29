// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Peanuts Native contributors
// SPDX-FileCopyrightText: Eden Emulator Project, yuzu Emulator Project, Citra Emulator Project (src/network/room_member.cpp: the client this ports)
// The node: its settings from the environment, and the network thread, which alone calls ENet. It joins the room (or hosts one, eden_server.c, and joins it over
// loopback), keeps the member list and the fake address, hands LDN and proxy packets to coop_ldn.c / coop_vnet.c, and sends what they queue. A lost or refused
// connection is tried again every few seconds for the life of the process.
#include "coop_eden.h"
#include <enet/enet.h>
#include <arpa/inet.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

void ce_log(coop_node *n, const char *fmt, ...) {
    char line[512]; va_list a; va_start(a, fmt); vsnprintf(line, sizeof line, fmt, a); va_end(a);
    if (n->h.log) n->h.log(n->h.user, line);
}
void ce_sleep(coop_node *n, int64_t ns) {
    if (n->h.sleep_ns) { n->h.sleep_ns(n->h.user, ns); return; }
    struct timespec t = {ns / 1000000000, ns % 1000000000}; nanosleep(&t, NULL);
}
void ce_lock(coop_node *n) { pthread_mutex_lock(&n->mu); }
void ce_unlock(coop_node *n) {
    int fire = n->fire, st = (int)n->ldn.state; n->fire = 0;
    pthread_mutex_unlock(&n->mu);
    if (fire && n->h.on_state) n->h.on_state(n->h.user, st);
}
int ce_local_ip(coop_node *n, uint8_t ip[4]) { if (n->room != ROOM_JOINED) return 0; memcpy(ip, n->fake_ip, 4); return 1; }

static void queue(coop_node *n, const uint8_t *d, size_t len) {
    ce_msg *m = malloc(sizeof *m + len);
    if (!m) return;
    m->next = NULL; m->n = len; memcpy(m->d, d, len);
    pthread_mutex_lock(&n->send_mu);
    if (n->sq_n >= 4096) { pthread_mutex_unlock(&n->send_mu); free(m); return; }   // the room is gone or far behind: drop, as a full radio would
    if (n->sq_tail) n->sq_tail->next = m; else n->sq_head = m;
    n->sq_tail = m; n->sq_n++;
    pthread_mutex_unlock(&n->send_mu);
}
int ce_send(coop_node *n, const ce_w *w) {
    if (n->room != ROOM_JOINED || w->bad || !w->n) return 0;
    queue(n, w->p, w->n);
    return 1;
}

static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }

// ---------- messages from the room ----------
static void on_room_information(coop_node *n, const uint8_t *m, size_t len) {
    ce_r r = {m, len, 1, 0};
    char s[256];
    cr_str(&r, s, sizeof s); cr_str(&r, s, sizeof s);   // name, description
    cr_u32(&r); cr_u16(&r);                             // slots, port
    cr_str(&r, s, sizeof s); cr_str(&r, s, sizeof s);   // preferred game, host
    uint32_t count = cr_u32(&r);
    uint8_t ips[ROOM_MAX][4]; int k = 0;
    for (uint32_t i = 0; i < count && !r.bad; i++) {
        uint8_t ip[4];
        cr_str(&r, s, sizeof s); cr_raw(&r, ip, 4); cr_str(&r, s, sizeof s); cr_u64(&r); cr_str(&r, s, sizeof s);
        cr_str(&r, s, sizeof s); cr_str(&r, s, sizeof s); cr_str(&r, s, sizeof s);   // username, display name, avatar
        if (k < ROOM_MAX) memcpy(ips[k++], ip, 4);
    }
    if (r.bad) { ce_log(n, "[RED] room: a room information message that does not parse (%zu bytes)", len); return; }
    ce_lock(n);
    memcpy(n->members, ips, sizeof ips); n->nmembers = k;
    ldn_on_members(n);
    ce_unlock(n);
}

static const char *refusal(uint8_t id) {
    switch (id) {
    case ID_NAME_COLLISION: return "the nickname is taken or not valid (4 to 20 of A-Z a-z 0-9 space . _ -; DM_COOP_NICK)";
    case ID_IP_COLLISION: return "the address is taken";
    case ID_VERSION_MISMATCH: return "the room speaks another protocol version";
    case ID_WRONG_PASSWORD: return "wrong password (DM_COOP_ROOM)";
    case ID_ROOM_IS_FULL: return "the room is full";
    case ID_CLOSE_ROOM: return "the room was closed";
    case ID_HOST_KICKED: return "kicked by the host";
    case ID_HOST_BANNED: return "banned by the host";
    }
    return NULL;
}

typedef struct { ENetHost *client; ENetPeer *peer; uint64_t deadline, retry_at; void *srv; } net_t;

static void drop(coop_node *n, net_t *t, const char *why) {
    if (t->peer) { enet_peer_reset(t->peer); t->peer = NULL; }
    ce_lock(n);
    int was = n->room;
    n->room = ROOM_IDLE;
    if (was == ROOM_JOINED) { ce_log(n, "room: left (%s)", why); ldn_on_room_lost(n); }
    ce_unlock(n);
    t->retry_at = now_ms() + 3000;
}

static void on_receive(coop_node *n, net_t *t, const uint8_t *m, size_t len) {
    if (!len) return;
    switch (m[0]) {
    case ID_PROXY_PACKET: { ce_proxy p; if (!ce_parse_proxy(m, len, &p)) { ce_lock(n); vnet_on_proxy(n, &p); ce_unlock(n); } break; }
    case ID_LDN_PACKET: { ce_ldnp p; if (!ce_parse_ldn(m, len, &p)) { ce_lock(n); ldn_on_packet(n, &p); ce_unlock(n); } break; }
    case ID_ROOM_INFORMATION: on_room_information(n, m, len); break;
    case ID_JOIN_SUCCESS: case ID_JOIN_SUCCESS_AS_MOD: {
        ce_r r = {m, len, 1, 0}; uint8_t ip[4]; cr_raw(&r, ip, 4);
        if (r.bad) break;
        ce_lock(n); memcpy(n->fake_ip, ip, 4); n->room = ROOM_JOINED; n->error[0] = 0; ce_unlock(n);
        ce_log(n, "room: joined %s:%u as %s, address %u.%u.%u.%u", n->server, n->port, n->nick, ip[0], ip[1], ip[2], ip[3]);
        break;
    }
    default: {
        const char *why = refusal(m[0]);
        if (!why) break;   // chat, status and moderation messages: nothing here shows them
        if (strcmp(n->error, why)) ce_log(n, "[RED] room: %s:%u refused or ended the session: %s", n->server, n->port, why);
        snprintf(n->error, sizeof n->error, "%s", why);
        drop(n, t, why);
        t->retry_at = now_ms() + 10000;
    }
    }
}

static void send_join(coop_node *n, net_t *t) {
    ce_w w = {0};
    cw_u8(&w, ID_JOIN_REQUEST); cw_str(&w, n->nick);
    static const uint8_t none[4] = {255, 255, 255, 255}; cw_raw(&w, none, 4);   // no preferred address
    cw_u32(&w, ROOM_VERSION); cw_str(&w, n->pass); cw_str(&w, "");
    ce_w g = {0};
    cw_u8(&g, ID_SET_GAME_INFO); cw_str(&g, n->game_name); cw_u64(&g, n->title_id); cw_str(&g, n->game_version);
    if (!w.bad && !g.bad) {
        enet_peer_send(t->peer, 0, enet_packet_create(w.p, w.n, ENET_PACKET_FLAG_RELIABLE));
        enet_peer_send(t->peer, 0, enet_packet_create(g.p, g.n, ENET_PACKET_FLAG_RELIABLE));
    }
    free(w.p); free(g.p);
}

static void *net_main(void *arg) {
    coop_node *n = arg; net_t t = {0};
    t.client = enet_host_create(NULL, 1, 1, 0, 0);
    if (!t.client) { ce_log(n, "[RED] room: ENet could not make its client host: local wireless stays off"); return NULL; }
    if (n->hosting) {
        t.srv = srv_create(n, n->port);
        if (!t.srv) ce_log(n, "[RED] room: could not open a room on UDP port %u (taken?): joining it anyway, in case another app hosts it", n->port);
    }
    while (!atomic_load(&n->stop)) {
        uint64_t now = now_ms();
        if (!t.peer && now >= t.retry_at) {
            ENetAddress a; memset(&a, 0, sizeof a);
            if (enet_address_set_host_ip(&a, n->server) == 0) {
                a.port = n->port;
                t.peer = enet_host_connect(t.client, &a, 1, 0);
                t.deadline = now + ROOM_CONNECT_MS;
                ce_lock(n); n->room = ROOM_CONNECTING; ce_unlock(n);
            }
            if (!t.peer) t.retry_at = now + 3000;
        }
        if (t.peer && n->room == ROOM_CONNECTING && now > t.deadline) {
            if (strcmp(n->error, "no answer")) ce_log(n, "room: no answer from %s:%u, trying again every 3 s", n->server, n->port);
            snprintf(n->error, sizeof n->error, "no answer");
            drop(n, &t, "no answer");
        }
        if (t.srv) srv_service(t.srv);
        ENetEvent ev;
        int got = enet_host_service(t.client, &ev, t.srv ? 2 : 5);
        while (got > 0) {
            if (ev.type == ENET_EVENT_TYPE_CONNECT) send_join(n, &t);
            else if (ev.type == ENET_EVENT_TYPE_RECEIVE) { on_receive(n, &t, ev.packet->data, ev.packet->dataLength); enet_packet_destroy(ev.packet); }
            else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) { t.peer = NULL; drop(n, &t, "the connection was lost"); }
            if (!t.client) break;
            got = enet_host_check_events(t.client, &ev);
        }
        // What the game queued: only once joined (ce_send drops it before)
        pthread_mutex_lock(&n->send_mu);
        ce_msg *m = n->sq_head; n->sq_head = n->sq_tail = NULL; n->sq_n = 0;
        pthread_mutex_unlock(&n->send_mu);
        while (m) {
            ce_msg *next = m->next;
            if (t.peer && n->room == ROOM_JOINED) enet_peer_send(t.peer, 0, enet_packet_create(m->d, m->n, ENET_PACKET_FLAG_RELIABLE));
            free(m); m = next;
        }
        enet_host_flush(t.client);
    }
    if (t.peer) { enet_peer_disconnect_now(t.peer, 0); }
    enet_host_destroy(t.client);
    if (t.srv) srv_destroy(t.srv);
    return NULL;
}

// ---------- the settings ----------
static int valid_nick(const char *s) {
    size_t k = strlen(s);
    if (k < 4 || k > 20) return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == ' ' || *s == '.' || *s == '_' || *s == '-')) return 0;
    return 1;
}
static int parse_port(const char *s, uint16_t *out) {
    char *e; long v = strtol(s, &e, 10);
    if (!*s || *e || v < 1 || v > 65535) return 0;
    *out = (uint16_t)v; return 1;
}
static int lan_address(uint32_t ip) {   // host order
    return (ip >> 24) == 10 || (ip >> 24) == 127 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8 || (ip >> 16) == 0xA9FE;
}
static const char *nz(const char *v) { return v ? v : ""; }   // each switch is read as getenv("<name>"), which dm/tools/env_switches.py finds

static pthread_once_t g_enet_once = PTHREAD_ONCE_INIT;
static int g_enet_ok;
static void enet_once(void) { g_enet_ok = enet_initialize() == 0; }

coop_node *coop_env_node(const coop_hooks *h) {
    const char *e = nz(getenv("DM_COOP"));
    if (!*e || !strcmp(e, "off") || !strcmp(e, "0")) return NULL;
    coop_node *n = calloc(1, sizeof *n);
    if (!n) return NULL;
    n->h = *h;
    n->port = ROOM_PORT;
    if (!strncmp(e, "join:", 5)) {
        const char *a = e + 5, *colon = strchr(a, ':');
        size_t k = colon ? (size_t)(colon - a) : strlen(a);
        if (!k || k >= sizeof n->server) goto bad;
        memcpy(n->server, a, k);
        if (!strcmp(n->server, "localhost")) strcpy(n->server, "127.0.0.1");
        if (colon && !parse_port(colon + 1, &n->port)) goto bad;
        struct in_addr in;
        if (inet_pton(AF_INET, n->server, &in) != 1) goto bad;
        uint32_t ip = ntohl(in.s_addr);
        if (!ip || ip == 0xFFFFFFFFu || (ip >> 28) == 14) goto bad;
        if (!lan_address(ip) && strcmp(nz(getenv("DM_COOP_INTERNET")), "1")) {
            ce_log(n, "[RED] room: %s is not a LAN address: set DM_COOP_INTERNET=1 to join a room on the internet (or over a VPN such as Tailscale)", n->server);
            goto bad;
        }
    } else if (!strcmp(e, "host") || !strncmp(e, "host:", 5)) {
        if (e[4] == ':' && !parse_port(e + 5, &n->port)) goto bad;
        n->hosting = 1;
        strcpy(n->server, "127.0.0.1");
    } else goto bad;

    const char *nick = nz(getenv("DM_COOP_NICK"));
    if (*nick && valid_nick(nick)) snprintf(n->nick, sizeof n->nick, "%s", nick);
    else {
        if (*nick) ce_log(n, "[RED] room: DM_COOP_NICK is not 4 to 20 of A-Z a-z 0-9 space . _ -: a made-up nickname is used");
        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
        snprintf(n->nick, sizeof n->nick, "Peanuts-%04x", (unsigned)((ts.tv_nsec ^ (long)getpid() * 2654435761u) & 0xFFFF));
    }
    snprintf(n->pass, sizeof n->pass, "%s", nz(getenv("DM_COOP_ROOM")));
    if (*nz(getenv("DM_COOP_ROOM_NAME"))) snprintf(n->room_name, sizeof n->room_name, "%s", nz(getenv("DM_COOP_ROOM_NAME")));
    else snprintf(n->room_name, sizeof n->room_name, "%s's room", n->nick);
    n->slots = atoi(nz(getenv("DM_COOP_SLOTS")));
    if (n->slots < 2 || n->slots > ROOM_MAX) n->slots = ROOM_MAX;
    if (h->game) h->game(h->user, n->game_name, sizeof n->game_name, &n->title_id, n->game_version, sizeof n->game_version);
    n->next_port = 49152;

    pthread_once(&g_enet_once, enet_once);
    if (!g_enet_ok) { ce_log(n, "[RED] room: ENet did not initialize"); goto bad; }
    pthread_mutex_init(&n->mu, NULL);
    pthread_mutex_init(&n->send_mu, NULL);
    if (pthread_create(&n->thread, NULL, net_main, n)) { ce_log(n, "[RED] room: no network thread"); goto bad; }
    if (n->hosting) ce_log(n, "room: hosting \"%s\" on UDP port %u (%d slots%s) as %s", n->room_name, n->port, n->slots, *n->pass ? ", with a password" : "", n->nick);
    else ce_log(n, "room: joining %s:%u as %s%s", n->server, n->port, n->nick, *n->pass ? " with a password" : "");
    return n;
bad:
    free(n);
    return NULL;
}
