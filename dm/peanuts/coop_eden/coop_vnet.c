// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Peanuts Native contributors
// SPDX-FileCopyrightText: Eden Emulator Project, yuzu Emulator Project (src/core/internal_network/socket_proxy.cpp: the packets this exchanges)
// The game's datagram sockets while a node exists: each sendto is a proxy packet to the room (Eden's ProxyPacket: the sender's fake address and port, the
// destination's, Eden's protocol number, a broadcast flag, the payload as a zstd frame), and each proxy packet the room hands over is queued on every socket
// bound to its destination port with the same protocol. BSD semantics where Eden stubs them: an unbound socket is bound to a free port on its first send,
// connect() sets the default destination and filters what is received, a datagram larger than the buffer is cut to it, timeouts and non-blocking mode
// report EAGAIN. Stream sockets stay offline (ENETDOWN), as do all of them without a node (hle_net.c).
#include "coop_eden.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

// nn::socket error numbers are Linux's (Eden's sockets.h Errno: AGAIN 11; Mario Kart 8 Deluxe's Pia compares GetLastErrno with 100, 11, 9 and 115), while the option
// names, levels and MSG_ flags are FreeBSD's (SOL_SOCKET 0xffff, SO_RCVTIMEO 0x1006, MSG_DONTWAIT 0x80) and fcntl's O_NONBLOCK is Linux's 0x800 (Pia: F_SETFL, flags | 0x800)
enum { E_BADF = 9, E_AGAIN = 11, E_INVAL = 22, E_MFILE = 24, E_DESTADDRREQ = 89, E_MSGSIZE = 90, E_PROTONOSUPPORT = 93, E_AFNOSUPPORT = 97, E_ADDRINUSE = 98,
       E_NETDOWN = 100, E_NOBUFS = 105, E_NOTCONN = 107 };
enum { AF_INET_ = 2, SOCK_DGRAM_ = 2, SOCK_FLAGS = 0x30000000, SOCK_NONBLOCK_ = 0x20000000, IPPROTO_UDP_ = 17 };
enum { SOL_SOCKET_ = 0xFFFF, SO_REUSEADDR_ = 4, SO_BROADCAST_ = 0x20, SO_REUSEPORT_ = 0x200, SO_SNDBUF_ = 0x1001, SO_RCVBUF_ = 0x1002, SO_SNDTIMEO_ = 0x1005,
       SO_RCVTIMEO_ = 0x1006, SO_ERROR_ = 0x1007, SO_TYPE_ = 0x1008, SO_NONBLOCK_ = 0x1100 };
enum { MSG_PEEK_ = 2, MSG_TRUNC_ = 0x10, MSG_DONTWAIT_ = 0x80 };
enum { O_NONBLOCK_ = 0x800, F_GETFD_ = 1, F_SETFD_ = 2, F_GETFL_ = 3, F_SETFL_ = 4 };
enum { POLLIN_ = 1, POLLOUT_ = 4, POLLNVAL_ = 0x20, POLLRDNORM_ = 0x40 };
#define FIONREAD_ 0x4004667Fu
#define FIONBIO_ 0x8004667Eu
enum { QUEUE_MAX = 512, DGRAM_MAX = 65507 };

static ce_sock *get(coop_node *n, int fd) {
    if (fd < COOP_FD_BASE || fd >= COOP_FD_BASE + COOP_FD_MAX) return NULL;
    ce_sock *s = &n->socks[fd - COOP_FD_BASE];
    return s->used && !s->closed ? s : NULL;
}
int coop_vnet_is(coop_node *n, int fd) {
    if (!n || fd < COOP_FD_BASE || fd >= COOP_FD_BASE + COOP_FD_MAX) return 0;
    ce_lock(n); int r = n->socks[fd - COOP_FD_BASE].used; ce_unlock(n); return r;
}

static void flush(ce_sock *s) { while (s->head) { ce_dgram *d = s->head; s->head = d->next; free(d); } s->tail = NULL; s->queued = 0; }
void vnet_reset(coop_node *n) { for (int i = 0; i < COOP_FD_MAX; i++) flush(&n->socks[i]); }   // datagrams of an LDN session that ended; the descriptors stay the game's

