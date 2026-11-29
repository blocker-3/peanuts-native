// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Peanuts Native contributors
// The co-op module's interface (dm/host/hle_coop.h wires it to the nn::ldn / nn::socket hooks): local wireless over an Eden-compatible multiplayer room.
// One node per process, made from the environment (coop_env_node). Results of coop_ldn_* are Horizon Result values (0 = success); coop_vnet_* return a value >= 0 or
// -errno with Linux error numbers, as nn::socket reports them (EAGAIN 11, ENETDOWN 100; Eden's numbering). See README.md in this folder.
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef struct coop_node coop_node;
typedef struct { int32_t fd; int16_t events, revents; } coop_pollfd;   // the BSD pollfd; fd -1 is skipped

#define COOP_FD_BASE 0x100   // virtual socket descriptors are COOP_FD_BASE .. COOP_FD_BASE + COOP_FD_MAX - 1
#define COOP_FD_MAX 64
#define COOP_EAGAIN 11
#define COOP_LDN_DEVICE_DISABLED 0x2CCBu   // ldn ResultDisabled (module 203, 22)

typedef struct coop_hooks {
    void *user;
    void (*log)(void *u, const char *line);                    // one line, no newline
    void (*sleep_ns)(void *u, int64_t ns);                     // a wait on a game thread
    void (*on_state)(void *u, int state);                      // the LDN state or its nodes changed: signal the game's state event
    const char *(*build)(void *u);                             // the main module's build ID (hex)
    uint64_t (*mods)(void *u, char *what, size_t n);           // gameplay mods in effect (unused by this module)
    void (*game)(void *u, char *name, size_t n, uint64_t *title_id, char *version, size_t vn);   // what the room shows the others; may be NULL
} coop_hooks;

// DM_COOP = join:<IPv4>[:<port>] | host[:<port>] (port 24872 by default); DM_COOP_NICK, DM_COOP_ROOM (the room's password), DM_COOP_ROOM_NAME, DM_COOP_SLOTS,
// DM_COOP_INTERNET=1 (join addresses outside the private ranges). NULL when DM_COOP is unset, off, or not valid.
coop_node *coop_env_node(const coop_hooks *h);

uint32_t coop_ldn_initialize(coop_node *n);
void coop_ldn_finalize(coop_node *n);
int coop_ldn_state(coop_node *n);
uint32_t coop_ldn_open_ap(coop_node *n);
uint32_t coop_ldn_close_ap(coop_node *n);
uint32_t coop_ldn_create_network(coop_node *n, const void *network_config, const void *security_config, const void *user_config);
uint32_t coop_ldn_create_network_private(coop_node *n, const void *network_config, const void *security_config, const void *security_parameter,
                                         const void *user_config, int address_count, const void *addresses);
uint32_t coop_ldn_destroy_network(coop_node *n);
uint32_t coop_ldn_set_advertise(coop_node *n, const void *data, uint64_t size);
uint32_t coop_ldn_open_station(coop_node *n);
uint32_t coop_ldn_close_station(coop_node *n);
uint32_t coop_ldn_scan(coop_node *n, void *out, int *count, int max, const void *filter, int channel);
uint32_t coop_ldn_connect(coop_node *n, const void *network_info, const void *security_config, const void *user_config, int version, int option);
uint32_t coop_ldn_connect_private(coop_node *n, const void *network_config, const void *security_config, const void *security_parameter,
                                  const void *user_config, int version, int option);
uint32_t coop_ldn_disconnect(coop_node *n);
uint32_t coop_ldn_network_info(coop_node *n, void *out);
uint32_t coop_ldn_ipv4(coop_node *n, uint32_t *address, uint32_t *mask);   // host byte order, as nn::ldn::Ipv4Address / SubnetMask
uint32_t coop_ldn_network_config(coop_node *n, void *out);
uint32_t coop_ldn_security_parameter(coop_node *n, void *out);
int coop_ldn_disconnect_reason(coop_node *n);
uint32_t coop_ldn_set_accept_policy(coop_node *n, int policy);
uint32_t coop_ldn_add_accept_filter(coop_node *n, uint64_t mac);   // the MacAddress argument: its six bytes in memory order
uint32_t coop_ldn_reject(coop_node *n, uint32_t address);

int coop_vnet_is(coop_node *n, int fd);
int64_t coop_vnet_socket(coop_node *n, int domain, int type, int protocol);
int64_t coop_vnet_bind(coop_node *n, int fd, const void *addr, unsigned len);
int64_t coop_vnet_connect(coop_node *n, int fd, const void *addr, unsigned len);
int64_t coop_vnet_close(coop_node *n, int fd);
int64_t coop_vnet_setsockopt(coop_node *n, int fd, int level, int option, const void *value, unsigned len);
int64_t coop_vnet_getsockopt(coop_node *n, int fd, int level, int option, void *value, unsigned *len);
int64_t coop_vnet_getsockname(coop_node *n, int fd, void *addr, unsigned *len);
int64_t coop_vnet_getpeername(coop_node *n, int fd, void *addr, unsigned *len);
int64_t coop_vnet_fcntl(coop_node *n, int fd, int cmd, int arg);
int64_t coop_vnet_ioctl(coop_node *n, int fd, uint32_t request, void *data);
int64_t coop_vnet_sendto(coop_node *n, int fd, const void *buf, size_t len, int flags, const void *addr, unsigned alen);
int64_t coop_vnet_recvfrom(coop_node *n, int fd, void *buf, size_t len, int flags, void *addr, unsigned *alen);
int coop_vnet_poll(coop_node *n, coop_pollfd *p, uint64_t count, int ms);
