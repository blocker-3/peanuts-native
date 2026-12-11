// LAN sockets (DM_LAN) translation unit test (lan_sock.h): the guest's BSD-style sockaddr_in, socket options, fcntl / ioctl numbers, message flags and errors, and which addresses
// a LAN socket may reach. Pure functions, nothing of the host's: expected values are written by hand from the numbers the game itself uses (the source of each table is in lan_sock.h).
#include <stdio.h>
#include "../lan_sock.h"
#include "../lan_find.h"
static int checks, fails;
#define CHECK(c, s) do { checks++; int ok_ = !!(c); fails += !ok_; printf("%s %s\n", ok_ ? "ok" : "FAIL", s); } while (0)
#define IP(a, b, c, d) (((uint32_t)(a) << 24) | ((b) << 16) | ((c) << 8) | (d))

int main(void) {
    // sockaddr_in: BSD layout, as the game builds it (main+0x1e52710: family byte at +1, port at +2, address at +4, sin_len left 0)
    uint8_t in[16] = {0, 2, 0x1e, 0x61, 192, 168, 1, 50};   // port 7777
    uint32_t ip = 0; uint16_t port = 0;
    CHECK(lan_sa_in(in, 16, &ip, &port) == 0 && ip == (uint32_t)(192 | 168 << 8 | 1 << 16 | 50u << 24) && port == (uint16_t)(0x1e | 0x61 << 8), "sockaddr_in in: address and port stay in network order, sin_len 0 is ignored");
    in[1] = 30;
    CHECK(lan_sa_in(in, 16, &ip, &port) == LE_EAFNOSUPPORT, "a family that is not AF_INET: EAFNOSUPPORT (97)");
    in[1] = 2;
    CHECK(lan_sa_in(in, 4, &ip, &port) == LE_EINVAL && lan_sa_in(NULL, 16, &ip, &port) == LE_EINVAL, "too short, or none: EINVAL");
    uint8_t out[32]; memset(out, 0xee, sizeof out); unsigned len = 32;
    lan_sa_out(out, &len, ip, port);
    CHECK(len == 16 && out[0] == 16 && out[1] == 2 && out[2] == 0x1e && out[3] == 0x61 && out[4] == 192 && out[7] == 50 && out[8] == 0 && out[15] == 0 && out[16] == 0xee, "sockaddr_in out: 16 bytes, sin_len 16, family 2, 8 zero bytes");
    memset(out, 0xee, sizeof out); len = 6;
    lan_sa_out(out, &len, ip, port);
    CHECK(len == 16 && out[5] == 168 && out[6] == 0xee, "a buffer of 6 bytes: truncated, the size needed reported");

    // where a LAN socket may send
    CHECK(lan_addr_ok(IP(192, 168, 0, 1)) && lan_addr_ok(IP(10, 255, 1, 1)) && lan_addr_ok(IP(172, 16, 0, 1)) && lan_addr_ok(IP(172, 31, 255, 255)), "private ranges");
    CHECK(!lan_addr_ok(IP(172, 15, 0, 1)) && !lan_addr_ok(IP(172, 32, 0, 1)) && !lan_addr_ok(IP(192, 169, 0, 1)) && !lan_addr_ok(IP(11, 0, 0, 1)), "next to the private ranges: no");
    CHECK(lan_addr_ok(IP(169, 254, 3, 4)) && lan_addr_ok(IP(100, 64, 0, 1)) && lan_addr_ok(IP(100, 127, 255, 255)) && !lan_addr_ok(IP(100, 63, 0, 1)) && !lan_addr_ok(IP(100, 128, 0, 1)), "link-local and 100.64/10");
    CHECK(lan_addr_ok(IP(255, 255, 255, 255)) && lan_addr_ok(IP(192, 168, 1, 255)) && lan_addr_ok(IP(127, 0, 0, 1)) && lan_addr_ok(0), "broadcast, directed broadcast, loopback, this host");
    CHECK(lan_addr_ok(IP(224, 0, 0, 251)) && lan_addr_ok(IP(239, 255, 255, 250)) && !lan_addr_ok(IP(224, 0, 1, 1)) && !lan_addr_ok(IP(225, 1, 1, 1)), "local multicast only");
    CHECK(!lan_addr_ok(IP(8, 8, 8, 8)) && !lan_addr_ok(IP(1, 1, 1, 1)) && !lan_addr_ok(IP(20, 42, 65, 90)) && !lan_addr_ok(IP(255, 255, 255, 254)), "public addresses: refused");

    // socket()
    int nb = -1;
    CHECK(lan_socket_args(2, 2, 0, &nb) == 0 && nb == 0 && lan_socket_args(2, 2, 17, &nb) == 0, "AF_INET SOCK_DGRAM, protocol 0 or UDP");
    CHECK(lan_socket_args(2, 2 | LS_SOCK_NONBLOCK, 0, &nb) == 0 && nb == 1, "the nonblocking type flag");
    CHECK(lan_socket_args(2, 1, 0, &nb) == LE_ENETDOWN && lan_socket_args(2, 1, 6, &nb) == LE_ENETDOWN, "TCP: the error of a network that is down (100)");
    CHECK(lan_socket_args(28, 2, 0, &nb) == LE_EAFNOSUPPORT && lan_socket_args(2, 2, 6, &nb) == LE_EPROTONOSUPPORT, "IPv6 and a protocol that is not UDP");

    // options: the numbers the game passes (main+0x1e53f60..)
    CHECK(lan_opt_kind(0xffff, 0x20) == LO_BROADCAST && lan_opt_kind(0xffff, 4) == LO_REUSEADDR && lan_opt_kind(0xffff, 0x200) == LO_REUSEPORT && lan_opt_kind(0xffff, 0x80) == LO_LINGER, "SOL_SOCKET: BROADCAST 0x20, REUSEADDR 4, REUSEPORT 0x200, LINGER 0x80");
    CHECK(lan_opt_kind(0xffff, 0x1001) == LO_SNDBUF && lan_opt_kind(0xffff, 0x1002) == LO_RCVBUF && lan_opt_kind(0xffff, 0x1007) == LO_ERROR && lan_opt_kind(0xffff, 0x1008) == LO_TYPE, "SNDBUF, RCVBUF, ERROR, TYPE");
    CHECK(lan_opt_kind(0, 9) == LO_IP_MULTICAST_IF && lan_opt_kind(0, 10) == LO_IP_MULTICAST_TTL && lan_opt_kind(0, 11) == LO_IP_MULTICAST_LOOP && lan_opt_kind(0, 12) == LO_IP_ADD_MEMBERSHIP && lan_opt_kind(0, 13) == LO_IP_DROP_MEMBERSHIP, "IPPROTO_IP: multicast 9..13");
    CHECK(lan_opt_kind(0xffff, 2) == LO_NONE && lan_opt_kind(6, 1) == LO_NONE && lan_opt_kind(1, 0x20) == LO_NONE, "Linux's SO_REUSEADDR (2), TCP's level, a wrong level: not options");

    // fcntl, ioctl
    CHECK(lan_fl_nonblock(0x800) && lan_fl_nonblock(4) && lan_fl_nonblock(0x802) && !lan_fl_nonblock(0) && !lan_fl_nonblock(2), "F_SETFL: O_NONBLOCK is 0x800 (the game ORs it in), FreeBSD's 4 counts too");
    CHECK(lan_fl_get(0) == 2 && lan_fl_get(1) == (2 | 0x800), "F_GETFL: read-write, and 0x800 once nonblocking");
    CHECK(LS_FIONREAD == 0x4004667fu && LS_FIONBIO == 0x8004667eu, "ioctl numbers are BSD's (the game's Ioctl loads 0x4004667f)");

    // message flags: UE's Peek 2 stays, its WaitAll (0x100 >> 2) is 0x40
    CHECK(lan_msg_flags(0) == 0 && lan_msg_flags(2) == LM_PEEK && lan_msg_flags(0x40) == LM_WAITALL && lan_msg_flags(0x80) == LM_DONTWAIT && lan_msg_flags(0x10) == LM_TRUNC, "message flags: PEEK 2, WAITALL 0x40, DONTWAIT 0x80, TRUNC 0x10");
    CHECK(lan_msg_flags(0x42) == (LM_PEEK | LM_WAITALL) && lan_msg_flags(0x100) == -1 && lan_msg_flags(1) == -1, "combined; a bit nothing carries (MSG_OOB, Linux's WAITALL) is refused");

    // finding games (lan_find.h): packet layout written by hand, one byte at a time
    {
        uint8_t pk[LF_LEN]; int ty = -1; uint64_t tid = 0; unsigned pt = 0; char nm[LF_NAME + 1];
        lan_find_build(pk, LF_ANNOUNCE, 0x01006C100EC08000ull, 7777, "Odin");
        CHECK(pk[0] == 'P' && pk[1] == 'N' && pk[2] == 'L' && pk[3] == 'G' && pk[4] == 2 && pk[5] == 0 && pk[6] == 0x1e && pk[7] == 0x61 && pk[8] == 0x01 && pk[9] == 0x00 && pk[10] == 0x6c && pk[15] == 0x00 && pk[16] == 'O' && pk[20] == 0 && pk[39] == 0, "find: an announcement is PNLG, version 2, type 0, port and title ID in network order, the name padded");
        CHECK(lan_find_parse(pk, LF_LEN, &ty, &tid, &pt, nm) == 1 && ty == LF_ANNOUNCE && tid == 0x01006C100EC08000ull && pt == 7777 && !strcmp(nm, "Odin"), "find: an announcement parses back");
        lan_find_build(pk, LF_QUERY, 0x01006C100EC08000ull, 0, "");
        CHECK(pk[5] == 1 && lan_find_parse(pk, LF_LEN, &ty, &tid, &pt, nm) == 1 && ty == LF_QUERY && pt == 0, "find: a query has type 1 and needs no port");
        lan_find_build(pk, LF_ANSWER, 0x01006C100EC08000ull, 7777, "Odin");
        CHECK(pk[5] == 2 && lan_find_parse(pk, LF_LEN, &ty, &tid, &pt, nm) == 1 && ty == LF_ANSWER, "find: an answer has type 2");
        lan_find_build(pk, LF_ANNOUNCE, 1, 0, "x");
        CHECK(lan_find_parse(pk, LF_LEN, &ty, &tid, &pt, nm) == 0, "find: an announcement without a port is refused");
        lan_find_build(pk, LF_ANNOUNCE, 1, 7777, "x"); pk[4] = 1;
        CHECK(lan_find_parse(pk, LF_LEN, &ty, &tid, &pt, nm) == 0, "find: version 1 is not read");
        lan_find_build(pk, LF_ANNOUNCE, 1, 7777, "x"); pk[5] = 3;
        CHECK(lan_find_parse(pk, LF_LEN, &ty, &tid, &pt, nm) == 0, "find: an unknown type is refused");
        lan_find_build(pk, LF_ANNOUNCE, 1, 7777, "x"); pk[0] = 'X';
        CHECK(lan_find_parse(pk, LF_LEN, &ty, &tid, &pt, nm) == 0, "find: another magic is refused");
        lan_find_build(pk, LF_ANNOUNCE, 1, 7777, "x");
        CHECK(lan_find_parse(pk, LF_LEN - 1, &ty, &tid, &pt, nm) == 0 && lan_find_parse(pk, 0, &ty, &tid, &pt, nm) == 0, "find: a short packet is refused");
        lan_find_build(pk, LF_ANNOUNCE, 1, 7777, "aéz");
        CHECK(lan_find_parse(pk, LF_LEN, &ty, &tid, &pt, nm) == 1 && !strcmp(nm, "a??z"), "find: a name keeps printable ASCII only");
        lan_find_build(pk, LF_ANNOUNCE, 1, 7777, "0123456789012345678901234567890123456789");
        CHECK(lan_find_parse(pk, LF_LEN, &ty, &tid, &pt, nm) == 1 && strlen(nm) == LF_NAME && pk[39] == '3', "find: a long name is cut at 24 bytes");
    }

    // errors: Linux's numbers, as the game's own table reads them (jump table main+0x64ad1e0)
    CHECK(LE_EAGAIN == 11 && LE_ENETDOWN == 100 && LE_EINTR == 4 && LE_EBADF == 9 && LE_ECONNREFUSED == 111 && LE_EHOSTUNREACH == 113 && LE_ENOTSOCK == 88, "error numbers are Linux's");
    CHECK(lan_errno_to_guest(0) == 0 && lan_errno_to_guest(EINTR) == 4 && lan_errno_to_guest(EBADF) == 9 && lan_errno_to_guest(EINVAL) == 22, "the host's errno becomes the guest's (the identity on Linux and Android)");

    printf("lan xlate: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