static int port_taken(coop_node *n, const ce_sock *self, uint16_t port, int reuse) {
    for (int i = 0; i < COOP_FD_MAX; i++) {
        const ce_sock *o = &n->socks[i];
        if (o != self && o->used && !o->closed && o->bound && o->port == port && o->proto == self->proto && !(reuse && o->reuse)) return 1;
    }
    return 0;
}
static int auto_bind(coop_node *n, ce_sock *s) {
    if (s->bound) return 0;
    for (int tries = 0; tries < 16384; tries++) {
        uint16_t p = n->next_port++;
        if (n->next_port < 49152) n->next_port = 49152;
        if (!port_taken(n, s, p, 0)) { s->port = p; memset(s->ip, 0, 4); s->bound = 1; return 0; }
    }
    return -E_ADDRINUSE;
}

// sockaddr_in as Horizon lays it out: u8 length, u8 family, u16 port and u32 address in network order, 8 bytes of zero
static int read_addr(const void *a, unsigned len, uint8_t ip[4], uint16_t *port, int *family) {
    if (!a || len < 8) return -E_INVAL;
    const uint8_t *b = a;
    *family = b[1]; *port = (uint16_t)(b[2] << 8 | b[3]); memcpy(ip, b + 4, 4);
    return 0;
}
static void write_addr(void *a, unsigned *len, const uint8_t ip[4], uint16_t port) {
    if (!a || !len) return;
    uint8_t b[16] = {16, AF_INET_, (uint8_t)(port >> 8), (uint8_t)port, ip[0], ip[1], ip[2], ip[3]};
    memcpy(a, b, *len < 16 ? *len : 16);
    *len = 16;
}

int64_t coop_vnet_socket(coop_node *n, int domain, int type, int protocol) {
    if (domain != AF_INET_) return -E_AFNOSUPPORT;
    if ((type & ~SOCK_FLAGS) != SOCK_DGRAM_) return -E_NETDOWN;   // streams: no Internet here
    if (protocol != 0 && protocol != IPPROTO_UDP_) return -E_PROTONOSUPPORT;
    ce_lock(n);
    int at = -1;
    for (int i = 0; i < COOP_FD_MAX && at < 0; i++) if (!n->socks[i].used) at = i;
    if (at < 0) { ce_unlock(n); return -E_MFILE; }
    ce_sock *s = &n->socks[at];
    memset(s, 0, sizeof *s);
    s->used = 1;
    s->nonblock = (type & SOCK_NONBLOCK_) != 0;
    s->proto = protocol ? EDEN_PROTO_UDP : EDEN_PROTO_UNSPECIFIED;   // as Eden passes the guest's protocol on; both ends run the same game, so they match
    ce_unlock(n);
    return COOP_FD_BASE + at;
}

int64_t coop_vnet_close(coop_node *n, int fd) {
    ce_lock(n);
    if (fd < COOP_FD_BASE || fd >= COOP_FD_BASE + COOP_FD_MAX || !n->socks[fd - COOP_FD_BASE].used) { ce_unlock(n); return -E_BADF; }
    ce_sock *s = &n->socks[fd - COOP_FD_BASE];
    flush(s);
    memset(s, 0, sizeof *s);   // a receive waiting on it sees it gone (EBADF)
    ce_unlock(n);
    return 0;
}

int64_t coop_vnet_bind(coop_node *n, int fd, const void *addr, unsigned len) {
    uint8_t ip[4]; uint16_t port; int fam;
    int r = read_addr(addr, len, ip, &port, &fam);
    if (r) return r;
    if (fam != AF_INET_ && fam != 0) return -E_AFNOSUPPORT;
    ce_lock(n);
    ce_sock *s = get(n, fd);
    if (!s) { ce_unlock(n); return -E_BADF; }
    if (s->bound) { ce_unlock(n); return -E_INVAL; }
    if (!port) { int64_t e = auto_bind(n, s); memcpy(s->ip, ip, 4); ce_unlock(n); return e; }
    if (port_taken(n, s, port, s->reuse)) { ce_unlock(n); return -E_ADDRINUSE; }
    memcpy(s->ip, ip, 4); s->port = port; s->bound = 1;
    ce_unlock(n);
    return 0;
}

