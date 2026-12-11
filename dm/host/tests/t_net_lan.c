// LAN sockets (DM_LAN=1) through the socket hooks (hle_net.c, hle_lan.h) on loopback: socket and its refusals, bind / getsockname in the guest's sockaddr_in, sendto and recvfrom
// between two sockets, nonblocking mode and its error number, FIONREAD, options, poll and select with a LAN socket (and an eventfd beside it), the refusals of addresses outside the
// local network, and nifm's answer. The translation tables themselves are t_net_lan_xlate.c's. Expected values are written by hand.
#include "../hle_net.c"
static __thread int t_native;
void dm_thread_native_wait(int entering) { if (entering) t_native++; else if (t_native > 0) t_native--; else abort(); }
void dm_guest_sleep_ns(int64_t ns) { struct timespec t = {ns / 1000000000, ns % 1000000000}; nanosleep(&t, NULL); }
static int g_errno;
static int *errno_loc(void) { return &g_errno; }
void *guest_sym(const char *name) { return !strcmp(name, "__errno_location") ? (void *)errno_loc : NULL; }
static int checks, fails;
#define CHECK(c, s) do { checks++; int ok_ = !!(c); fails += !ok_; printf("%s %s\n", ok_ ? "ok" : "FAIL", s); } while (0)
static void sa(uint8_t *o, uint32_t ip_host, uint16_t port_host) {   // the guest's sockaddr_in
    memset(o, 0, 16); o[1] = 2; o[2] = (uint8_t)(port_host >> 8); o[3] = (uint8_t)port_host;
    o[4] = (uint8_t)(ip_host >> 24); o[5] = (uint8_t)(ip_host >> 16); o[6] = (uint8_t)(ip_host >> 8); o[7] = (uint8_t)ip_host;
}
#define LO 0x7f000001u
// hle_offline.c's SendTo hook is not part of this unit: the same call, as the hook makes it
static long h_sk_SendTo_for_test(int s, const void *b, unsigned long n, const uint8_t *addr) { return dm_lan_sendto(s, b, n, 0, addr, 16); }

