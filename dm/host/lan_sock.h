// LAN sockets (DM_LAN): the translation between what a Horizon game passes to nn::socket and what the host's sockets take. Pure functions and tables, no host state:
// dm/host/tests/t_net_lan.c checks them, hle_lan.h runs them on real sockets.
//
// What Horizon's nn::socket looks like to a game, and where each table below comes from. Nothing here is guessed.
//  - Errors: Horizon numbers them as Linux does (libnx's convert_errno.c, "Nintendo actually used the Linux errno definitions for their FreeBSD build"). Minecraft Dungeons'
//    own errno -> ESocketErrors table (jump table main+0x64ad1e0, indexed by errno + 1, used by the Switch socket subsystem's GetLastErrorCode, main+0x1e551e0) maps 4 -> EINTR,
//    9 -> EBADF, 11 -> EWOULDBLOCK, 88..111 -> ENOTSOCK..ECONNREFUSED, 112 -> EHOSTDOWN, 113 -> EHOSTUNREACH, 114 -> EALREADY, 115 -> EINPROGRESS: Linux's numbers, so a Linux
//    or Android host's errno needs no translation. Other hosts go through lan_errno_to_guest().
//  - sockaddr_in: BSD's. {u8 sin_len, u8 sin_family, u16 port (big endian), u32 address (big endian), 8 zero bytes}, 16 bytes. The game's address object (main+0x1e52710
//    and +0x1e527e0) zeroes 0x80 bytes and stores only the family byte (at +1), the port (+2) and the address (+4): sin_len stays 0, so it is ignored on input and written (16)
//    on output.
//  - Socket options: BSD's values with SOL_SOCKET = 0xffff. Seen in the game's setsockopt/getsockopt calls (main+0x1e53f60..0x1e54340): level 0xffff options 0x20 (SO_BROADCAST),
//    4 (SO_REUSEADDR), 0x200 (SO_REUSEPORT), 0x80 (SO_LINGER, 8 bytes), 0x1001 (SO_SNDBUF), 0x1002 (SO_RCVBUF); level 0 (IPPROTO_IP) options 9..13 (IP_MULTICAST_IF, _TTL, _LOOP,
//    IP_ADD_MEMBERSHIP, IP_DROP_MEMBERSHIP). The rest of the table is FreeBSD's sys/socket.h and netinet/in.h, with the same numbers dm/peanuts/coop/coop_vnet.c uses.
//  - fcntl: F_GETFD 1, F_SETFD 2, F_GETFL 3, F_SETFL 4 (main+0x1e53f04 passes 3 and 4); O_NONBLOCK 0x800 (the game ORs 0x800 into the flags). FreeBSD's O_NONBLOCK, 4, is
//    taken as nonblocking too when a game sets it.
//  - ioctl: FIONREAD 0x4004667f and FIONBIO 0x8004667e, BSD's (the game's Ioctl wrapper loads 0x4004667f, main+0x1e5389c).
//  - Message flags: MSG_PEEK 2 and MSG_WAITALL 0x40, BSD's (the game turns Unreal's flags into them at main+0x1e53b34: bit 1 stays, bit 8 becomes 0x40). MSG_DONTWAIT 0x80 and
//    MSG_TRUNC 0x10 are FreeBSD's.
//  - pollfd: {i32 fd, i16 events, i16 revents}; the event bits are BSD's, equal to Linux's but POLLWRBAND (0x100 BSD, 0x200 Linux).
//  - Shutdown: 0 read, 1 write, 2 both (the game's own mapping, main+0x1e5363c).
//  - Socket(family, type, protocol): AF_INET 2, SOCK_STREAM 1, SOCK_DGRAM 2, IPPROTO_UDP 17 (main+0x1e57aa0 passes 2 / 0x11 for UDP). Type flags 0x20000000 (nonblocking) and
//    0x10000000 (close on exec) are Horizon's.
#ifndef DM_LAN_SOCK_H
#define DM_LAN_SOCK_H
#include <stdint.h>
#include <string.h>
#include <errno.h>