int64_t coop_vnet_connect(coop_node *n, int fd, const void *addr, unsigned len) {
    uint8_t ip[4]; uint16_t port; int fam;
    int r = read_addr(addr, len, ip, &port, &fam);
    if (r) return r;
    ce_lock(n);
    ce_sock *s = get(n, fd);
    if (!s) { ce_unlock(n); return -E_BADF; }
    if (fam == 0) { s->connected = 0; ce_unlock(n); return 0; }   // AF_UNSPEC: forget the destination
    if (fam != AF_INET_) { ce_unlock(n); return -E_AFNOSUPPORT; }
    int64_t e = auto_bind(n, s);
    if (!e) { memcpy(s->peer_ip, ip, 4); s->peer_port = port; s->connected = 1; }
    ce_unlock(n);
    return e;
}

static int64_t timeval_ns(const void *v, unsigned len) {
    int64_t sec, usec;
    if (len >= 16) { memcpy(&sec, v, 8); memcpy(&usec, (const uint8_t *)v + 8, 8); }
    else if (len >= 8) { int32_t a, b; memcpy(&a, v, 4); memcpy(&b, (const uint8_t *)v + 4, 4); sec = a; usec = b; }
    else return 0;
    return sec * 1000000000 + usec * 1000;
}
int64_t coop_vnet_setsockopt(coop_node *n, int fd, int level, int option, const void *value, unsigned len) {
    int32_t on = 0;
    if (value && len >= 4) memcpy(&on, value, 4);
    ce_lock(n);
    ce_sock *s = get(n, fd);
    if (!s) { ce_unlock(n); return -E_BADF; }
    if (level == SOL_SOCKET_) {
        switch (option) {
        case SO_BROADCAST_: s->broadcast = on != 0; break;
        case SO_REUSEADDR_: case SO_REUSEPORT_: s->reuse = on != 0; break;
        case SO_NONBLOCK_: s->nonblock = on != 0; break;
        case SO_RCVTIMEO_: s->rcvtimeo_ns = value ? timeval_ns(value, len) : 0; break;
        default: break;   // buffer sizes, linger, send timeout, keepalive: nothing to do here
        }
    }
    ce_unlock(n);
    return 0;   // IP and UDP level options (TTL, multicast, ToS): accepted, as Eden accepts all
}
int64_t coop_vnet_getsockopt(coop_node *n, int fd, int level, int option, void *value, unsigned *len) {
    ce_lock(n);
    ce_sock *s = get(n, fd);
    if (!s) { ce_unlock(n); return -E_BADF; }
    int32_t v = 0;
    if (level == SOL_SOCKET_) switch (option) {
        case SO_BROADCAST_: v = s->broadcast ? SO_BROADCAST_ : 0; break;
        case SO_REUSEADDR_: case SO_REUSEPORT_: v = s->reuse ? option : 0; break;
        case SO_TYPE_: v = SOCK_DGRAM_; break;
        case SO_ERROR_: v = 0; break;
        case SO_SNDBUF_: case SO_RCVBUF_: v = 0x40000; break;
        case SO_NONBLOCK_: v = s->nonblock; break;
        case SO_RCVTIMEO_: {
            int64_t t[2] = {s->rcvtimeo_ns / 1000000000, s->rcvtimeo_ns % 1000000000 / 1000};
            ce_unlock(n);
            if (value && len) { unsigned k = *len < 16 ? *len : 16; memcpy(value, t, k); *len = k; }
            return 0;
        }
    }
    ce_unlock(n);
    if (value && len && *len >= 4) { memcpy(value, &v, 4); *len = 4; }
    return 0;
}