int main(void) {
    setenv("DM_LAN", "1", 1); setenv("DM_LAN_IP", "192.168.7.9", 1);
    CHECK(dm_lan_on() == 1, "DM_LAN=1 turns it on");

    // nifm: the configured address, a /24 and a gateway on it
    uint32_t ip = 0, m = 0, g = 0;
    CHECK(h_nifm_Available() == 1 && h_nifm_OnHold() == 0, "nifm: a network is available, no request on hold");
    CHECK(h_nifm_GetIp(&ip) == RES_OK && ip == (uint32_t)(192 | 168 << 8 | 7 << 16 | 9u << 24), "nifm: the primary address (in_addr as stored: 192.168.7.9)");
    CHECK(dm_lan_ip_config(&ip, &m, &g) == 1 && m == (uint32_t)(255 | 255 << 8 | 255 << 16) && g == (uint32_t)(192 | 168 << 8 | 7 << 16 | 1u << 24), "nifm: netmask 255.255.255.0, gateway 192.168.7.1");

    // socket(): UDP yes, TCP and IPv6 no, with the error of a down network
    int a = h_sk_Socket(2, 2, 0), b = h_sk_Socket(2, 2, 17);
    CHECK(a >= 576 && b >= 576 && a != b && dm_lan_fd(a) && dm_lan_fd(b), "two UDP sockets: descriptors from 576 up");
    CHECK(h_nsk_Socket(2, 1, 0) == -1 && t_skerr == 100, "a TCP socket: refused, ENETDOWN 100");
    CHECK(h_sk_Socket(28, 2, 0) == -1 && t_skerr == 97, "an IPv6 socket: refused, EAFNOSUPPORT 97");

    // bind to loopback, port 0 (the host picks), and the guest's view of it
    uint8_t ga[16], gb[16], from[16];
    sa(ga, LO, 0); sa(gb, LO, 0);
    CHECK(h_sk_Bind(a, ga, 16) == 0 && h_sk_Bind(b, gb, 16) == 0, "bind both to 127.0.0.1:0");
    unsigned len = 16; memset(ga, 0xee, 16);
    CHECK(h_sk_GetSockName(a, ga, &len) == 0 && len == 16 && ga[0] == 16 && ga[1] == 2 && ga[4] == 127 && ga[7] == 1 && (ga[2] | ga[3]), "getsockname: 16 bytes, sin_len 16, family 2, 127.0.0.1, a port");
    len = 16; CHECK(h_sk_GetSockName(b, gb, &len) == 0, "and the other's");

    // nonblocking (the game's way: F_GETFL, then F_SETFL with 0x800), and an empty receive
    CHECK(h_sk_Fcntl(a, SK_F_GETFL, 0) == 2, "F_GETFL of a blocking socket: 2");
    CHECK(h_sk_Fcntl(a, SK_F_SETFL, 2 | 0x800) == 0 && h_sk_Fcntl(a, SK_F_GETFL, 0) == (2 | 0x800), "F_SETFL 0x800 sticks");
    char buf[64]; len = 16;
    CHECK(h_sk_RecvFrom(a, buf, sizeof buf, 0, from, &len) == -1 && t_skerr == 11 && g_errno == 11, "an empty nonblocking receive: EAGAIN 11 (the guest's errno too)");
    int in0 = t_native; sk_pollfd p0 = {a, SK_POLLIN, 0};
    CHECK(dm_sk_poll(&p0, 1, 0) == 0 && p0.revents == 0 && t_native == in0, "poll with timeout 0: nothing, no native wait");

    // sendto b from a, FIONREAD, receive with the sender's address
    CHECK(h_sk_Fcntl(b, SK_F_SETFL, 0x800) == 0, "b nonblocking");
    int o = 1; CHECK(h_sk_SetSockOpt(a, 0xffff, 0x20, &o, 4) == 0, "SO_BROADCAST (0x20) on");
    int v = 0; unsigned vl = 4; CHECK(h_sk_GetSockOpt(a, 0xffff, 0x20, &v, &vl) == 0 && v != 0 && vl == 4, "and reads back");
    CHECK(h_sk_SendTo_for_test(a, "hello", 5, gb) == 5, "sendto b: 5 bytes");
    sk_pollfd pb = {b, SK_POLLIN | SK_POLLOUT, 0};
    CHECK(dm_sk_poll(&pb, 1, 1000) == 1 && (pb.revents & SK_POLLIN) && (pb.revents & SK_POLLOUT), "b is readable and writable (guest poll bits)");
    int n = -1; CHECK(dm_lan_ioctl(b, 0x4004667fu, &n) == 0 && n == 5, "FIONREAD (BSD 0x4004667f): 5 bytes waiting");
    memset(from, 0xee, 16); len = 16;
    CHECK(h_sk_RecvFrom(b, buf, sizeof buf, 0, from, &len) == 5 && !memcmp(buf, "hello", 5) && len == 16 && from[1] == 2 && from[4] == 127 && from[7] == 1, "recvfrom: the data and a's address");
    CHECK(h_sk_SendTo_for_test(a, "peek!", 5, gb) == 5, "again");
    dm_sk_poll(&pb, 1, 1000);
    CHECK(h_sk_RecvFrom(b, buf, sizeof buf, 2 /* MSG_PEEK */, NULL, NULL) == 5 && h_sk_RecvFrom(b, buf, sizeof buf, 0, NULL, NULL) == 5, "MSG_PEEK (2) leaves the datagram");
    CHECK(h_sk_RecvFrom(b, buf, sizeof buf, 0x100, NULL, NULL) == -1 && t_skerr == 22, "a flag nothing here carries: EINVAL");

    // select: b readable after a send, through a guest fd_set (1024 bits)
    h_sk_SendTo_for_test(a, "sel", 3, gb);
    uint64_t rs[16] = {0}; int64_t tv[2] = {1, 0}; rs[b >> 6] |= 1ull << (b & 63);
    CHECK(dm_sk_select(1024, rs, NULL, NULL, tv) == 1 && (rs[b >> 6] >> (b & 63) & 1), "select: b is in the read set");
    h_sk_RecvFrom(b, buf, sizeof buf, 0, NULL, NULL);

    // a blocking receive is a native wait, and a receive timeout (SO_RCVTIMEO, a 64-bit timeval) ends it with EAGAIN
    int c = h_sk_Socket(2, 2, 0); uint8_t gc[16]; sa(gc, LO, 0); h_sk_Bind(c, gc, 16);
    int64_t to[2] = {0, 50000}; in0 = t_native;
    CHECK(h_sk_SetSockOpt(c, 0xffff, 0x1006, to, 16) == 0, "SO_RCVTIMEO 50 ms");
    CHECK(h_sk_RecvFrom(c, buf, sizeof buf, 0, NULL, NULL) == -1 && t_skerr == 11 && t_native == in0, "a blocking receive that times out: EAGAIN, and out of the native wait again");

    // options: refused ones and the multicast group check
    CHECK(h_sk_SetSockOpt(c, 0xffff, 2, &o, 4) == -1 && t_skerr == 92, "Linux's SO_REUSEADDR number (2) is not a Horizon option: ENOPROTOOPT 92");
    CHECK(h_sk_SetSockOpt(c, 0xffff, 4, &o, 4) == 0 && h_sk_SetSockOpt(c, 0xffff, 0x1001, &o, 4) == 0, "SO_REUSEADDR (4) and SO_SNDBUF accepted");
    uint8_t ttl = 1; CHECK(h_sk_SetSockOpt(c, 0, 10, &ttl, 1) == 0, "IP_MULTICAST_TTL (10), one byte");
    uint32_t mreq[2] = {htonl(0x08080808u), 0};
    CHECK(h_sk_SetSockOpt(c, 0, 12, mreq, 8) == -1 && t_skerr == 100, "IP_ADD_MEMBERSHIP of a public group: refused, ENETDOWN");

    // nothing leaves the local network
    uint8_t pub[16]; sa(pub, 0x08080808u, 53);
    CHECK(h_sk_SendTo_for_test(a, "x", 1, pub) == -1 && t_skerr == 100, "sendto 8.8.8.8: refused, ENETDOWN 100");
    CHECK(h_sk_Connect(c, pub, 16) == -1 && t_skerr == 100, "connect 8.8.8.8: refused");
    sa(pub, 0xffffffffu, 7777);
    CHECK(dm_lan_sendto(a, "x", 1, 0, pub, 16) == 1, "the limited broadcast is allowed");
    CHECK(h_sk_GetHostEnt21("example.com") == NULL && t_skerr == 100, "a name lookup: refused");
    { void *ai = NULL; uint8_t hint[48] = {0}; hint[4] = 2; hint[8] = 2;
      CHECK(h_sk_GetAddrInfo("192.168.7.20", "7777", hint, &ai) == 0 && ai, "GetAddrInfo of a dotted address: 0 and a result");
      const uint8_t *r = ai; uint64_t pa = 0; if (ai) memcpy(&pa, r + 32, 8); const uint8_t *s2 = (const uint8_t *)(uintptr_t)pa;
      CHECK(ai && r[4] == 2 && r[8] == 2 && r[12] == 17 && r[16] == 16 && pa && s2[0] == 16 && s2[1] == 2 && s2[2] == 0x1e && s2[3] == 0x61 && s2[4] == 192 && s2[7] == 20,
            "the list: family 2, datagram, protocol 17, addrlen 16, ai_addr a BSD sockaddr_in 192.168.7.20:7777, ai_next NULL");
      h_sk_FreeAddrInfo(ai);
      CHECK(h_sk_GetAddrInfo("example.com", NULL, hint, &ai) != 0 && !ai, "GetAddrInfo of a name: refused");
      CHECK(h_sk_GetAddrInfo("8.8.8.8", NULL, hint, &ai) != 0 && !ai, "GetAddrInfo of an internet address: refused");
      char hn[32], sv[8]; uint8_t g2[16]; sa(g2, 0xc0a80714u, 7777);
      CHECK(dm_lan_getnameinfo(g2, 16, hn, sizeof hn, sv, sizeof sv) == 0 && !strcmp(hn, "192.168.7.20") && !strcmp(sv, "7777"), "GetNameInfo: numeric host and port");
    }
    CHECK(h_nsk_GetErrno() == 0 || t_lan_touched, "errno helper callable");
    { char xb[16]; dm_lan_setsockopt(a, 0xffff, 0x20, (int[]){1}, 4); CHECK(dm_sk_geterr() == 0, "GetLastErrno after a successful call: 0, not the offline 50"); (void)xb; }
    CHECK(h_sk_Listen(c, 1) == -1 && t_skerr == 95, "listen on a datagram socket: EOPNOTSUPP 95");

    // an eventfd and a LAN socket in one poll
    int e = h_sk_EventFd(0, 6); h_sk_EventFdWrite(e, 1); h_sk_SendTo_for_test(a, "mix", 3, gb);
    sk_pollfd mix[2] = {{e, SK_POLLIN, 0}, {b, SK_POLLIN, 0}};
    CHECK(dm_sk_poll(mix, 2, 1000) >= 1, "mixed poll returns");
    int got = dm_sk_poll(mix, 2, 100);
    CHECK(got == 2 && mix[0].revents == SK_POLLIN && mix[1].revents == SK_POLLIN, "both the eventfd and the LAN socket are ready");

    // a host announces (a nonzero bound port); a client that joined does not; the state ends with its socket, so a device that joined and then hosts announces again
    uint8_t gs[16]; sa(gs, LO, 47990);
    int sv = h_sk_Socket(2, 2, 0);
    CHECK(h_sk_Bind(sv, gs, 16) == 0 && dm_lan_listening() == 47990, "a socket bound to a nonzero port is a host's: listening");
    dm_lan_join_watch(LO);
    CHECK(dm_lan_listening() == 0, "a Join under way: that socket is the client's, not announced");
    CHECK(h_sk_Close(sv) == 0 && dm_lan_listening() == 0, "its close ends the state");
    sa(gs, LO, 47991);
    sv = h_sk_Socket(2, 2, 0);
    CHECK(h_sk_Bind(sv, gs, 16) == 0 && dm_lan_listening() == 47991, "a host after the join: announced again");
    CHECK(h_sk_Close(sv) == 0 && dm_lan_listening() == 0, "closing the host stops it");

    // close
    CHECK(h_sk_Close(a) == 0 && !dm_lan_fd(a) && h_sk_Close(b) == 0 && h_sk_Close(c) == 0 && h_sk_Close(e) == 0, "close frees them");
    CHECK(h_sk_Close(a) == -1, "a second close fails");
    printf("lan: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