enum {
    LS_AF_INET = 2, LS_SOCK_STREAM = 1, LS_SOCK_DGRAM = 2, LS_IPPROTO_UDP = 17, LS_SOCK_NONBLOCK = 0x20000000, LS_SOCK_CLOEXEC = 0x10000000,
    LS_SOL_SOCKET = 0xffff, LS_IPPROTO_IP = 0,
    LS_SO_REUSEADDR = 0x4, LS_SO_KEEPALIVE = 0x8, LS_SO_BROADCAST = 0x20, LS_SO_LINGER = 0x80, LS_SO_OOBINLINE = 0x100, LS_SO_REUSEPORT = 0x200,
    LS_SO_SNDBUF = 0x1001, LS_SO_RCVBUF = 0x1002, LS_SO_SNDTIMEO = 0x1005, LS_SO_RCVTIMEO = 0x1006, LS_SO_ERROR = 0x1007, LS_SO_TYPE = 0x1008,
    LS_IP_TOS = 3, LS_IP_TTL = 4, LS_IP_MULTICAST_IF = 9, LS_IP_MULTICAST_TTL = 10, LS_IP_MULTICAST_LOOP = 11, LS_IP_ADD_MEMBERSHIP = 12, LS_IP_DROP_MEMBERSHIP = 13,
    LS_F_GETFD = 1, LS_F_SETFD = 2, LS_F_GETFL = 3, LS_F_SETFL = 4, LS_O_NONBLOCK = 0x800, LS_O_NONBLOCK_BSD = 4, LS_O_RDWR = 2,
    LS_MSG_PEEK = 0x2, LS_MSG_TRUNC = 0x10, LS_MSG_WAITALL = 0x40, LS_MSG_DONTWAIT = 0x80,
    LS_POLLIN = 1, LS_POLLPRI = 2, LS_POLLOUT = 4, LS_POLLERR = 8, LS_POLLHUP = 0x10, LS_POLLNVAL = 0x20, LS_POLLRDNORM = 0x40, LS_POLLRDBAND = 0x80, LS_POLLWRBAND = 0x100,
    LS_SOCKADDR_IN_LEN = 16,
};
#define LS_FIONREAD 0x4004667fu
#define LS_FIONBIO 0x8004667eu

// Linux errno numbers, which the game and Horizon use
enum { LE_EPERM = 1, LE_EINTR = 4, LE_EBADF = 9, LE_EAGAIN = 11, LE_ENOMEM = 12, LE_EACCES = 13, LE_EFAULT = 14, LE_EINVAL = 22, LE_EMFILE = 24, LE_ENOTTY = 25, LE_EPIPE = 32,
       LE_EDESTADDRREQ = 89, LE_EMSGSIZE = 90, LE_ENOPROTOOPT = 92, LE_EPROTONOSUPPORT = 93, LE_EOPNOTSUPP = 95, LE_EAFNOSUPPORT = 97, LE_EADDRINUSE = 98, LE_EADDRNOTAVAIL = 99,
       LE_ENETDOWN = 100, LE_ENETUNREACH = 101, LE_ECONNRESET = 104, LE_ENOBUFS = 105, LE_EISCONN = 106, LE_ENOTCONN = 107, LE_ETIMEDOUT = 110, LE_ECONNREFUSED = 111,
       LE_EHOSTUNREACH = 113, LE_ENOTSOCK = 88 };