int64_t coop_vnet_getsockname(coop_node *n, int fd, void *addr, unsigned *len) {
    ce_lock(n);
    ce_sock *s = get(n, fd);
    if (!s) { ce_unlock(n); return -E_BADF; }
    uint8_t ip[4]; memcpy(ip, s->ip, 4);
    uint16_t port = s->bound ? s->port : 0;
    ce_unlock(n);
    write_addr(addr, len, ip, port);
    return 0;
}
int64_t coop_vnet_getpeername(coop_node *n, int fd, void *addr, unsigned *len) {
    ce_lock(n);
    ce_sock *s = get(n, fd);
    if (!s) { ce_unlock(n); return -E_BADF; }
    if (!s->connected) { ce_unlock(n); return -E_NOTCONN; }
    uint8_t ip[4]; memcpy(ip, s->peer_ip, 4); uint16_t port = s->peer_port;
    ce_unlock(n);
    write_addr(addr, len, ip, port);
    return 0;
}

int64_t coop_vnet_fcntl(coop_node *n, int fd, int cmd, int arg) {
    ce_lock(n);
    ce_sock *s = get(n, fd);
    if (!s) { ce_unlock(n); return -E_BADF; }
    int64_t r = 0;
    if (cmd == F_GETFL_) r = 2 | (s->nonblock ? O_NONBLOCK_ : 0);   // O_RDWR
    else if (cmd == F_SETFL_) s->nonblock = (arg & O_NONBLOCK_) != 0;
    else if (cmd != F_GETFD_ && cmd != F_SETFD_) r = -E_INVAL;
    ce_unlock(n);
    return r;
}

int64_t coop_vnet_ioctl(coop_node *n, int fd, uint32_t request, void *data) {
    ce_lock(n);
    ce_sock *s = get(n, fd);
    if (!s) { ce_unlock(n); return -E_BADF; }
    int64_t r = 0;
    if (request == FIONREAD_) { int32_t v = s->head ? (int32_t)s->head->len : 0; if (data) memcpy(data, &v, 4); }   // the next datagram's size, as BSD
    else if (request == FIONBIO_) { int32_t v = 0; if (data) memcpy(&v, data, 4); s->nonblock = v != 0; }
    else r = -E_INVAL;
    ce_unlock(n);
    return r;
}

static void enqueue(ce_sock *s, const uint8_t ip[4], uint16_t port, const uint8_t *d, uint32_t len) {
    if (s->connected && (memcmp(s->peer_ip, ip, 4) || s->peer_port != port)) return;   // a connected socket takes only its peer's
    ce_dgram *g = malloc(sizeof *g + len);
    if (!g) return;
    g->next = NULL; memcpy(g->ip, ip, 4); g->port = port; g->len = len; if (len) memcpy(g->d, d, len);
    if (s->queued >= QUEUE_MAX) { ce_dgram *old = s->head; s->head = old->next; if (!s->head) s->tail = NULL; free(old); s->queued--; }   // a full buffer drops
    if (s->tail) s->tail->next = g; else s->head = g;
    s->tail = g; s->queued++;
}
static void deliver(coop_node *n, uint8_t proto, const uint8_t from_ip[4], uint16_t from_port, uint16_t to_port, const uint8_t *d, uint32_t len) {
    for (int i = 0; i < COOP_FD_MAX; i++) {
        ce_sock *s = &n->socks[i];
        if (s->used && !s->closed && s->bound && s->port == to_port && s->proto == proto) enqueue(s, from_ip, from_port, d, len);
    }
}

void vnet_on_proxy(coop_node *n, const ce_proxy *p) {
    static uint8_t buf[DGRAM_MAX];   // the network thread is the only caller
    long k = ce_zstd_load(buf, sizeof buf, p->data, p->len);
    if (k < 0) { ce_log(n, "[RED] proxy: a datagram for port %u whose payload is not a zstd frame of at most %d bytes: dropped", p->rport, DGRAM_MAX); return; }
    deliver(n, p->proto, p->lip, p->lport, p->rport, buf, (uint32_t)k);
}

