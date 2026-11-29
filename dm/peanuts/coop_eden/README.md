# Co-op over an Eden-compatible room

Local wireless for games that use `nn::ldn` and BSD datagram sockets: the phone joins an [Eden](https://git.eden-emu.dev/eden-emu/eden) multiplayer room, or hosts
one, and the game's LDN scans, sessions and UDP datagrams travel through it. It is a C port of Eden's room (`room.cpp`, `room_member.cpp`), its LDN emulation
(`lan_discovery.cpp`) and its virtual sockets (`socket_proxy.cpp`), speaking Eden's room protocol (network version 1, ENet, default UDP port 24872), so that a phone
and an Eden on a PC can be in one room. Licence: GPL-3.0-or-later, see [LICENSE.md](LICENSE.md). The host side is `dm/host/hle_coop.c`, `hle_offline.c` and
`hle_net.c`; the reference entry is [Opt-in LDN sessions and virtual UDP sockets](../../../docs/reference/services.md#opt-in-ldn-sessions-and-virtual-udp-sockets).

**Status (open): not yet tested against a real Eden PC room, nor on a phone.** The module builds into the Android host, and its checks run the module against itself
(the host's own room and a joining node over loopback; see Tests). The protocol was ported from Eden's source, not checked against Eden's traffic. Read every
interoperability statement here as expected, not seen.

## Off by default

Nothing happens unless `DM_COOP` is set to a valid value. Unset, empty, `off` or `0` creates no node, no network thread and no log line: `nn::ldn` and `nn::socket`
answer as they did before, and parental-control communication stays refused. The settings are read once per process; restart the game to change them.

## Settings

| Variable | Meaning |
|---|---|
| `DM_COOP=join:<IPv4\|localhost>[:<port>]` | join the room at that address (port 24872 by default). An address outside the private ranges (10/8, 172.16/12, 192.168/16, 169.254/16, 127/8) needs `DM_COOP_INTERNET=1` |
| `DM_COOP=host[:<port>]` | open a room on that UDP port and join it over loopback; other players join this phone |
| `DM_COOP_INTERNET=1` | allow a joining address outside the private ranges (the internet, or a VPN such as Tailscale) |
| `DM_COOP_NICK` | the nickname in the room: 4 to 20 of `A-Z a-z 0-9` space `.` `_` `-`; another value is replaced by a made-up `Peanuts-xxxx` |
| `DM_COOP_ROOM` | the room's password (the same on the room and the joiners), empty for none |
| `DM_COOP_ROOM_NAME` | the name a hosted room shows (default `<nick>'s room`) |
| `DM_COOP_SLOTS` | the member limit of a hosted room, 2 to 16 (default 16) |

A refused or lost connection is tried again every few seconds for the life of the process; the log says why it was refused (wrong password, room full, nickname taken,
another protocol version). What the room shows the others for the game is the profile's name and title ID.

## What is supported

- **Sockets:** UDP datagram sockets only (`socket`, `bind`, `connect`, `sendto` / `recvfrom`, `send` / `recv`, `poll` / `select`, the usual options, non-blocking mode,
  receive timeouts). Descriptors are the virtual range from `0x100`; they mix with the host's eventfds in one `Poll` or `Select`. TCP sockets stay offline (`ENETDOWN`).
  A send is a proxy packet to the room; every socket bound to the destination port with the same protocol receives a packet that arrives.
  Error numbers are Linux's, as `nn::socket` reports them (`EAGAIN` 11, `ENETDOWN` 100), and so is `fcntl`'s `O_NONBLOCK` (`0x800`); option names, levels and `MSG_` flags are FreeBSD's.
- **LDN:** `Scan` / `ScanPrivate`, `Connect` / `ConnectPrivate`, `CreateNetwork` / `CreateNetworkPrivate`, `DestroyNetwork`, `SetAdvertiseData`, `Disconnect`, the network,
  address, configuration, security parameter and disconnect reason queries, the station accept policy and filter, and `Reject`.
- **LDN:** a created network reports the type Ldn (2), which a scan filtered on the type needs; `GetIpv4Address` answers the room address and a /24.
- **Nodes:** a member's address is the fake 192.168.x.y the room hands out; its MAC is derived from it.

## Differences from Eden

Where Eden stubs a call or a console behaves differently, `coop_ldn.c` and `coop_vnet.c` follow the console (their header comments have the detail):

- `Connect` waits (up to 3 s) for the host's network information and then returns connected, as on a console.
- `CreateNetworkPrivate` and `ConnectPrivate` (a session known in advance), the accept policy and filter, and `Reject` are implemented.
- A station that leaves the room is dropped from the network.
- Datagram sockets follow BSD: an unbound socket is bound to a free port on its first send, `connect` sets the default destination and filters what is received, a datagram
  longer than the buffer is cut, timeouts and non-blocking reads report `EAGAIN`.
- Proxy payloads are written as zstd frames of stored blocks, which every decoder reads, not compressed; frames from Eden are decoded with the tree's zstd decoder.
- The module's own room (host mode) relays chat and the LDN and proxy packets, and has no moderation, ban list or public-lobby announcement. It logs a `[RED]` line
  when a member sends game data to its own address: that member's game takes its subnet to be one address (Eden with Network Interface set to a VPN adapter
  such as Tailscale, whose mask is /32), so its broadcasts reach nobody and the session stalls ([services](../../../docs/reference/services.md#a-room-member-that-sends-its-broadcasts-to-itself)).

## Host mode

`DM_COOP=host` runs a room on the phone's network thread and joins it over loopback. Others join it by the phone's address (an Eden on a PC by its direct connection,
another phone with `join:`); over the internet the port must be reachable, and a VPN is simpler than a forwarded port.

## Security

There is no encryption: room traffic and game datagrams go over UDP in the clear, and the only protection is the room's password, which is sent to the room in the join
request. Do not use a password you use elsewhere. The module's log lines (and so a shared log) can contain addresses, nicknames and the room name; remove them before
sharing a log. `DM_COOP_INTERNET` is off by default so that a typo cannot send a join request to an address outside the local network.

## The launcher

The Android launcher's Game settings › Multiplayer (`LinkPlay.java`, `LinkPlayConfig.java`, for profiles whose `game.tsv` has `link_play 1`) offers Off, **Join a
room** (IPv4 or `localhost`, optional port, Internet / Tailscale) and **Host a room** (optional port; the dialog lists the phone's IPv4 addresses for the others),
each with a nickname (Eden's rule) and the room's password (at most 63 bytes). It writes `DM_COOP`, `DM_COOP_INTERNET`, `DM_COOP_ROOM` and `DM_COOP_NICK`; an
invalid choice writes `DM_COOP=off`. The room name and slots have no setting (their defaults: "<nickname>'s room", 16). The game's typed environment lines still win.
Addresses saved by earlier builds lose the old module's port (47600). Checked by `LinkPlayJvmTest` (`dm/tools/tests/test_android_linkplay.py`); the dialog has not been used on a phone yet (open).

## Tests

- `make -C dm/host/tests GAME=<id> net-coop` builds the host's `t_net_coop` with this module and ENet and runs its cases (unset and off keep the offline answers; a node hosts
  and joins over loopback).
- `dm/peanuts/coop_eden/tests/`: `t_coop_eden.c` (the module's own checks) and `build_android.sh` (builds the module for Android).

None of these runs against Eden. The check that is missing is a phone and an Eden PC room playing a game that uses `nn::ldn` (open).