// The host's errno as a Linux one (the identity on Linux and Android)
static inline int lan_errno_to_guest(int e) {
#if defined(__linux__)
    return e;
#else
    switch (e) {
    case 0: return 0;
    case EPERM: return LE_EPERM; case EINTR: return LE_EINTR; case EBADF: return LE_EBADF; case EAGAIN: return LE_EAGAIN; case ENOMEM: return LE_ENOMEM;
    case EACCES: return LE_EACCES; case EFAULT: return LE_EFAULT; case EINVAL: return LE_EINVAL; case EMFILE: return LE_EMFILE; case EPIPE: return LE_EPIPE;
#ifdef EDESTADDRREQ
    case EDESTADDRREQ: return LE_EDESTADDRREQ;
#endif
#ifdef EMSGSIZE
    case EMSGSIZE: return LE_EMSGSIZE;
#endif
#ifdef ENOPROTOOPT
    case ENOPROTOOPT: return LE_ENOPROTOOPT;
#endif
#ifdef EPROTONOSUPPORT
    case EPROTONOSUPPORT: return LE_EPROTONOSUPPORT;
#endif
#ifdef EOPNOTSUPP
    case EOPNOTSUPP: return LE_EOPNOTSUPP;
#endif
#ifdef EAFNOSUPPORT
    case EAFNOSUPPORT: return LE_EAFNOSUPPORT;
#endif
#ifdef EADDRINUSE
    case EADDRINUSE: return LE_EADDRINUSE;
#endif
#ifdef EADDRNOTAVAIL
    case EADDRNOTAVAIL: return LE_EADDRNOTAVAIL;
#endif
#ifdef ENETDOWN
    case ENETDOWN: return LE_ENETDOWN;
#endif
#ifdef ENETUNREACH
    case ENETUNREACH: return LE_ENETUNREACH;
#endif
#ifdef ECONNRESET
    case ECONNRESET: return LE_ECONNRESET;
#endif
#ifdef ENOBUFS
    case ENOBUFS: return LE_ENOBUFS;
#endif
#ifdef EISCONN
    case EISCONN: return LE_EISCONN;
#endif
#ifdef ENOTCONN
    case ENOTCONN: return LE_ENOTCONN;
#endif
#ifdef ETIMEDOUT
    case ETIMEDOUT: return LE_ETIMEDOUT;
#endif
#ifdef ECONNREFUSED
    case ECONNREFUSED: return LE_ECONNREFUSED;
#endif
#ifdef EHOSTUNREACH
    case EHOSTUNREACH: return LE_EHOSTUNREACH;
#endif
#ifdef ENOTSOCK
    case ENOTSOCK: return LE_ENOTSOCK;
#endif
#ifdef EWOULDBLOCK
    case EWOULDBLOCK: return LE_EAGAIN;
#endif
    default: return LE_EINVAL;
    }
#endif
}

// ---- addresses ----
// The guest's sockaddr_in -> address and port, both as they sit in the packet (network order). 0 or a Linux errno
static inline int lan_sa_in(const void *g, unsigned len, uint32_t *ip_be, uint16_t *port_be) {
    const uint8_t *a = g;
    if (!a || len < 8) return LE_EINVAL;
    if (a[1] != LS_AF_INET) return LE_EAFNOSUPPORT;
    uint16_t p; memcpy(&p, a + 2, 2); memcpy(ip_be, a + 4, 4);
    *port_be = p; return 0;
}
// An address and port -> the guest's sockaddr_in in a buffer of *len bytes; *len becomes the size the address needs (16), as getsockname does
static inline void lan_sa_out(void *g, unsigned *len, uint32_t ip_be, uint16_t port_be) {
    uint8_t full[LS_SOCKADDR_IN_LEN] = {LS_SOCKADDR_IN_LEN, LS_AF_INET};
    memcpy(full + 2, &port_be, 2); memcpy(full + 4, &ip_be, 4);
    if (g && len) memcpy(g, full, *len < LS_SOCKADDR_IN_LEN ? *len : LS_SOCKADDR_IN_LEN);
    if (len) *len = LS_SOCKADDR_IN_LEN;
}

// Where a LAN socket may send: private (10/8, 172.16/12, 192.168/16), link-local (169.254/16), shared address space (100.64/10, which VPN meshes use), loopback, this host
// (0.0.0.0), the limited broadcast, and multicast of the local network control block (224.0.0.0/24) and the administratively scoped block (239/8). Everything else is an address
// of the internet. ip is in host order
static inline int lan_addr_ok(uint32_t ip) {
    uint32_t a = ip >> 24, b = (ip >> 16) & 255;
    if (ip == 0 || ip == 0xffffffffu) return 1;
    if (a == 10 || a == 127 || a == 239) return 1;
    if (a == 172 && b >= 16 && b <= 31) return 1;
    if (a == 192 && b == 168) return 1;
    if (a == 169 && b == 254) return 1;
    if (a == 100 && b >= 64 && b <= 127) return 1;
    if (a == 224 && b == 0 && ((ip >> 8) & 255) == 0) return 1;
    return 0;
}

// ---- socket(): the guest's arguments -> whether this is a UDP IPv4 socket. 0, or the Linux errno to fail with (TCP and IPv6 are refused: LAN play is datagrams) ----
static inline int lan_socket_args(int family, int type, int proto, int *nonblock) {
    if (family != LS_AF_INET) return LE_EAFNOSUPPORT;
    if (nonblock) *nonblock = (type & LS_SOCK_NONBLOCK) != 0;
    if ((type & 0xff) != LS_SOCK_DGRAM) return LE_ENETDOWN;   // the answer of a network that is down, as for every other thing LAN play does not carry
    if (proto != 0 && proto != LS_IPPROTO_UDP) return LE_EPROTONOSUPPORT;
    return 0;
}

