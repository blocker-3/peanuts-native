// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Peanuts Native contributors
// SPDX-FileCopyrightText: Eden Emulator Project, yuzu Emulator Project, Citra Emulator Project (the protocol and the LDN logic this ports)
// The module's insides: the LDN structures as the SDK lays them out (Eden's src/core/hle/service/ldn/ldn_types.h), the room protocol's messages
// (src/network/room.h, room_member.h), and the node. Not for the host: it sees coop.h only.
#pragma once
#include "coop.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stddef.h>

// ---------- LDN structures (packed; the guest passes them by pointer) ----------
#pragma pack(push, 1)
typedef struct { uint64_t high, low; } ldn_session_id;
typedef struct { uint64_t local_communication_id; uint8_t r0[2]; uint16_t scene_id; uint8_t r1[4]; } ldn_intent_id;
typedef struct { ldn_intent_id intent; ldn_session_id session; } ldn_network_id;
typedef struct { uint8_t length; char raw[33]; } ldn_ssid;
typedef struct { uint8_t raw[6]; } ldn_mac;
typedef struct { ldn_mac bssid; ldn_ssid ssid; int16_t channel; int8_t link_level; uint8_t network_type; uint8_t r0[4]; } ldn_common_info;
typedef struct {
    uint32_t ipv4;                 // host byte order (Eden stores the address bytes reversed)
    ldn_mac mac;
    int8_t node_id;
    uint8_t is_connected;
    uint8_t user_name[33];
    uint8_t r0;
    int16_t local_communication_version;
    uint8_t r1[16];
} ldn_node_info;
typedef struct {
    uint8_t security_parameter[16];
    uint16_t security_mode;
    uint8_t station_accept_policy;
    uint8_t has_action_frame;
    uint8_t r0[2];
    uint8_t node_count_max;
    uint8_t node_count;
    ldn_node_info nodes[8];
    uint8_t r1[2];
    uint16_t advertise_data_size;
    uint8_t advertise_data[384];
    uint8_t r2[0x8C];
    uint64_t random_authentication_id;
} ldn_ldn_info;
typedef struct { ldn_network_id network_id; ldn_common_info common; ldn_ldn_info ldn; } ldn_network_info;
typedef struct { ldn_network_id network_id; uint32_t network_type; ldn_mac mac; ldn_ssid ssid; uint8_t r0[16]; uint32_t flag; } ldn_scan_filter;
typedef struct { uint16_t security_mode; uint16_t passphrase_size; uint8_t passphrase[64]; } ldn_security_config;
typedef struct { uint8_t user_name[33]; uint8_t r0[15]; } ldn_user_config;
typedef struct { uint8_t data[16]; ldn_session_id session_id; } ldn_security_parameter;
typedef struct { ldn_intent_id intent; int16_t channel; uint8_t node_count_max; uint8_t r0; uint16_t local_communication_version; uint8_t r1[10]; } ldn_network_config;
#pragma pack(pop)
_Static_assert(sizeof(ldn_common_info) == 0x30, "CommonNetworkInfo");
_Static_assert(sizeof(ldn_node_info) == 0x40, "NodeInfo");
_Static_assert(sizeof(ldn_ldn_info) == 0x430, "LdnNetworkInfo");
_Static_assert(sizeof(ldn_network_info) == 0x480, "NetworkInfo");
_Static_assert(sizeof(ldn_scan_filter) == 0x60, "ScanFilter");
_Static_assert(sizeof(ldn_security_config) == 0x44, "SecurityConfig");
_Static_assert(sizeof(ldn_user_config) == 0x30, "UserConfig");
_Static_assert(sizeof(ldn_security_parameter) == 0x20, "SecurityParameter");
_Static_assert(sizeof(ldn_network_config) == 0x20, "NetworkConfig");

