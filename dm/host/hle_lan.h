// LAN sockets (DM_LAN=1), included once, by hle_net.c: nn::socket's UDP calls on the host's own sockets, and nifm's answer for the phone's Wi-Fi.
// Prototype for LAN play of a game with no network service of its own (Minecraft Dungeons, dm/games/01006C100EC08000/README.md). Unset, nothing here runs: the socket calls fail
// and nifm reports no network, as before. The translation of Horizon's structures, numbers and errors is lan_sock.h's, with the source of every table.
//
// Only the local network is reachable. TCP sockets, IPv6 and name resolution are refused (the resolver hooks fail as before), and a connect or send to an address outside the private,
// link-local, shared (100.64/10), loopback, multicast-local and broadcast ranges is refused with ENETDOWN, the answer of a network that is down. The first of each kind is logged
// ("LAN: refused ..."), then every 1000th.
//
// The guest's descriptors for these sockets are the host's, moved up to 576 and above (F_DUPFD): below that are the eventfds this file's host serves (512..575) and the
// co-op module's, and select's limit is 1024. The table of descriptors in use tells a LAN socket from those.
#ifndef HLE_LAN_H
#define HLE_LAN_H
#include "lan_sock.h"
#include "hle_lan_api.h"
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void dm_sk_seterr(int e);   // below: the socket error code and the C library's errno

#define LAN_FD_BASE 576
#define LAN_FD_MAX 448
#define LAN_POLL_MAX 64   // LAN descriptors in one Poll (the host's poll list is on the guest thread's stack)
static struct { _Atomic uint8_t used, nonblock; } g_lan[LAN_FD_MAX];
static pthread_mutex_t g_lan_mu = PTHREAD_MUTEX_INITIALIZER;
static _Atomic uint32_t g_join_ip; static _Atomic int g_join_heard;   // the address of the last Join (in_addr, 0 none) and whether a datagram came from it since
void dm_lan_join_watch(uint32_t ip_be) { atomic_store(&g_join_heard, 0); atomic_store(&g_join_ip, ip_be); }
int dm_lan_join_heard(void) { return atomic_load(&g_join_heard); }
static _Atomic int g_listen_fd = -1, g_listen_port;   // the descriptor the game bound to a port (a server's), for the announcement of hle_lan_join.c
// The port of a server's socket, else 0. Unreal's client binds a port too (a joining device bound 7777 as well, seen in a log), so a nonzero port alone does not tell a host: while a
// Join of this device is under way or done (dm_lan_join_watch, the address of the game joined), the bound socket is the client's and is not announced. The state ends with the socket
// (dm_lan_close), so a device that joined, came back to the title and hosts again announces again
int dm_lan_listening(void) { return atomic_load(&g_listen_fd) >= 0 && !atomic_load(&g_join_ip) ? atomic_load(&g_listen_port) : 0; }

int dm_lan_on(void) {
    static _Atomic int on = -1;
    int v = atomic_load(&on);
    if (v < 0) { const char *e = getenv("DM_LAN"); v = e && *e && strcmp(e, "0") != 0; atomic_store(&on, v); }
    return v;
}
int dm_lan_fd(int fd) { int i = fd - LAN_FD_BASE; return i >= 0 && i < LAN_FD_MAX && atomic_load(&g_lan[i].used); }
static int lan_err(int host_errno) { dm_sk_seterr(lan_errno_to_guest(host_errno)); return -1; }
static int lan_gerr(int guest_errno) { dm_sk_seterr(guest_errno); return -1; }
static long lan_errl(int host_errno) { lan_err(host_errno); return -1; }