int64_t coop_vnet_sendto(coop_node *n, int fd, const void *buf, size_t len, int flags, const void *addr, unsigned alen) {
    (void)flags;
    if (len > DGRAM_MAX) return -E_MSGSIZE;
    uint8_t to[4]; uint16_t port; int fam = AF_INET_;
    if (addr && alen) { int r = read_addr(addr, alen, to, &port, &fam); if (r) return r; if (fam != AF_INET_) return -E_AFNOSUPPORT; }
    ce_lock(n);
    ce_sock *s = get(n, fd);
    if (!s) { ce_unlock(n); return -E_BADF; }
    if (!addr || !alen) {
        if (!s->connected) { ce_unlock(n); return -E_DESTADDRREQ; }
        memcpy(to, s->peer_ip, 4); port = s->peer_port;
    }
    int64_t e = auto_bind(n, s);
    if (e) { ce_unlock(n); return e; }
    uint8_t me[4];
    if (!ce_local_ip(n, me)) { ce_unlock(n); return (int64_t)len; }   // not in a room yet: gone, as on a radio nobody hears
    int bcast = (to[3] == 255 && s->broadcast) || !memcmp(to, "\xff\xff\xff\xff", 4);
    if (!bcast && (!memcmp(to, me, 4) || to[0] == 127)) {   // to ourselves: no room in between
        deliver(n, s->proto, me, s->port, port, buf, (uint32_t)len);
        ce_unlock(n);
        return (int64_t)len;
    }
    uint8_t *z = malloc(CE_ZSTD_BOUND(len));
    if (!z) { ce_unlock(n); return -E_NOBUFS; }
    size_t zn = ce_zstd_store(z, CE_ZSTD_BOUND(len), buf, len);
    ce_w w = {0};
    uint8_t from[4]; memcpy(from, me, 4);   // a socket bound to 0.0.0.0 or a real address sends from the fake one (Eden does the same)
    cw_u8(&w, ID_PROXY_PACKET);
    cw_u8(&w, EDEN_DOMAIN_INET); cw_raw(&w, from, 4); cw_u16(&w, s->port);
    cw_u8(&w, EDEN_DOMAIN_INET); cw_raw(&w, to, 4); cw_u16(&w, port);
    cw_u8(&w, s->proto); cw_u8(&w, (uint8_t)bcast);
    cw_vec(&w, z, zn);
    free(z);
    ce_send(n, &w);
    free(w.p);
    ce_unlock(n);
    return (int64_t)len;
}

int64_t coop_vnet_recvfrom(coop_node *n, int fd, void *buf, size_t len, int flags, void *addr, unsigned *alen) {
    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        ce_lock(n);
        ce_sock *s = get(n, fd);
        if (!s) { ce_unlock(n); return -E_BADF; }
        if (s->head) {
            ce_dgram *g = s->head;
            size_t k = g->len < len ? g->len : len;
            if (k) memcpy(buf, g->d, k);
            uint8_t ip[4]; memcpy(ip, g->ip, 4); uint16_t port = g->port;
            if (!(flags & MSG_PEEK_)) { s->head = g->next; if (!s->head) s->tail = NULL; s->queued--; free(g); }
            ce_unlock(n);
            write_addr(addr, alen, ip, port);
            return (int64_t)k;   // a longer datagram is cut to the buffer, the rest dropped (BSD)
        }
        int nonblock = s->nonblock || (flags & MSG_DONTWAIT_);
        int64_t limit = s->rcvtimeo_ns;
        ce_unlock(n);
        if (nonblock) return -E_AGAIN;
        if (limit) {
            struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
            if ((int64_t)(t.tv_sec - t0.tv_sec) * 1000000000 + (t.tv_nsec - t0.tv_nsec) >= limit) return -E_AGAIN;
        }
        ce_sleep(n, 1000000);
    }
}

int coop_vnet_poll(coop_node *n, coop_pollfd *p, uint64_t count, int ms) {
    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        int ready = 0;
        ce_lock(n);
        for (uint64_t i = 0; i < count; i++) {
            p[i].revents = 0;
            if (p[i].fd < 0) continue;
            ce_sock *s = get(n, p[i].fd);
            if (!s) p[i].revents = POLLNVAL_;
            else {
                if (s->head) p[i].revents |= (int16_t)(p[i].events & (POLLIN_ | POLLRDNORM_));
                p[i].revents |= (int16_t)(p[i].events & POLLOUT_);
            }
            ready += p[i].revents != 0;
        }
        ce_unlock(n);
        if (ready || !ms) return ready;
        if (ms > 0) {
            struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
            if ((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000 >= ms) return 0;
        }
        ce_sleep(n, 1000000);
    }
}