enum { LDN_NODES = 8 };
enum { LDN_NONE, LDN_INITIALIZED, LDN_AP_OPENED, LDN_AP_CREATED, LDN_STATION_OPENED, LDN_STATION_CONNECTED, LDN_ERROR };
enum { LDN_DR_NONE = 0, LDN_DR_BY_USER = 1, LDN_DR_BY_SYSTEM = 2, LDN_DR_DESTROYED_BY_USER = 3, LDN_DR_DESTROYED_BY_SYSTEM = 4, LDN_DR_REJECTED = 5, LDN_DR_SIGNAL_LOST = 6 };
enum { LDN_FILTER_LCID = 1, LDN_FILTER_SESSION = 2, LDN_FILTER_NETWORK_TYPE = 4, LDN_FILTER_SSID = 16, LDN_FILTER_SCENE = 32 };
enum { LDN_POLICY_ACCEPT_ALL, LDN_POLICY_REJECT_ALL, LDN_POLICY_BLACKLIST, LDN_POLICY_WHITELIST };
#define LDN_RESULT(d) (203u | ((uint32_t)(d) << 9))
#define LDN_R_ADVERTISE_TOO_LARGE LDN_RESULT(10)
#define LDN_R_INVALID_NODE_COUNT LDN_RESULT(30)
#define LDN_R_CONNECTION_FAILED LDN_RESULT(31)
#define LDN_R_BAD_STATE LDN_RESULT(32)
#define LDN_R_NO_IP_ADDRESS LDN_RESULT(33)
#define LDN_R_AP_CONNECTION_FAILED LDN_RESULT(65)
#define LDN_R_MAXIMUM_NODE_COUNT LDN_RESULT(67)
#define LDN_R_BAD_INPUT LDN_RESULT(96)

// ---------- the room protocol (Eden's network_version 1) ----------
enum { ROOM_PORT = 24872, ROOM_VERSION = 1, ROOM_MAX = 16, ROOM_CONNECT_MS = 5000 };
enum {
    ID_JOIN_REQUEST = 1, ID_JOIN_SUCCESS, ID_ROOM_INFORMATION, ID_SET_GAME_INFO, ID_PROXY_PACKET, ID_LDN_PACKET, ID_CHAT_MESSAGE, ID_NAME_COLLISION, ID_IP_COLLISION,
    ID_VERSION_MISMATCH, ID_WRONG_PASSWORD, ID_CLOSE_ROOM, ID_ROOM_IS_FULL, ID_STATUS_MESSAGE, ID_HOST_KICKED, ID_HOST_BANNED, ID_JOIN_SUCCESS_AS_MOD = 24
};
enum { STATUS_MEMBER_JOIN = 1, STATUS_MEMBER_LEAVE };
enum { LDNP_SCAN, LDNP_SCAN_RESP, LDNP_CONNECT, LDNP_SYNC_NETWORK, LDNP_DISCONNECT, LDNP_DESTROY_NETWORK };
enum { EDEN_PROTO_UNSPECIFIED = 0, EDEN_PROTO_UDP = 4 };   // Eden's Network::Protocol: its own enum, not IANA's numbers
enum { EDEN_DOMAIN_INET = 1 };

// A big-endian message writer and reader (Eden's Network::Packet: integers in network order, a string or vector as a u32 count then its bytes, an array as its bytes)
typedef struct { uint8_t *p; size_t n, cap; int bad; } ce_w;
typedef struct { const uint8_t *p; size_t n, at; int bad; } ce_r;
void cw_u8(ce_w *w, uint8_t v);
void cw_u16(ce_w *w, uint16_t v);
void cw_u32(ce_w *w, uint32_t v);
void cw_u64(ce_w *w, uint64_t v);
void cw_raw(ce_w *w, const void *d, size_t n);
void cw_str(ce_w *w, const char *s);
void cw_vec(ce_w *w, const void *d, size_t n);
uint8_t cr_u8(ce_r *r);
uint16_t cr_u16(ce_r *r);
uint32_t cr_u32(ce_r *r);
uint64_t cr_u64(ce_r *r);
void cr_raw(ce_r *r, void *d, size_t n);
void cr_str(ce_r *r, char *out, size_t cap);         // truncated to cap - 1, always terminated
const uint8_t *cr_vec(ce_r *r, uint32_t *len);       // points into the message