// ---- refusals: one info line per kind, then every 1000th. Built by hand and written with one write(2): this runs on the guest thread's own (small) stack ----
enum { LR_TCP, LR_FAMILY, LR_ADDR, LR_NAME, LR_N };
static _Atomic unsigned g_lr[LR_N];
static void lan_refuse(int kind) {
    static const char *const what[LR_N] = {"a TCP socket", "a socket that is not IPv4 UDP", "an address outside the local network", "a name lookup"};
    unsigned n = atomic_fetch_add(&g_lr[kind], 1) + 1;
    if (n != 1 && n % 1000) return;
    char b[160], *o = b; const char *s = "[dm] LAN: refused ";
    while (*s) *o++ = *s++;
    for (s = what[kind]; *s; ) *o++ = *s++;
    s = " (n = ";
    while (*s) *o++ = *s++;
    char t[12]; int k = 0; for (unsigned v = n; v; v /= 10) t[k++] = (char)('0' + v % 10);
    while (k) *o++ = t[--k];
    *o++ = ')'; *o++ = '\n';
    (void)!write(2, b, (size_t)(o - b));
}
void dm_lan_refuse_name(void) { lan_refuse(LR_NAME); }

// ---- the interface: the phone's Wi-Fi (or hotspot, or Ethernet) IPv4 address, netmask and gateway, all as in_addr values (network order as stored) ----
// DM_LAN_IP=a.b.c.d (a /24, gateway .1) overrides the search, for a host whose getifaddrs does not list the interface
static int lan_pick_iface(uint32_t *ip, uint32_t *mask, char *name, size_t nl) {
    struct ifaddrs *ifs; int best = -1;
    if (getifaddrs(&ifs)) return 0;
    for (struct ifaddrs *a = ifs; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || !a->ifa_netmask || (a->ifa_flags && (a->ifa_flags & (IFF_UP | IFF_LOOPBACK)) != IFF_UP)) continue;   // flags 0: a getifaddrs that does not report them; loopback is excluded by its address below
        uint32_t addr = ((struct sockaddr_in *)a->ifa_addr)->sin_addr.s_addr, h = ntohl(addr);
        if (!lan_addr_ok(h) || (h >> 24) == 127 || h == 0 || h == 0xffffffffu || (h >> 24) == 239 || (h >> 24) == 224) continue;
        if (!strncmp(a->ifa_name, "rmnet", 5) || !strncmp(a->ifa_name, "ccmni", 5) || !strncmp(a->ifa_name, "tun", 3) || !strncmp(a->ifa_name, "dummy", 5)) continue;   // mobile data, VPNs
        int rank = !strncmp(a->ifa_name, "wlan", 4) || !strncmp(a->ifa_name, "eth", 3) ? 3 : !strncmp(a->ifa_name, "swlan", 5) || !strncmp(a->ifa_name, "ap", 2) ? 2 : 1;
        if (rank > best) { best = rank; *ip = addr; *mask = ((struct sockaddr_in *)a->ifa_netmask)->sin_addr.s_addr; snprintf(name, nl, "%s", a->ifa_name); }
    }
    freeifaddrs(ifs);
    return best > 0;
}
static uint32_t lan_gateway(const char *iface, uint32_t ip, uint32_t mask) {
    FILE *f = fopen("/proc/net/route", "r");   // may be closed to apps: then the network's first address
    if (f) {
        char line[200]; unsigned dest, gw, flags; char n[32];
        if (fgets(line, sizeof line, f)) while (fgets(line, sizeof line, f))
            if (sscanf(line, "%31s %x %x %x", n, &dest, &gw, &flags) == 4 && !dest && (flags & 2) && gw && !strcmp(n, iface)) { fclose(f); return gw; }
        fclose(f);
    }
    uint32_t g = (ip & mask) | htonl(1);
    return g == ip ? (ip & mask) | htonl(2) : g;
}
int dm_lan_ip_config(uint32_t *ip, uint32_t *mask, uint32_t *gw) {
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static struct { uint64_t at; int ok; uint32_t ip, mask, gw; } c;
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t now = (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
    pthread_mutex_lock(&mu);
    if (!c.at || now - c.at > 1000) {   // nifm is asked often; the interfaces change rarely
        uint32_t a = 0, m = 0, g = 0; char name[32] = ""; const char *o = getenv("DM_LAN_IP"); int ok = 0;
        if (o && *o) { struct in_addr x; if (inet_pton(AF_INET, o, &x) == 1) { a = x.s_addr; m = htonl(0xffffff00u); g = (a & m) | htonl(1); ok = 1; } }
        else if (lan_pick_iface(&a, &m, name, sizeof name)) { g = lan_gateway(name, a, m); ok = 1; }
        int changed = ok != c.ok || a != c.ip;
        c.at = now; c.ok = ok; c.ip = a; c.mask = m; c.gw = g;
        if (changed) {
            char b[160]; int n = ok ? snprintf(b, sizeof b, "[dm] LAN: nifm reports %s <lan>\n", name[0] ? name : "DM_LAN_IP")   /* the address itself stays out of run logs (shared on issues) */
                                    : snprintf(b, sizeof b, "[dm] LAN: no private IPv4 interface found, nifm reports no network\n");
            (void)!write(2, b, (size_t)n);
        }
    }
    int ok = c.ok; if (ok) { *ip = c.ip; *mask = c.mask; *gw = c.gw; }
    pthread_mutex_unlock(&mu);
    return ok;
}

// ---- helpers ----
static int lan_slot(int fd) { return dm_lan_fd(fd) ? fd - LAN_FD_BASE : -1; }
static void lan_host_nonblock(int fd, int on) { int f = fcntl(fd, F_GETFL, 0); if (f >= 0) fcntl(fd, F_SETFL, on ? (f | O_NONBLOCK) : (f & ~O_NONBLOCK)); }
static int lan_dest(const void *a, unsigned al, struct sockaddr_in *out) {   // 0, or the Linux errno: the guest's destination as the host's, and only on the local network
    uint32_t ip; uint16_t port; int e = lan_sa_in(a, al, &ip, &port);
    if (e) return e;
    if (!lan_addr_ok(ntohl(ip))) { lan_refuse(LR_ADDR); return LE_ENETDOWN; }
    memset(out, 0, sizeof *out); out->sin_family = AF_INET; out->sin_port = port; out->sin_addr.s_addr = ip;
    return 0;
}
static int lan_hflags(int gf, int *ok) {
    int f = lan_msg_flags(gf), h = 0; *ok = f >= 0;
    if (f < 0) return 0;
    if (f & LM_PEEK) h |= MSG_PEEK;
    if (f & LM_WAITALL) h |= MSG_WAITALL;
    if (f & LM_DONTWAIT) h |= MSG_DONTWAIT;
#ifdef MSG_TRUNC
    if (f & LM_TRUNC) h |= MSG_TRUNC;
#endif
    return h;
}
static short lan_poll_h(short g) {
    return (short)(((g & LS_POLLIN) ? POLLIN : 0) | ((g & LS_POLLPRI) ? POLLPRI : 0) | ((g & LS_POLLOUT) ? POLLOUT : 0) | ((g & LS_POLLERR) ? POLLERR : 0) | ((g & LS_POLLHUP) ? POLLHUP : 0) |
                   ((g & LS_POLLNVAL) ? POLLNVAL : 0) | ((g & LS_POLLRDNORM) ? POLLRDNORM : 0) | ((g & LS_POLLRDBAND) ? POLLRDBAND : 0) | ((g & LS_POLLWRBAND) ? POLLWRBAND : 0));
}
static short lan_poll_g(short h) {
    return (short)(((h & POLLIN) ? LS_POLLIN : 0) | ((h & POLLPRI) ? LS_POLLPRI : 0) | ((h & POLLOUT) ? LS_POLLOUT : 0) | ((h & POLLERR) ? LS_POLLERR : 0) | ((h & POLLHUP) ? LS_POLLHUP : 0) |
                   ((h & POLLNVAL) ? LS_POLLNVAL : 0) | ((h & POLLRDNORM) ? LS_POLLRDNORM : 0) | ((h & POLLRDBAND) ? LS_POLLRDBAND : 0) | ((h & POLLWRBAND) ? LS_POLLWRBAND : 0));
}

// ---- the calls. Each returns what nn::socket returns (a result, or -1 with the socket error code set) ----
int dm_lan_socket(int fam, int type, int proto) { t_lan_touched = 0;
    int nb = 0, e = lan_socket_args(fam, type, proto, &nb);
    if (e) { lan_refuse(fam == LS_AF_INET && e == LE_ENETDOWN ? LR_TCP : LR_FAMILY); return lan_gerr(e); }
    int r = socket(AF_INET, SOCK_DGRAM, 0);
    if (r < 0) return lan_err(errno);
    int fd = fcntl(r, F_DUPFD_CLOEXEC, LAN_FD_BASE), se = errno;
    close(r);
    if (fd < 0 || fd >= LAN_FD_BASE + LAN_FD_MAX) { if (fd >= 0) close(fd); return fd < 0 ? lan_err(se) : lan_gerr(24); }   // EMFILE
    pthread_mutex_lock(&g_lan_mu);
    atomic_store(&g_lan[fd - LAN_FD_BASE].nonblock, (uint8_t)nb); atomic_store(&g_lan[fd - LAN_FD_BASE].used, 1);
    pthread_mutex_unlock(&g_lan_mu);
    if (nb) lan_host_nonblock(fd, 1);
    return fd;
}
int dm_lan_close(int fd) { t_lan_touched = 0;
    int i = lan_slot(fd); if (i < 0) return lan_gerr(LE_EBADF);
    pthread_mutex_lock(&g_lan_mu); atomic_store(&g_lan[i].used, 0); pthread_mutex_unlock(&g_lan_mu);
    if (atomic_load(&g_listen_fd) == fd) { atomic_store(&g_listen_fd, -1); atomic_store(&g_join_ip, 0); }   // the socket a Join made, or a host's: the next one starts clean
    close(fd); return 0;
}
int dm_lan_bind(int fd, const void *a, unsigned al) { t_lan_touched = 0;
    uint32_t ip; uint16_t port; int e = lan_sa_in(a, al, &ip, &port);
    if (e) return lan_gerr(e);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa); sa.sin_family = AF_INET; sa.sin_port = port; sa.sin_addr.s_addr = ip;
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa)) return lan_err(errno);
    if (ntohs(port)) { atomic_store(&g_listen_port, ntohs(port)); atomic_store(&g_listen_fd, fd); }
    return 0;
}
int dm_lan_connect(int fd, const void *a, unsigned al) { t_lan_touched = 0;
    struct sockaddr_in sa;
    if (a && al >= 2 && ((const uint8_t *)a)[1] == 0) {   // AF_UNSPEC: no destination any more
        memset(&sa, 0, sizeof sa); sa.sin_family = AF_UNSPEC;
        return connect(fd, (struct sockaddr *)&sa, sizeof sa) ? lan_err(errno) : 0;
    }
    int e = lan_dest(a, al, &sa);
    if (e) return lan_gerr(e);
    return connect(fd, (struct sockaddr *)&sa, sizeof sa) ? lan_err(errno) : 0;
}
int dm_lan_listen(int fd, int n) { t_lan_touched = 0; (void)n; (void)fd; return lan_gerr(LE_EOPNOTSUPP); }   // datagram sockets only
int dm_lan_accept(int fd, void *a, unsigned *al) { t_lan_touched = 0; (void)fd; (void)a; (void)al; return lan_gerr(LE_EOPNOTSUPP); }
int dm_lan_shutdown(int fd, int how) { t_lan_touched = 0; return shutdown(fd, how == 0 ? SHUT_RD : how == 1 ? SHUT_WR : SHUT_RDWR) ? lan_err(errno) : 0; }
int dm_lan_sockname(int fd, void *a, unsigned *al, int peer) { t_lan_touched = 0;
    struct sockaddr_in sa; socklen_t sl = sizeof sa; memset(&sa, 0, sizeof sa);
    if ((peer ? getpeername(fd, (struct sockaddr *)&sa, &sl) : getsockname(fd, (struct sockaddr *)&sa, &sl))) return lan_err(errno);
    lan_sa_out(a, al, sa.sin_addr.s_addr, sa.sin_port); return 0;
}
// Calls that can wait run as native waits of the game's thread (hle_thread.c dm_thread_native_wait, as Poll's waits do), and not at all when the socket is nonblocking
static int lan_blocking(int fd, int hflags) { int i = lan_slot(fd); return i >= 0 && !atomic_load(&g_lan[i].nonblock) && !(hflags & MSG_DONTWAIT); }
long dm_lan_sendto(int fd, const void *b, unsigned long n, int gflags, const void *a, unsigned al) { t_lan_touched = 0;
    int ok, hf = lan_hflags(gflags, &ok);
    if (!ok) return lan_errl(EINVAL);
#ifdef MSG_NOSIGNAL
    hf |= MSG_NOSIGNAL;
#endif
    struct sockaddr_in sa; int have = a && al;
    if (have) { int e = lan_dest(a, al, &sa); if (e) { lan_gerr(e); return -1; } }
    int blk = lan_blocking(fd, hf); long r;
    if (blk) dm_thread_native_wait(1);
    do r = (long)(have ? sendto(fd, b, n, hf, (struct sockaddr *)&sa, sizeof sa) : send(fd, b, n, hf)); while (r < 0 && errno == EINTR && blk);
    int se = errno;
    if (blk) dm_thread_native_wait(0);
    return r < 0 ? lan_errl(se) : r;
}
long dm_lan_recvfrom(int fd, void *b, unsigned long n, int gflags, void *a, unsigned *al) { t_lan_touched = 0;
    int ok, hf = lan_hflags(gflags, &ok);
    if (!ok) return lan_errl(EINVAL);
    struct sockaddr_in sa; socklen_t sl = sizeof sa; memset(&sa, 0, sizeof sa);
    int blk = lan_blocking(fd, hf); long r;
    if (blk) dm_thread_native_wait(1);
    do { sl = sizeof sa; r = (long)recvfrom(fd, b, n, hf, (struct sockaddr *)&sa, &sl); } while (r < 0 && errno == EINTR && blk);
    int se = errno;
    if (blk) dm_thread_native_wait(0);
    if (r < 0) return lan_errl(se);
    if (r >= 0 && sa.sin_family == AF_INET && sa.sin_addr.s_addr == atomic_load(&g_join_ip)) atomic_store(&g_join_heard, 1);   // an answer from the host a Join asked (hle_lan_join.c)
    if (a && al && sl >= sizeof(struct sockaddr_in) && sa.sin_family == AF_INET) lan_sa_out(a, al, sa.sin_addr.s_addr, sa.sin_port);
    else if (al) *al = 0;
    return r;
}
int dm_lan_fcntl(int fd, int cmd, long arg) { t_lan_touched = 0;
    int i = lan_slot(fd); if (i < 0) return lan_gerr(LE_EBADF);
    if (cmd == LS_F_GETFL) return lan_fl_get(atomic_load(&g_lan[i].nonblock));
    if (cmd == LS_F_SETFL) { int nb = lan_fl_nonblock(arg); atomic_store(&g_lan[i].nonblock, (uint8_t)nb); lan_host_nonblock(fd, nb); return 0; }
    if (cmd == LS_F_GETFD || cmd == LS_F_SETFD) { int r = fcntl(fd, cmd == LS_F_GETFD ? F_GETFD : F_SETFD, (int)arg); return r < 0 ? lan_err(errno) : r; }
    return lan_gerr(LE_EINVAL);
}
int dm_lan_ioctl(int fd, uint32_t req, void *data) { t_lan_touched = 0;
    int i = lan_slot(fd); if (i < 0) return lan_gerr(LE_EBADF);
    if (!data) return lan_gerr(LE_EFAULT);
    if (req == LS_FIONREAD) { int v = 0; if (ioctl(fd, FIONREAD, &v)) return lan_err(errno); memcpy(data, &v, 4); return 0; }
    if (req == LS_FIONBIO) { int v; memcpy(&v, data, 4); atomic_store(&g_lan[i].nonblock, (uint8_t)(v != 0)); lan_host_nonblock(fd, v != 0); return 0; }
    return lan_gerr(LE_ENOTTY);
}
int dm_lan_setsockopt(int fd, int level, int name, const void *v, unsigned n) { t_lan_touched = 0;
    lan_opt k = lan_opt_kind(level, name); int ival = 0, e = 0;
    if (k == LO_NONE || k == LO_ERROR || k == LO_TYPE) return lan_gerr(LE_ENOPROTOOPT);
    if (!v) return lan_gerr(LE_EFAULT);
    if (n >= 4) memcpy(&ival, v, 4); else if (n == 1) ival = *(const uint8_t *)v;
    switch (k) {
    case LO_REUSEADDR: case LO_KEEPALIVE: case LO_BROADCAST: case LO_OOBINLINE: case LO_SNDBUF: case LO_RCVBUF:
    case LO_REUSEPORT: {
        int hn = k == LO_REUSEADDR ? SO_REUSEADDR : k == LO_KEEPALIVE ? SO_KEEPALIVE : k == LO_BROADCAST ? SO_BROADCAST : k == LO_OOBINLINE ? SO_OOBINLINE :
                 k == LO_SNDBUF ? SO_SNDBUF : k == LO_RCVBUF ? SO_RCVBUF :
#ifdef SO_REUSEPORT
                 SO_REUSEPORT;
#else
                 SO_REUSEADDR;
#endif
        if (n < 1) return lan_gerr(LE_EINVAL);
        return setsockopt(fd, SOL_SOCKET, hn, &ival, sizeof ival) ? lan_err(errno) : 0;
    }
    case LO_LINGER: {
        if (n < 8) return lan_gerr(LE_EINVAL);
        struct linger l; int g[2]; memcpy(g, v, 8); l.l_onoff = g[0]; l.l_linger = g[1];
        return setsockopt(fd, SOL_SOCKET, SO_LINGER, &l, sizeof l) ? lan_err(errno) : 0;
    }
    case LO_SNDTIMEO: case LO_RCVTIMEO: {
        if (n < 16) return lan_gerr(LE_EINVAL);
        int64_t g[2]; memcpy(g, v, 16); struct timeval t = {(time_t)g[0], (suseconds_t)g[1]};
        return setsockopt(fd, SOL_SOCKET, k == LO_SNDTIMEO ? SO_SNDTIMEO : SO_RCVTIMEO, &t, sizeof t) ? lan_err(errno) : 0;
    }
    case LO_IP_TOS: case LO_IP_TTL: if (n < 1) return lan_gerr(LE_EINVAL); return setsockopt(fd, IPPROTO_IP, k == LO_IP_TOS ? IP_TOS : IP_TTL, &ival, sizeof ival) ? lan_err(errno) : 0;
    case LO_IP_MULTICAST_TTL: case LO_IP_MULTICAST_LOOP: {
        if (n < 1) return lan_gerr(LE_EINVAL);
        unsigned char c = (unsigned char)ival;   // the game passes one byte, BSD's u_char; Linux takes that, or an int
        return setsockopt(fd, IPPROTO_IP, k == LO_IP_MULTICAST_TTL ? IP_MULTICAST_TTL : IP_MULTICAST_LOOP, &c, sizeof c) ? lan_err(errno) : 0;
    }
    case LO_IP_MULTICAST_IF: { if (n < 4) return lan_gerr(LE_EINVAL); struct in_addr a; memcpy(&a, v, 4); return setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &a, sizeof a) ? lan_err(errno) : 0; }
    case LO_IP_ADD_MEMBERSHIP: case LO_IP_DROP_MEMBERSHIP: {
        if (n < 8) return lan_gerr(LE_EINVAL);
        struct ip_mreq m; memcpy(&m, v, 8);
        if (!lan_addr_ok(ntohl(m.imr_multiaddr.s_addr))) { lan_refuse(LR_ADDR); return lan_gerr(LE_ENETDOWN); }
        return setsockopt(fd, IPPROTO_IP, k == LO_IP_ADD_MEMBERSHIP ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, &m, sizeof m) ? lan_err(errno) : 0;
    }
    default: (void)e; return lan_gerr(LE_ENOPROTOOPT);
    }
}
int dm_lan_getsockopt(int fd, int level, int name, void *v, unsigned *n) { t_lan_touched = 0;
    lan_opt k = lan_opt_kind(level, name);
    if (k == LO_NONE || k == LO_IP_MULTICAST_IF || k == LO_IP_ADD_MEMBERSHIP || k == LO_IP_DROP_MEMBERSHIP) return lan_gerr(LE_ENOPROTOOPT);
    if (!v || !n) return lan_gerr(LE_EFAULT);
    if (k == LO_TYPE) { int t = LS_SOCK_DGRAM; if (*n >= 4) { memcpy(v, &t, 4); *n = 4; } return 0; }
    if (k == LO_LINGER) { struct linger l; socklen_t sl = sizeof l; if (*n < 8) return lan_gerr(LE_EINVAL); if (getsockopt(fd, SOL_SOCKET, SO_LINGER, &l, &sl)) return lan_err(errno);
                          int g[2] = {l.l_onoff, l.l_linger}; memcpy(v, g, 8); *n = 8; return 0; }
    if (k == LO_SNDTIMEO || k == LO_RCVTIMEO) { struct timeval t; socklen_t sl = sizeof t; if (*n < 16) return lan_gerr(LE_EINVAL);
                          if (getsockopt(fd, SOL_SOCKET, k == LO_SNDTIMEO ? SO_SNDTIMEO : SO_RCVTIMEO, &t, &sl)) return lan_err(errno);
                          int64_t g[2] = {t.tv_sec, t.tv_usec}; memcpy(v, g, 16); *n = 16; return 0; }
    int hl = SOL_SOCKET, hn;
    switch (k) {
    case LO_REUSEADDR: hn = SO_REUSEADDR; break; case LO_KEEPALIVE: hn = SO_KEEPALIVE; break; case LO_BROADCAST: hn = SO_BROADCAST; break; case LO_OOBINLINE: hn = SO_OOBINLINE; break;
    case LO_SNDBUF: hn = SO_SNDBUF; break; case LO_RCVBUF: hn = SO_RCVBUF; break; case LO_ERROR: hn = SO_ERROR; break;
#ifdef SO_REUSEPORT
    case LO_REUSEPORT: hn = SO_REUSEPORT; break;
#else
    case LO_REUSEPORT: hn = SO_REUSEADDR; break;
#endif
    case LO_IP_TOS: hl = IPPROTO_IP; hn = IP_TOS; break; case LO_IP_TTL: hl = IPPROTO_IP; hn = IP_TTL; break;
    case LO_IP_MULTICAST_TTL: hl = IPPROTO_IP; hn = IP_MULTICAST_TTL; break; case LO_IP_MULTICAST_LOOP: hl = IPPROTO_IP; hn = IP_MULTICAST_LOOP; break;
    default: return lan_gerr(LE_ENOPROTOOPT);
    }
    int val = 0; socklen_t sl = sizeof val;
    if (getsockopt(fd, hl, hn, &val, &sl)) return lan_err(errno);
    if (k == LO_ERROR) val = lan_errno_to_guest(val);
    if (*n >= 4) { memcpy(v, &val, 4); *n = 4; } else if (*n >= 1) { *(uint8_t *)v = (uint8_t)val; *n = 1; }
    return 0;
}
// Poll of the LAN descriptors among p (the guest's pollfd list: {i32 fd, i16 events, i16 revents}); the other entries get revents 0. Returns how many LAN entries are ready, or -1
typedef struct { int32_t fd; int16_t events, revents; } lan_pfd;
int dm_lan_poll(void *fds, uint64_t n, int ms) { t_lan_touched = 0;
    lan_pfd *p = fds; struct pollfd h[LAN_POLL_MAX]; int idx[LAN_POLL_MAX]; unsigned m = 0;
    for (uint64_t i = 0; i < n; i++) {
        p[i].revents = 0;
        if (!dm_lan_fd(p[i].fd)) continue;
        if (m == LAN_POLL_MAX) return lan_gerr(LE_EINVAL);
        h[m].fd = p[i].fd; h[m].events = lan_poll_h(p[i].events); h[m].revents = 0; idx[m++] = (int)i;
    }
    if (!m) return 0;
    int r;
    if (ms) dm_thread_native_wait(1);
    r = poll(h, m, ms);   // an interrupted wait is a short one (EINTR: 0 ready): the caller loops on its own clock
    int se = errno;
    if (ms) dm_thread_native_wait(0);
    if (r < 0) return se == EINTR ? 0 : lan_err(se);
    for (unsigned i = 0; i < m; i++) p[idx[i]].revents = lan_poll_g(h[i].revents);
    return r;
}

