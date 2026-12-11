// LAN sockets (DM_LAN, hle_lan.h): what hle_net.c serves and hle_offline.c calls
#ifndef HLE_LAN_API_H
#define HLE_LAN_API_H
#include <stdint.h>
int dm_lan_on(void);                         // DM_LAN is set (not empty, not 0)
int dm_lan_fd(int fd);                       // a descriptor of a LAN socket
int dm_lan_ip_config(uint32_t *ip, uint32_t *mask, uint32_t *gw);   // the phone's IPv4 network (in_addr values); 0 when there is none
void dm_lan_refuse_name(void);               // logs a refused name lookup
int dm_lan_socket(int family, int type, int proto);
int dm_lan_close(int fd);
int dm_lan_bind(int fd, const void *a, unsigned al);
int dm_lan_connect(int fd, const void *a, unsigned al);
int dm_lan_listen(int fd, int n);
int dm_lan_accept(int fd, void *a, unsigned *al);
int dm_lan_shutdown(int fd, int how);
int dm_lan_sockname(int fd, void *a, unsigned *al, int peer);
long dm_lan_sendto(int fd, const void *b, unsigned long n, int flags, const void *a, unsigned al);
long dm_lan_recvfrom(int fd, void *b, unsigned long n, int flags, void *a, unsigned *al);
int dm_lan_fcntl(int fd, int cmd, long arg);
int dm_lan_ioctl(int fd, uint32_t req, void *data);
int dm_lan_setsockopt(int fd, int level, int name, const void *v, unsigned n);
int dm_lan_getsockopt(int fd, int level, int name, void *v, unsigned *n);
int dm_lan_poll(void *fds, uint64_t n, int ms);
int dm_lan_getaddrinfo(const char *host, const char *serv, const void *hints, void **res);   // numeric IPv4 only; 0 or an EAI_ code
void dm_lan_freeaddrinfo(void *ai);
int dm_lan_getnameinfo(const void *sa, unsigned sl, char *host, unsigned hl, char *serv, unsigned sv);
int dm_lan_listening(void);                 // the port the game has bound as a server (not 0 = a LAN game is listening), else 0
void dm_lan_join_watch(uint32_t ip_be);        // a Join to this address (in_addr) starts: forget any answer so far
int dm_lan_join_heard(void);                 // a datagram has come from that address since
#endif