typedef struct { uint8_t lfam, lip[4]; uint16_t lport; uint8_t rfam, rip[4]; uint16_t rport; uint8_t proto, bcast; const uint8_t *data; uint32_t len; } ce_proxy;
typedef struct { uint8_t type, lip[4], rip[4], bcast; const uint8_t *data; uint32_t len; } ce_ldnp;
int ce_parse_proxy(const uint8_t *m, size_t n, ce_proxy *out);   // m[0] is ID_PROXY_PACKET; 0 on success
int ce_parse_ldn(const uint8_t *m, size_t n, ce_ldnp *out);
// zstd frames for proxy payloads: Eden compresses each one. Ours are stored (raw) blocks, which every zstd decoder reads; theirs are decoded with the host's zstd
size_t ce_zstd_store(uint8_t *out, size_t cap, const void *src, size_t n);   // bytes written, 0 when cap is too small
long ce_zstd_load(uint8_t *out, size_t cap, const void *src, size_t n);      // bytes decoded, -1 on a bad frame or one larger than cap
#define CE_ZSTD_BOUND(n) ((n) + 9 + 3 * ((n) / 131072 + 1))

// ---------- the node ----------
typedef struct ce_msg { struct ce_msg *next; size_t n; uint8_t d[]; } ce_msg;
typedef struct ce_dgram { struct ce_dgram *next; uint8_t ip[4]; uint16_t port; uint32_t len; uint8_t d[]; } ce_dgram;
typedef struct {
    int used, closed, nonblock, broadcast, reuse, bound, connected;
    uint8_t proto;                // Eden's protocol number of the guest's socket(..., protocol)
    uint8_t ip[4]; uint16_t port; // bound (port in host order)
    uint8_t peer_ip[4]; uint16_t peer_port;
    int64_t rcvtimeo_ns;          // 0: wait forever
    ce_dgram *head, *tail; int queued;
} ce_sock;
typedef struct {
    int inited; uint32_t state; int16_t reason;
    ldn_network_info info;        // access point: our network; station: the host's, from its last SyncNetwork
    ldn_node_info self;           // station: our node
    int have_host; uint8_t host_ip[4];
    uint8_t clients[LDN_NODES - 1][4]; int nclients;
    uint8_t station_on[LDN_NODES]; // access point: which of nodes[1..7] is taken
    uint8_t last_conn[LDN_NODES], changes[LDN_NODES];
    ldn_network_info scan[16]; int nscan;
    ldn_mac filter[32]; int nfilter;
    uint8_t want_session[16]; int want; // ConnectPrivate: the session it waits for
} ce_ldn;

enum { ROOM_IDLE, ROOM_CONNECTING, ROOM_JOINED };
struct coop_node {
    coop_hooks h;
    pthread_mutex_t mu;           // everything below but the send queue and the network thread's own state
    int fire;                     // a state event is due: sent once mu is let go (ce_unlock)
    // settings
    int hosting; char server[64]; uint16_t port; char nick[24]; char pass[64]; char room_name[64]; int slots;
    char game_name[128]; uint64_t title_id; char game_version[32];
    // the room, as the network thread last heard it
    int room; uint8_t fake_ip[4]; uint8_t members[ROOM_MAX][4]; int nmembers; char error[80];
    ce_ldn ldn;
    ce_sock socks[COOP_FD_MAX]; uint16_t next_port;
    // to the room: messages the network thread sends
    pthread_mutex_t send_mu; ce_msg *sq_head, *sq_tail; int sq_n;
    pthread_t thread; atomic_int stop;
};

void ce_log(coop_node *n, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void ce_sleep(coop_node *n, int64_t ns);
void ce_lock(coop_node *n);
void ce_unlock(coop_node *n);                                    // fires the state event when one is due
int ce_send(coop_node *n, const ce_w *w);                       // queues a whole message for the room; 0 when not joined (dropped)
int ce_local_ip(coop_node *n, uint8_t ip[4]);                   // the room's fake address; 0 when not joined. Caller holds mu
// From the network thread, with mu held
void ldn_on_packet(coop_node *n, const ce_ldnp *p);
void ldn_on_members(coop_node *n);                              // the member list changed (n->members)
void ldn_on_room_lost(coop_node *n);
void vnet_on_proxy(coop_node *n, const ce_proxy *p);
void vnet_reset(coop_node *n);                                  // at Finalize
// The room server, on the network thread (host mode)
void *srv_create(coop_node *n, uint16_t port);
void srv_service(void *s);
void srv_destroy(void *s);
