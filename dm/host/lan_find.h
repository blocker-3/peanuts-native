// The packets of finding LAN games (hle_lan_join.c), pure: build and parse, no sockets. 40 bytes, UDP port 47731, network order:
//   0..3 "PNLG"   4 version (2)   5 type   6..7 the game's port (u16; 0 in a query)   8..15 the title ID (u64)   16..39 the device's name (24 bytes, NUL padded)
// Types: 0 announcement (a listening game, broadcast once a second), 1 query (a joiner's panel is open: broadcast once a second), 2 answer (to a query: the same as an
// announcement, sent to the asker alone). Version 1 had no type (byte 5 was 0): its packets are not read. The version rises when the layout changes
#ifndef LAN_FIND_H
#define LAN_FIND_H
#include <stdint.h>
#include <string.h>
enum { LF_LEN = 40, LF_VERSION = 2, LF_ANNOUNCE = 0, LF_QUERY = 1, LF_ANSWER = 2, LF_NAME = 24 };
static inline void lan_find_build(uint8_t out[LF_LEN], int type, uint64_t title_id, unsigned port, const char *name) {
    memset(out, 0, LF_LEN); memcpy(out, "PNLG", 4); out[4] = LF_VERSION; out[5] = (uint8_t)type;
    out[6] = (uint8_t)(port >> 8); out[7] = (uint8_t)port;
    for (int i = 0; i < 8; i++) out[8 + i] = (uint8_t)(title_id >> (56 - 8 * i));
    if (name) { size_t n = strlen(name); memcpy(out + 16, name, n < LF_NAME ? n : LF_NAME); }
}
// 1 and the fields when p is a packet of this version; name gets LF_NAME + 1 bytes, anything outside printable ASCII shown as '?'. An announcement or an answer needs a port
static inline int lan_find_parse(const uint8_t *p, long n, int *type, uint64_t *title_id, unsigned *port, char *name) {
    if (n != LF_LEN || memcmp(p, "PNLG", 4) || p[4] != LF_VERSION || p[5] > LF_ANSWER) return 0;
    unsigned pt = (unsigned)(p[6] << 8 | p[7]);
    if (p[5] != LF_QUERY && !pt) return 0;
    uint64_t t = 0; for (int i = 0; i < 8; i++) t = t << 8 | p[8 + i];
    *type = p[5]; *title_id = t; *port = pt;
    memcpy(name, p + 16, LF_NAME); name[LF_NAME] = 0;
    for (char *c = name; *c; c++) if ((unsigned char)*c < 32 || (unsigned char)*c > 126) *c = '?';
    return 1;
}
#endif