// ---- name lookups: numeric IPv4 only, no DNS ----
// The game's SWITCH socket subsystem calls GetAddrInfo(host, service, hints, &res) with a dotted address typed by the player, and reads the list as Horizon's addrinfo (the Linux
// 64-bit layout: ai_flags +0, ai_family +4, ai_socktype +8, ai_protocol +12, ai_addrlen +16, ai_canonname +24, ai_addr +32, ai_next +40; main+0x1e54824 to 0x1e54bb8), then
// FreeAddrInfo (main+0x1e54bc0). One entry per call: AF_INET, the type and protocol of the hints (UDP datagram when none), the address as a BSD sockaddr_in. A NULL host answers with
// the Wi-Fi address (passive flag 1: 0.0.0.0). A real name is refused, as before: EAI_NONAME 8 (a dotted address with a part over 255 is one too); EAI_FAIL 4 for the rest
#define LAN_AI_SIZE 48
int dm_lan_getaddrinfo(const char *host, const char *serv, const void *hints, void **res) {
    t_lan_touched = 0;
    if (res) *res = NULL;
    const uint8_t *hn = hints; int flags = 0, fam = 0, type = 0, proto = 0;
    if (hn) { memcpy(&flags, hn, 4); memcpy(&fam, hn + 4, 4); memcpy(&type, hn + 8, 4); memcpy(&proto, hn + 12, 4); }
    if (fam != 0 && fam != 2) return 9;   // EAI_FAMILY
    uint32_t ip = 0;
    if (!host || !*host) { uint32_t m, g; if (!(flags & 1) && !dm_lan_ip_config(&ip, &m, &g)) ip = htonl(0x7f000001); }
    else {
        unsigned a[4]; char tail; int k = sscanf(host, "%u.%u.%u.%u%c", &a[0], &a[1], &a[2], &a[3], &tail);
        if (k != 4 || a[0] > 255 || a[1] > 255 || a[2] > 255 || a[3] > 255) { dm_lan_refuse_name(); return k == 4 ? 8 : 4; }
        ip = htonl((a[0] << 24) | (a[1] << 16) | (a[2] << 8) | a[3]);
        if (!lan_addr_ok(ntohl(ip))) { dm_lan_refuse_name(); return 8; }
    }
    unsigned port = 0; if (serv && *serv) { char *e; unsigned long v = strtoul(serv, &e, 10); if (*e || v > 65535) return 8; port = (unsigned)v; }
    uint8_t *ai = calloc(1, LAN_AI_SIZE + 16);
    if (!ai) return 10;   // EAI_MEMORY
    if (!type) type = 2;
    if (!proto) proto = type == 1 ? 6 : 17;
    unsigned sl = 16; uint16_t pn = htons((uint16_t)port);
    int f2 = 2; unsigned al = 16;
    memcpy(ai + 4, &f2, 4); memcpy(ai + 8, &type, 4); memcpy(ai + 12, &proto, 4); memcpy(ai + 16, &al, 4);
    uint8_t *sa = ai + LAN_AI_SIZE; lan_sa_out(sa, &sl, ip, pn);
    uint64_t p = (uint64_t)(uintptr_t)sa; memcpy(ai + 32, &p, 8);
    *res = ai; return 0;
}
void dm_lan_freeaddrinfo(void *ai) { free(ai); }
// Reverse of the above for GetNameInfo: only the numeric form (dotted address, decimal port) is answered, whatever the flags say
int dm_lan_getnameinfo(const void *sa, unsigned sl, char *host, unsigned hl, char *serv, unsigned sv) {
    uint32_t ip; uint16_t pn;
    if (!sa || lan_sa_in(sa, sl, &ip, &pn)) return 9;   // EAI_FAMILY
    if (host && hl) { unsigned h = ntohl(ip); snprintf(host, hl, "%u.%u.%u.%u", h >> 24, (h >> 16) & 255, (h >> 8) & 255, h & 255); }
    if (serv && sv) snprintf(serv, sv, "%u", ntohs(pn));
    return 0;
}
#endif