// ---- options: guest (level, name) -> the pair of the host's numbers, given as the host's own macros by the caller (SOL_SOCKET and the like are not equal everywhere) ----
// kinds: the result of lan_opt_kind, which the runtime maps onto <sys/socket.h> / <netinet/in.h> names
typedef enum {
    LO_NONE = 0, LO_REUSEADDR, LO_KEEPALIVE, LO_BROADCAST, LO_LINGER, LO_OOBINLINE, LO_REUSEPORT, LO_SNDBUF, LO_RCVBUF, LO_SNDTIMEO, LO_RCVTIMEO, LO_ERROR, LO_TYPE,
    LO_IP_TOS, LO_IP_TTL, LO_IP_MULTICAST_IF, LO_IP_MULTICAST_TTL, LO_IP_MULTICAST_LOOP, LO_IP_ADD_MEMBERSHIP, LO_IP_DROP_MEMBERSHIP,
} lan_opt;
static inline lan_opt lan_opt_kind(int level, int name) {
    if (level == LS_SOL_SOCKET) switch (name) {
        case LS_SO_REUSEADDR: return LO_REUSEADDR; case LS_SO_KEEPALIVE: return LO_KEEPALIVE; case LS_SO_BROADCAST: return LO_BROADCAST; case LS_SO_LINGER: return LO_LINGER;
        case LS_SO_OOBINLINE: return LO_OOBINLINE; case LS_SO_REUSEPORT: return LO_REUSEPORT; case LS_SO_SNDBUF: return LO_SNDBUF; case LS_SO_RCVBUF: return LO_RCVBUF;
        case LS_SO_SNDTIMEO: return LO_SNDTIMEO; case LS_SO_RCVTIMEO: return LO_RCVTIMEO; case LS_SO_ERROR: return LO_ERROR; case LS_SO_TYPE: return LO_TYPE;
        default: return LO_NONE;
    }
    if (level == LS_IPPROTO_IP) switch (name) {
        case LS_IP_TOS: return LO_IP_TOS; case LS_IP_TTL: return LO_IP_TTL; case LS_IP_MULTICAST_IF: return LO_IP_MULTICAST_IF; case LS_IP_MULTICAST_TTL: return LO_IP_MULTICAST_TTL;
        case LS_IP_MULTICAST_LOOP: return LO_IP_MULTICAST_LOOP; case LS_IP_ADD_MEMBERSHIP: return LO_IP_ADD_MEMBERSHIP; case LS_IP_DROP_MEMBERSHIP: return LO_IP_DROP_MEMBERSHIP;
        default: return LO_NONE;
    }
    return LO_NONE;
}

// ---- fcntl / ioctl / flags ----
// F_SETFL's argument: is the guest asking for nonblocking mode (Horizon's bit or FreeBSD's)
static inline int lan_fl_nonblock(long arg) { return (arg & (LS_O_NONBLOCK | LS_O_NONBLOCK_BSD)) != 0; }
// F_GETFL's answer: read-write, and the nonblocking bit as Horizon numbers it
static inline int lan_fl_get(int nonblock) { return LS_O_RDWR | (nonblock ? LS_O_NONBLOCK : 0); }
// Message flags: the guest's -> which of PEEK, WAITALL, DONTWAIT, TRUNC to ask for, as a bit set of the four; -1 for a bit nothing here carries
enum { LM_PEEK = 1, LM_WAITALL = 2, LM_DONTWAIT = 4, LM_TRUNC = 8 };
static inline int lan_msg_flags(int f) {
    int r = 0;
    if (f & LS_MSG_PEEK) r |= LM_PEEK;
    if (f & LS_MSG_WAITALL) r |= LM_WAITALL;
    if (f & LS_MSG_DONTWAIT) r |= LM_DONTWAIT;
    if (f & LS_MSG_TRUNC) r |= LM_TRUNC;
    if (f & ~(LS_MSG_PEEK | LS_MSG_WAITALL | LS_MSG_DONTWAIT | LS_MSG_TRUNC)) return -1;
    return r;
}
#endif
