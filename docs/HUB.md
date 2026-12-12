# Co-op hub (specification)

Status: **M0 design**, nothing of it is built yet. This document is the contract between the parallel milestones
(server, client net layer, room, game mode); a change to a layout or rule here comes first, the code follows. The
user's decisions of 2026-12-12 are binding and quoted where they apply ("D1".."D10", see the end). Related:
[COOP.md](COOP.md) (the 2-player co-op this brokers, its security model), [SERVER.md](SERVER.md) (the rendezvous
server the sessions keep using), [ACTORS.md](ACTORS.md) (models, display actors), [modding/ROOM_FORMAT.md](modding/ROOM_FORMAT.md)
and [modding/BUILDING_ROOMS.md](modding/BUILDING_ROOMS.md) (rooms and budgets), [MENUS.md](MENUS.md).

## 1. Overview

The hub is a public 3D lobby: a recreation of the Raccoon Police Department's main hall where up to 32 players per
**hall instance** walk around and see each other. A PC in the hall creates and finds games; a second object picks the
player's look. Instead of passing room codes around, a player **asks to join** a listed game or **invites** another
player; on acceptance the two games hand the room code (and password) to each other and join through the existing
rendezvous flow. The game session itself is the unchanged 2-player co-op.

```
 game A --- UDP 48400 ---\                 /--- UDP 48400 --- game B     presence, list, requests, invites, sealed handoff
                          recvx-hub (eu./us.)
 game A --- UDP 7141 ----\                 /--- UDP 7141 ---- game B     after acceptance: the normal rendezvous (SERVER.md)
                          recvx-server (eu./us.)
 game A <=================== co-op protocol 63, direct or relayed ===================> game B
```

**Goals**

* Many players in one room with acceptable cost: pose-only ghosts, interest management, a per-model cache.
* No typing of codes: join requests, invites, public listing of games without password and without invite (D2).
* Identity by a key, not by name: `Name#XXXX`, mute and hide per ID locally, ban and hide per ID on the server (D7).
* A hub crash or attack never touches a running game: separate process, separate port (D8), sessions on the
  rendezvous server as today.

**Non-goals**

* No chat of any kind, no free text besides the player name (D4). Emotes and "calls" come later; their message types and
  pose fields are reserved now (section 3.9).
* No game play in the hub: no enemies, items, saves, damage, doors out (section 5.2).
* No change to co-op protocol 63, rendezvous protocol 3 or the server's handover state. More than 2 players per game
  is not part of this.
* No friends lists, no persistent accounts, no server-side profiles. The hub stores nothing about a player but bans.

**Relation to the existing co-op.** The old MULTIPLAYER menu (HOST GAME, JOIN GAME, Co-op Settings) and its lobby stay
as they are, with one new row in the host's lobby: **Listing: Private / Public**, Private by default (D2; section 5.9).
Menu Style Legacy gets nothing new: no hub, no listing. The hub contacts nothing until the player enters it or makes a
game Public; Direct never contacts it.

## 2. The `recvx-hub` server

### 2.1 Process and deployment

* A separate binary `recvx-hub` in `pc/hub/` (core `hub_server.c/.h`, `main.c`, `config.c`, `client.c` for the test
  and operator client `recvx-hub-client`), built like `pc/server` (standalone `cmake -S pc/hub`, static by default,
  Linux only, Monocypher fetched by the same pin). The wire code it shares with the game is `pc/src/net/hub_proto.c/.h`
  (pure functions, no sockets, as `rdv_proto.c`). Like `recvx-server` the core has no clock and no sockets of its own:
  `main.c` feeds datagrams and the time, the tests do the same.
* Deployment as `recvx-server`: release archive `recvx-hub-<version>-linux-x86_64.tar.gz` (binary, client, example
  config, `recvx-hub.service` user unit with the same hardening, `MemoryMax=128M`), and a Dockerfile (static musl,
  user 65534). The server manager (`/work/Projekte/recvx-server-manager/`) gets a second service kind "hub" per server
  (install, config page, status polling, alerts, auto-update with canary); the Portainer tar is rebuilt after that
  change (`sh make-portainer-upload.sh`). The bootstrap snippet opens UDP 48400 in ufw and reserves the port
  (below).
* **Same hosts** as the co-op servers (D8): `eu.cvxenhanced.de` and `us.cvxenhanced.de`. The game picks the hub by its
  **Co-op Server** setting: EU or US use that host's hub, Custom the custom host on port 48400, None means no hub
  ("Choose a co-op server first."; tests: `RECVX_HUB=host:port`). No new server setting: a game listed on the EU hub is hosted on the EU rendezvous, so lister and joiner always meet on one server.

### 2.2 Port: UDP 48400

| Port | Use | Conflict check |
|---|---|---|
| 7140 | co-op game (`COOP_DEFAULT_PORT`, hosts) | taken |
| 7141 | `recvx-server` (`RDV_DEFAULT_PORT`) | taken |
| 7100, 7200, 7400 | (other ports ending in 00 near ours) | 7100 X font server, 7400 RTPS/DDS discovery (ROS 2, robotics on LANs): avoid; 7200 is IANA-registered too |
| 8080, 8410, 8844 | server manager (LAN only) | not on the VPS |
| **48400** | **`recvx-hub`** (`HUB_DEFAULT_PORT`) | not IANA-assigned; below the Windows/IANA ephemeral range (49152+), so a player's own outgoing sockets never sit on it; well apart from 7140/7141, so a "forward 7140-7141" rule never covers it by accident |

48400 lies inside Linux's default ephemeral range (32768-60999): on the VPS an outgoing socket (a resolver query) could
hold it at the moment the hub starts. The bootstrap snippet therefore adds `net.ipv4.ip_local_reserved_ports = 48400`
(sysctl.d), and `main.c` retries a failed bind for 10 s before giving up (systemd's `Restart=always` covers the rest).
The game itself never binds 48400: it talks to the hub from an ephemeral port. The hub port is IPv4 only, as 7141.

### 2.3 Configuration

Same rules as `recvx-server` ([SERVER.md](SERVER.md#configuration)): built-in defaults < `/etc/recvx-hub.conf` or
`--config` < `RECVX_HUB_PORT` < flags; `key = value`, unknown key a warning, bad value an error (exit 2); SIGHUP
reloads everything but `port`, `listen`, `key_file`, `max_players` (these need a restart); `recvx-hub.conf.example` lists every key at its
default and a ctest checks it equals the defaults.

| key | default | range | meaning |
|---|---|---|---|
| `port` | 48400 | 1-65535 | UDP port |
| `listen` | 0.0.0.0 | up to 8 IPv4 | one socket each, as `recvx-server` |
| `key_file` | `key` next to the config | path | the server's static X25519 secret(s): 1 or 2 lines of 64 hex (index 0 and 1, section 3.3). Mode 0600 required, else refused. Missing: generated at first start (index 0) and its public key logged once |
| `ban_file` | `bans` next to the config | path | the persistent bans and hides (section 3.10); written by atomic rename; the only file the hub writes |
| `region` | 0 | 0-255 | sent in WELCOME and list entries (0 unknown, 1 EU, 2 US); for later region choice |
| `max_players` | 2048 | 1-65535 | sessions at once (~2 KB each). Restart to change |
| `halls` | 8 | 1-256 | the most hall instances this server hosts at once (D9): at most `halls` x `players_per_hall` players in halls (8 x 32 = 256 by default). Reload: a raise applies at once; a lower value closes the surplus halls to newcomers, and each closes when its last player left |
| `players_per_hall` | 32 | 2-32 | players per hall (D3). Reload: applies to entries from then on (nobody is moved out) |
| `hall_fill` | 24 | 1-32 | automatic placement (2.4): the fullest open hall below this; when all are at or above it, a new hall opens (if `halls` allows), else the emptiest hall with a free place. Clamped to `players_per_hall` |
| `switches_per_min` | 4 | 1-60 | hall switches (2.4) per session and minute |
| `switch_cooldown` | 10 | 0-600 s | time after an entry or switch before the next switch |
| `ghosts_k` | 16 | 1-32 | poses per POSES datagram: the nearest K of the hall |
| `pose_hz` | 15 | 5-30 | the rate the client sends POSE at (told in WELCOME); more than 1.5x is dropped |
| `poses_hz` | 15 | 5-30 | POSES per second to each client in a hall |
| `sessions_per_ip` | 4 | 1-1000 | hub sessions one IPv4 address may hold |
| `hello_per_sec` | 10 | 1-1000 | pre-session datagrams (HELLO, AUTH) per address, bursts of 2 s |
| `hello_total_per_sec` | 2000 | 1-1000000 | the same from all addresses (spoofed floods) |
| `msgs_per_sec` | 40 | 10-1000 | sealed datagrams per session (POSE 15 + keepalive + requests), bursts of 2 s |
| `in_kb_per_sec` | 8 | 1-10000 | per session, KB/s received |
| `out_kb_per_sec` | 24 | 4-10000 | per session, KB/s sent (POSES are trimmed to fit, never queued) |
| `total_out_kb_per_sec` | 25600 | 0-10000000 | all sent traffic; 0 = no limit |
| `list_per_min` | 30 | 1-1000 | LIST_REQ per session |
| `proposals_per_min` | 6 | 1-100 | join requests and invites a player sends per minute |
| `pending_per_target` | 4 | 1-32 | open proposals one player or game can receive at once (more: `BUSY`) |
| `proposal_timeout` | 60 | 10-600 s | unanswered: `TIMEOUT` |
| `handoff_timeout` | 120 | 30-600 s | accepted but no HANDOFF from the hosting side: `TIMEOUT` (the host has to reach the title lobby and get a room code) |
| `decline_cooldown` | 120 | 0-3600 s | after a decline, the same proposer cannot ask the same target again for this long |
| `games_per_ip` | 2 | 1-100 | listed games per address |
| `max_games` | 4096 | 1-65535 | |
| `session_timeout` | 10 | 5-120 s | no authenticated datagram: the session ends (leaves its hall, unlists its game, closes its proposals) |
| `log_level`, `verbose`, `stats_interval` | as `recvx-server` | | same log budget (20 lines/s, bursts of 200), no IP beyond /24 in verbose, no IDs in normal level beyond their first 4 hex |

Memory: ~2 KB per session, ~150 bytes per listed game, ~3 KB per hall; at the defaults under 8 MB. `max_players` counts
every hub session (also hosts of Public games outside the hub); halls cap only the players walking in them.

### 2.4 Halls, limits, budgets

* **Halls** (hall instances, "Hall 1", "Hall 2", ...): at most `halls` open at once, each with up to
  `players_per_hall` players. They open on demand and close 60 s after the last player left; their numbers are reused
  lowest first (1..`halls`).
* **Entering is automatic** (D9): ENTER with hall 0 places the player by `hall_fill`. When every hall is full and
  `halls` are open, ENTER gets `FAIL HALLS_FULL` with the hub's capacity in `ref`: the game shows "All halls are full
  (256 players). Trying again..." and repeats ENTER every 30 s (with up to 5 s of random spread, so a full hub is not
  hit in waves) until it gets in or the player cancels (back to MULTIPLAYER). The hub session stays up meanwhile: the
  player can still answer invites, and a Public game stays listed.
* **Switching**: a player in a hall may move to another (HALLS list, ENTER with that hall's number, or 0xFFFF for a
  new, empty hall). The target must be open and have a free place (else `FAIL HALL_FULL`, the player stays where it is;
  a new hall only while fewer than `halls` are open, else `HALLS_FULL`); at most `switches_per_min`, and not within
  `switch_cooldown` s of the last entry or switch (`FAIL RATE`, `ref` = seconds to wait). A switch leaves the old
  roster, enters the new one and puts the player on a spawn point (the speed check restarts there).
* **Interest management**: every `1/poses_hz` s each member gets one POSES datagram with the `ghosts_k` nearest other
  members of its hall by distance from its last accepted pose (ties by slot), each with its newest accepted pose.
  The full roster (names, models; no positions) of the hall goes to everyone as ROSTER changes. A member farther away
  than the K nearest is in the roster but not drawn.
* **Budgets** are token buckets refilled per second with a 2 s burst, keyed per address (pre-session) and per session;
  over a budget a datagram is dropped and counted (`drops{reason}`), never answered. Out-budget: POSES are cut to the
  nearest entries that fit; reliable messages wait.
* **Two address tables** as `recvx-server`: a pre-cookie table that only rate-limits replies, and the session table
  (verified by cookie and then by the session MAC). Spoofed traffic can neither create sessions nor drain a real
  session's budget.

### 2.5 State on restart

The hub keeps only soft state: sessions, halls, poses, the game list and open proposals live in memory and are
rebuilt by the clients. On a restart every client sees its next sealed datagram answered with `ERROR E_SESSION` (or
nothing) and reconnects by itself within 2 s (the ERROR is not authenticated, so a client takes it only when no sealed
datagram follows for 1.5 s, and silence only after 10 s; new handshake; ENTER again with its hall number, the
automatic choice if that is full (as built: FAIL HALL_FULL to that re-ENTER makes the client send ENTER 0); PUBLISH again;
pending proposals end with `CLOSED` reason `R_SERVER` on the client side). A reconnect whose handshake gets no answer
for 10 s ends as "No reply from the hub server" (the game decides whether to try again). Running co-op games are not affected at
all. No `--take-over` in v1: a restart costs a reconnect blip of a few seconds (later possible as in `recvx-server`).
On disk only the `key_file` and `ban_file`.

### 2.6 Metrics, status, operator

* Summary line every `stats_interval` and STATUS / status-json over localhost exactly as `recvx-server` (message type
  6, answered only to 127.0.0.1; `recvx-hub-client 127.0.0.1 status|status-json`). Metrics `recvxhub_*`: sessions,
  `halls_open`, `halls_max` (the config), `hall_capacity` (`players_per_hall`), `hall_players{hall="N"}` and
  `hall_pose_bytes_per_second{hall="N"}` per open hall, `players_in_halls`, `halls_full_total` (ENTERs refused with
  HALLS_FULL), `hall_switches_total{result="ok|full|rate"}`, listed games, proposals by result, handoffs, POSES bytes/s,
  `drops_total{reason}` (`hello_rate`, `msg_rate`, `in_bw`, `out_bw`, `total_bw`, `invalid`, `auth`, `replay`,
  `cookie`, `banned`, `busy`, `pose_bounds`, `pose_speed`, `reserved`), CPU, RSS. Never IDs, names, addresses, keys.
* status-json adds `"halls_max":8,"hall_capacity":32,"hall_list":[{"hall":1,"players":32,"full":true,"closing":false,
  "age_s":5400,"pose_bps":61000},...]` (the open halls, by number) and `"waiting_full":3` (sessions repeating ENTER
  because every hall is full). The summary line: `halls 3/8 (32+30+4 of 32)`.
* Operator commands (type 7 OPER, localhost only, as STATUS; `recvx-hub-client 127.0.0.1 oper "..."`): `ban ID HOURS
  [ip]`, `unban ID`, `hide ID HOURS`, `unhide ID`, `kick ID`, `find NAME` (IDs of sessions with that name), `bans`.
  ID is 32 hex (or the first 8 when unique online). Answers are text. The server manager gets these as buttons.
* Health check: a HELLO round trip.

### 2.7 In the server manager (to add in M1a/M5; `/work/Projekte/recvx-server-manager/`, not changed by M0)

The manager knows one service per server today (`recvx-server`: the Edit page's **Game port**, the **Server config**
page built from `rsm/remote.py CONF_KEYS` with key, kind, default, range and "needs a restart", pushed and reloaded over
SSH, status-json polled every minute). The hub becomes a second, optional service of the same server record:

* **Edit page**: **Hub** (on / off, default off for existing servers) and **Hub port (UDP)** (default 48400, 1-65535;
  a change needs a restart, as Game port). The bootstrap snippet then also opens the hub port in ufw and writes
  `net.ipv4.ip_local_reserved_ports` for it.
* **Hub config page** (beside Server config), from a `HUB_CONF_KEYS` table in the same form as `CONF_KEYS`, validated
  as the hub validates. The first rows, the ones an operator sizes a server with: **Halls per server** (`halls`, 8,
  1-256), **Players per hall** (`players_per_hall`, 32, 2-32), **Hall fill** (`hall_fill`), with the line "Up to
  halls x players players in halls (now 256)". Then `max_players` (restart), `listen` (restart), the rate limits and
  timeouts of 2.3, `log_level`, `stats_interval`. Push + reload (SIGHUP; `halls` and `players_per_hall` apply without a
  restart, 2.3), push + restart when idle, push + restart now, save only.
* **Install/update**: archive `recvx-hub-<v>-linux-x86_64.tar.gz` from the same releases (checksum, optional
  signature), layout `~/recvx-hub/versions/<v>`, `current`, `recvx-hub.conf`, `key` (generated on the server at first
  start, never downloaded by the manager; its public key read from the log and shown, for pinning in the game),
  `bans`; unit `recvx-hub.service`. No handover: an update restarts the hub (clients reconnect, 2.5), inside the
  maintenance window, canary rules as for `recvx-server`.
* **Dashboard and server page**: hub players, halls open / `halls`, a per-hall table (players / capacity, full) and
  charts of players in halls and `halls_full_total` from status-json; an alert when `waiting_full` stays above 0 for
  10 minutes ("hub full: raise Halls per server") besides the usual unreachable / restart alerts.
* **Moderation**: buttons for the OPER commands (ban, unban, hide, unhide, kick, find, bans) on the hub's page, run
  as `recvx-hub-client 127.0.0.1 oper "..."` over SSH with validated arguments.

### 2.8 Later: regions and load balancing

Reserved now, not built: `region` in WELCOME and list entries; REDIRECT (s -> c, section 3.9) to send a client to
another hub host before ENTER; a hub that is full answers `E_FULL` and, later, a REDIRECT. A load-balanced rendezvous is
possible because the handoff carries only the room code: a future HANDOFF kind can carry the rendezvous host as well.

## 3. Hub wire protocol

### 3.1 Conventions

* `HUB_MAGIC` `"CVXH"` (u32 0x48585643 LE), `HUB_VERSION` **1**, `HUB_DEFAULT_PORT` 48400, `HUB_DGRAM_MAX` 1200 (as
  `RDV_DGRAM_MAX`: never fragmented on a 1280-byte MTU).
* Every integer little-endian, every struct packed by hand byte by byte (`hub_proto.c` `put_u16` / `get_u16` ...), so
  i686, x86_64, arm64, Win32/Win64 and Android agree; no struct is copied raw, no pointer or `size_t` on the wire. The
  tables give offsets; `hub_proto.h` defines `HUB_*_LEN` constants with `_Static_assert`s on their sum.
* **Sizes are exact per type** (or header + n x entry with n in range and the size exactly that); anything else is
  dropped as `invalid` before any other work. Reserved and pad bytes are sent as zero; receivers ignore them (never
  refuse), so a later version can use them inside the same `HUB_VERSION`.
* Strings: fixed-size, NUL-padded, the last byte always 0. **Names**: 1..15 bytes of `A-Z a-z 0-9 space - _ . ! ? ' ( ) +`
  (the co-op name's characters, `config.c default_name`), no leading or trailing space, no two spaces in a row. **Build**:
  1..11 bytes of `0-9 a-z A-Z . - +`. **Model keys**: section 3.6.
* Header (8 bytes) of every datagram:

| Off | Size | Field |
|---|---|---|
| 0 | 4 | magic `"CVXH"` |
| 4 | 2 | version (1) |
| 6 | 1 | type |
| 7 | 1 | flags (0; reserved) |

### 3.2 Message types

| Type | Name | Dir | Body bytes | Frame | Reliable |
|---|---|---|---|---|---|
| 1 | HELLO | c->s | 120 (zero) | clear, 128 total | |
| 2 | CHALLENGE | s->c | 88 | clear, 96 | |
| 3 | AUTH | c->s | see 3.3 | 308 | |
| 4 | WELCOME | s->c | 36 | sealed | |
| 5 | ERROR | s->c | 16 | clear, 24 | |
| 6 | STATUS | localhost | text | clear | |
| 7 | OPER | localhost | text <= 200 | clear | |
| 16 | KEEPALIVE | both | 8 | sealed | |
| 17 | BYE | both | 8 | sealed | |
| 18 | FAIL | s->c | 8 | sealed | |
| 19 | NOTICE | s->c | 8 | sealed | R |
| 20 | ENTER | c->s | 52 | sealed | R |
| 21 | INSTANCE | s->c | 8 | sealed | R |
| 22 | LEAVE | c->s | 4 | sealed | R |
| 23 | MODEL | c->s | 48 | sealed | R |
| 24 | ROSTER | s->c | 4 + n x 88, n 1..12 | sealed | R |
| 25 | POSE | c->s | 20 | sealed | |
| 26 | POSES | s->c | 8 + n x 18, n 0..32 | sealed | |
| 27 | HALLS_REQ | c->s | 4 | sealed | |
| 28 | HALLS | s->c | 8 + n x 4, n 0..256 | sealed | |
| 29 | PUBLISH | c->s | 44 | sealed | R |
| 30 | UNPUBLISH | c->s | 4 | sealed | R |
| 31 | PUBLISHED | s->c | 8 | sealed | R |
| 32 | LIST_REQ | c->s | 8 | sealed | |
| 33 | LIST | s->c | 12 + n x 88, n 0..12 | sealed | |
| 34 | PROPOSE | c->s | 28 | sealed | R |
| 35 | PROPOSAL_IN | s->c | 192 | sealed | R |
| 36 | REPLY | c->s | 8 | sealed | R |
| 37 | RESULT | s->c | 156 | sealed | R |
| 38 | CANCEL | c->s | 8 | sealed | R |
| 39 | CLOSED | s->c | 8 | sealed | R |
| 40 | HANDOFF | c->s | 128 | sealed | R |
| 41 | HANDOFF_IN | s->c | 128 | sealed | R |
| 48-51 | EMOTE, EMOTE_IN, CALL, CALL_IN | | reserved (3.9) | sealed | |
| 56 | REDIRECT | s->c | reserved (3.9) | sealed | |

Types 8-15, 42-47, 52-55, 57-63 are reserved. A type the receiver does not know is dropped and counted, never answered
(so a newer client and an older server, or the reverse, coexist inside one `HUB_VERSION`).

### 3.3 Handshake

Keys: the server has a **static X25519 key** (`key_file`; index 0, optionally index 1 for rotation) and draws a fresh
**ephemeral X25519 key every minute** (kept for the current and previous minute). The game pins the official hubs'
static public keys (`HUB_EU_PK[2]`, `HUB_US_PK[2]` in `hub_proto.h`: current and next, so a rotation needs no
simultaneous game update); a Custom hub's key is taken as offered (no pinning: weaker, documented). The client draws a
fresh ephemeral X25519 key per hub session. Crypto is Monocypher 4.0.2 as linked today: `crypto_x25519`,
`crypto_blake2b(_keyed)`, `crypto_aead_lock/unlock` (XChaCha20-Poly1305), and for identity `crypto_eddsa_*` (section 3.4).

1. **HELLO** (c -> s, 128 bytes): header, `client_nonce` u32 at 8, zeros to 128. Padded so no reply to an unverified
   address is larger than its request (amplification <= 1).
2. **CHALLENGE** (s -> c, 96 bytes: still smaller than the 128-byte HELLO, so amplification stays <= 1), or ERROR (24 bytes):

| Off | Size | Field |
|---|---|---|
| 8 | 4 | `client_nonce` (echo) |
| 12 | 16 | `cookie` = BLAKE2b-128 keyed with a per-run secret over the address, port and minute; valid this and the previous minute |
| 28 | 32 | server ephemeral public key of this minute |
| 60 | 1 | static key index (0 or 1) |
| 61 | 3 | zero |
| 64 | 32 | the server's static public key of that index (the client needs it for `es` and K). The game compares it with its pinned key for that index when one is pinned (non-zero) and aborts on a mismatch; a Custom (unpinned) hub's key is taken as offered (trust on first use) |

3. Both derive, with `es = X25519(c_eph, s_static)` and `ee = X25519(c_eph, s_eph)` (a zero result: abort),
   `K = BLAKE2b-512("recvx hub v1" | es | ee | c_eph_pk | s_eph_pk | s_static_pk | cookie)`: `k_cs` = K[0..32),
   `k_sc` = K[32..64). The server finds `s_eph` from which minute's cookie matched.
4. **AUTH** (c -> s, 308 bytes); AD = bytes 0..63, body sealed with `k_cs`, nonce counter 0, direction 0:

| Off | Size | Field |
|---|---|---|
| 8 | 16 | `cookie` |
| 24 | 32 | client ephemeral public key |
| 56 | 4 | `client_nonce` |
| 60 | 4 | zero |
| 64 | 228 | sealed body (below) |
| 292 | 16 | Poly1305 tag |

AUTH body (plaintext, 228 bytes):

| Off | Size | Field |
|---|---|---|
| 0 | 32 | identity public key (EdDSA) |
| 32 | 32 | handoff public key (X25519, fresh per hub session) |
| 64 | 64 | card signature: EdDSA over `"recvx hub card v1"` \| handoff public key |
| 128 | 16 | name |
| 144 | 2 | `COOP_VERSION` of the build |
| 146 | 1 | `RDV_VERSION` |
| 147 | 1 | `plat` (as `PoseExt.plat`: OS low 4 bits, CPU high 4) |
| 148 | 1 | `caps` (`COOP_CAP_*`: BioRand generation) |
| 149 | 1 | flags (0) |
| 150 | 2 | zero |
| 152 | 12 | build ("0.9.3") |
| 164 | 64 | hello signature: EdDSA over `"recvx hub hello v1"` \| cookie \| client eph pk \| server eph pk \| server static pk \| body bytes 0..163 |

The server checks, in this order: cookie, AEAD, ban list (by ID), both signatures, name, enumerations, the
`sessions_per_ip` cap. It keys the session by the client's ephemeral key: a repeated AUTH (lost WELCOME) gets the same
WELCOME again; nothing else changes.

5. **WELCOME** (s -> c, sealed with `k_sc`, counter 0, 84 bytes in all) carries the session id (`sid`, random u32,
   never 0) in the frame and this body (36 bytes):

| Off | Size | Field |
|---|---|---|
| 0 | 16 | your player ID (the client checks it equals its own) |
| 16 | 12 | server build |
| 28 | 1 | region |
| 29 | 1 | `pose_hz` |
| 30 | 1 | `poses_hz` |
| 31 | 1 | `ghosts_k` |
| 32 | 1 | `players_per_hall` |
| 33 | 1 | flags: 1 `WF_RESTRICTED` (globally hidden: section 3.10) |
| 34 | 2 | zero |

Requests are retried every 500 ms for up to 10 s (as the rendezvous client); then "No reply from the hub server".

**ERROR** (s -> c, clear, 24 bytes; this layout is frozen across all `HUB_VERSION`s so an old or new client can read
it): `code` u16 at 8, the server's `HUB_VERSION` u16 at 10, `detail` u32 at 12 (seconds left of a ban, the limit
hit), `client_nonce` u32 at 16 (echo; 0 when answering AUTH), zero u32 at 20. Sent at most once a second per address,
and only in answer to a datagram at least as large.

### 3.4 Identity

* Each installation has one long-term **identity key**: 32 random bytes in `recvx.ini` as `hub_identity = <64 hex>`
  (drawn from the OS's randomness on the first hub contact, written at once, never sent, wiped from memory after
  deriving). Separate from `coop_player_id` / `coop_player_key`, which keep their jobs (saved partner inventories,
  rejoin tags) and are never sent to the hub.
* Signatures are Monocypher's `crypto_eddsa_*`: EdDSA on edwards25519 with **BLAKE2b-512** (Monocypher's default; not
  RFC 8032 Ed25519 with SHA-512, whose file `monocypher-ed25519.c` is not linked and need not be). Only our own code
  verifies them, so interoperability does not matter; one fewer source file and hash.
* **Player ID** = the first 16 bytes of `BLAKE2b-256("recvx hub id v1" | identity public key)`. Everything that
  remembers a player (local mute and hide, server ban and hide) uses the whole ID.
* **Display**: `Name#XXXX`, XXXX = the ID's first 20 bits as 4 characters of `RDV_CODE_CHARS`. The suffix only tells
  apart two players of one name; it is **not** a proof of identity (a key with a chosen suffix takes about 2^20 tries,
  seconds). A player that was muted or hidden stays so by full ID whatever it is called; the UI shows a marker on
  players the local list knows (muted, hidden).
* **Card**: what one player's game needs to send the other a secret: `HubCard` (144 bytes): ID 16 at 0, identity
  public key 32 at 16, handoff public key 32 at 48, card signature 64 at 80. A receiver checks the ID is the hash of the
  key and the signature is valid (once per card, cached), whatever the hub says.
* Losing `recvx.ini` gives a new ID (a fresh start for bans too: section 4).

### 3.5 Sealed frames and reliability

Every datagram after the handshake (types 16 and up, WELCOME too) is a sealed frame:

| Off | Size | Field |
|---|---|---|
| 0 | 8 | header |
| 8 | 4 | `sid` |
| 12 | 8 | counter (per direction, from 1; WELCOME 0) |
| 20 | L | ciphertext of the inner message |
| 20+L | 16 | Poly1305 tag |

AD = bytes 0..19; nonce (24 bytes) = counter (8) \| `sid` (4) \| direction (1: 0 c->s, 1 s->c) \| 11 zero bytes; key
`k_cs` or `k_sc`. A 64-entry replay window per direction (as `rdv_replayed`). The server accepts a valid frame from a
new address of the same session (NAT rebinding) and answers there from then on. Overhead 36 bytes.

Inner message: `rseq` u32 at 0 (0 = unreliable; else this direction's reliable sequence, from 1), `ack` u32 at 4
(highest contiguous reliable sequence received from the other side), `ack_bits` u32 at 8 (bit i: `ack + 2 + i`
received), then the body at 12. So a datagram is `48 + body` bytes. Reliable messages are delivered at most once, in
any order (each is complete in itself and keyed by its own ids); at most 32 unacknowledged per direction, resent after
`max(2 x RTT, 150 ms)` (at most 1 s), and 10 s without an acknowledgement ends the session. KEEPALIVE (sent when nothing
else went for 1 s) carries acknowledgements and the round trip: `time` u32 at 0 (sender ms), `echo` u32 at 4 (the last
`time` received).

### 3.6 Presence

**ENTER** (c -> s, 52): `hall` u16 at 0 (0 = automatic, 1..`halls` that hall, 0xFFFF a new hall), flags u16 at 2
(0), `HubModel` at 4. Answer INSTANCE, then ROSTER messages with every member, then POSES; or `FAIL` `HALL_FULL`,
`HALLS_FULL` or `RATE` (2.4). ENTER while in a hall is a **switch** (2.4): on success the client drops its ghosts and
roster and takes the new hall's. A client that sends no POSE for 5 s after INSTANCE stays in the roster but is not in
anyone's POSES. As built (M1a): ENTER with the number of a hall that is not open (<= `halls`) opens that number again
when a new hall may open, so the players of a hall regroup in it after a hub restart (2.5); the server's ROSTER
messages carry the current state of each slot they name (never history), so the newest reliable sequence is always
right (the client rule of 3.11).

**INSTANCE** (s -> c, 8): `hall` u16 at 0, your `slot` u8 at 2 (< `players_per_hall`), `count` u8 at 3, `hall_rev`
u16 at 4 (the hall bounds the server checks against, section 6.4; the client compares with its own and refuses a hub
with another: `HUB_E_HALL`), zero u16 at 6.

**LEAVE** (c -> s, 4): `reason` u16 (0). The session stays (listing, proposals). **MODEL** (c -> s, 48): a `HubModel`.

`HubModel` (48 bytes): `kind` u8 at 0 (0 the default Claire, 1 a player look `num` 1..5 = `CoopState.chr` 1..5 and 6 the
Dreamcast Steve, 2 a catalogue entry, 3 an import), zero u8 at 1, `num` u16 at 2 (kind 2: the catalogue index as a hint;
else as said), `key` char[44] at 4: kinds 2 and 3 the entry's `cast_entry_key` (a catalogue name, an import
`import:<folder>`), else empty. Key characters: `0-9 a-z A-Z : / _ - . ( ) +` and space, 1..43 bytes. A viewer resolves
the key in its own catalogue and imports; not found, not allowed (an import group the viewer hides) or over its budget:
the default Claire (D5, section 5.4).

**ROSTER** (s -> c, 4 + n x 88): `n` u8 at 0 (1..12), 3 zero, then entries:

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `slot` |
| 1 | 1 | `op`: 1 set (new or changed), 2 removed |
| 2 | 1 | flags: 1 `RF_HIDDEN` (server-hidden: shown as "Player"), 2 `RF_HOSTING` (has a listed game), 4 `RF_BUSY` (in a menu) |
| 3 | 1 | `plat` |
| 4 | 2 | `COOP_VERSION` |
| 6 | 2 | zero |
| 8 | 16 | player ID |
| 24 | 16 | name (zeroed with `RF_HIDDEN`) |
| 40 | 48 | `HubModel` |

**POSE** (c -> s, 20): `time` u32 at 0 (client ms), `HubPose` at 4.

`HubPose` (16 bytes): x, y, z i16 at 0, 2, 4 (1/16 unit: +-2048 units, the hall fits with margin), `ay` u16 at 6 (65536 =
360 degrees, as the game), `motion` u16 at 8 (an index into Claire's player motion set, < 512), `frame` u16 at 10 (motion
frame x 16), flags u8 at 12 (1 moving, 2 running, 4 on stairs, 8 in a menu; other bits 0), `emote` u8 at 13 (reserved,
0), `seq` u16 at 14 (the sender's pose counter, wraps).

**POSES** (s -> c, 8 + n x 18): `time` u32 at 0 (server ms), `n` u8 at 4 (0..`ghosts_k`), 3 zero, then entries: `slot`
u8 at 0, `age` u8 at 1 (how long the server held this pose, 4 ms units, 255 = 1 s or more), `HubPose` at 2.

**HALLS_REQ** (c -> s, 4 zero; at most once a second, more are dropped) / **HALLS** (s -> c, 8 + n x 4): `n` u16 at 0
(0..256, the open halls), `halls` u16 at 2 (the most this server opens), `capacity` u8 at 4 (`players_per_hall`), flags
u8 at 5 (1: a new hall can open now), zero u16 at 6, then n x (`hall` u16, `count` u8, flags u8: 1 full, 2 closing:
no newcomers). Sorted by hall number. For the HALLS screen (5.6). At 256 halls: 48 + 8 + 1024 = 1080 bytes.

### 3.7 Public game list

`HubSetup` (24 bytes), the host's game setup, rendered by the viewer in its own language (no free text):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `game_type`: 0 normal, 1 BioRand |
| 1 | 1 | `difficulty`: 0 Normal, 1 Easy, 2 Very Easy |
| 2 | 1 | `start`: 0 new game, 1 from a save |
| 3 | 1 | `changes`: rules differing from the defaults (as the lobby's "Normal, 3 changes") |
| 4 | 4 | `opts`: the session's `Pose.opts` bits (loot, rules of protocol 19..23) |
| 8 | 4 | `opts2`: the session's `Pose.opts2` bits |
| 12 | 1 | extra enemies 0..8 |
| 13 | 1 | randomizer 0 off, 1 Mild, 2 Wild, 3 Custom |
| 14 | 1 | cutscene cast 0 off, 1 on |
| 15 | 1 | zero |
| 16 | 4 | BioRand seed hash (`EV_BRSEED`'s checksum of the seed string; 0 none) |
| 20 | 4 | zero |

**PUBLISH** (c -> s, 44): `COOP_VERSION` u16 at 0, `RDV_VERSION` u8 at 2, `plat` u8 at 3, build char[12] at 4,
`HubSetup` at 16, `used` u8 at 40 (1 or 2), `max` u8 at 41 (2), `state` u8 at 42 (0 lobby, 1 in game), flags u8 at 43
(0). Sent when a Public game opens and again whenever a field changes (at most once a second); `used == max` unlists
it until it changes back. **UNPUBLISH** (c -> s, 4): `reason` u16. **PUBLISHED** (s -> c, 8): `game_id` u32 at 0
(server-assigned, never 0, not reused within an hour), `result` u16 at 4 (0 listed, else an error code), zero u16.

A game is listed only while its host's hub session lives. One game per session.

**LIST_REQ** (c -> s, 8): `req` u32 at 0, `page` u16 at 4, flags u16 at 6 (0). **LIST** (s -> c, 12 + n x 88): `req`
u32 at 0, `page` u16 at 4, `pages` u16 at 6, `total` u16 at 8, `n` u8 at 10, zero u8 at 11, then `HubGame` entries,
newest first. The server lists only games whose `COOP_VERSION` and `RDV_VERSION` equal the requester's (only
compatible games are shown), never the requester's own and never one of a `WF_RESTRICTED` host. The server does not know
the local mute and hide lists: the client leaves those hosts' games out itself.

`HubGame` (88 bytes):

| Off | Size | Field |
|---|---|---|
| 0 | 4 | `game_id` |
| 4 | 16 | host's player ID |
| 20 | 16 | host's name |
| 36 | 2 | `COOP_VERSION` |
| 38 | 1 | `RDV_VERSION` |
| 39 | 1 | `plat` |
| 40 | 12 | build |
| 52 | 24 | `HubSetup` |
| 76 | 1 | `used` |
| 77 | 1 | `max` |
| 78 | 1 | `state` |
| 79 | 1 | flags (0) |
| 80 | 2 | `age` (seconds listed, capped at 65535) |
| 82 | 1 | region |
| 83 | 5 | zero |

### 3.8 Join requests, invites and the handoff

One mechanism, a **proposal**: a join request (kind 1, to a listed game; its host hosts) or an invite (kind 2, to a
player; the inviter hosts). The proposer numbers it with its own `cid`, the hub with `pid` (random u32, never 0); both
sides learn `pid`.

| Msg | Dir | Bytes | Layout |
|---|---|---|---|
| PROPOSE | c->s | 28 | `cid` u32 0, `kind` u8 4, 3 zero, `game_id` u32 8 (kind 1, else 0), player ID 16 at 12 (kind 2, else 0) |
| PROPOSAL_IN | s->target | 192 | `pid` u32 0, `kind` u8 4, `plat` u8 5, flags u8 6 (1: the inviter has a game: `setup` valid), 1 zero, proposer's name 16 at 8, proposer's `HubCard` at 24, `HubSetup` at 168 |
| REPLY | target->s | 8 | `pid` u32 0, `answer` u8 4, 3 zero |
| RESULT | s->proposer | 156 | `cid` u32 0, `pid` u32 4, `answer` u8 8, 3 zero, the target's `HubCard` at 12 (only with ACCEPT, else zero) |
| CANCEL | proposer->s | 8 | `cid` u32 0, 4 zero |
| CLOSED | s->either | 8 | `pid` u32 0 (the proposer: also its `cid`'s RESULT comes first), `reason` u8 4, 3 zero |
| HANDOFF | hosting side->s | 128 | `pid` u32 0, 4 zero, blob 120 at 8 |
| HANDOFF_IN | s->joining side | 128 | `pid` u32 0, 4 zero, blob 120 at 8 |

Answers (`answer`, `reason`): 1 ACCEPT, 2 DECLINE, 3 BUSY, 4 TIMEOUT, 5 CANCELLED, 6 GONE (the other left the hub),
7 FULL, 8 INCOMPATIBLE, 9 RESTRICTED, 10 SERVER (the hub restarted). A REPLY may only be ACCEPT or DECLINE; anything
else is DECLINE.

**Flow, join request** (B asks A's listed game):

1. B: PROPOSE(kind 1, game). Hub: checks rate, cooldown, game listed and not full, versions equal, B not restricted,
   A's `pending_per_target`; sends A a PROPOSAL_IN with B's card. B's UI: "Waiting for Ann#AB12...".
2. A's game shows the prompt (section 5.8); a muted or hidden B is declined at once without a prompt. A: REPLY.
3. Hub: RESULT to B (with A's card on ACCEPT); a DECLINE starts the cooldown. On ACCEPT the hub waits up to
   `handoff_timeout` for A's HANDOFF.
4. A's game (already hosting with a room code: it is in its lobby or game) seals the handoff and sends HANDOFF; the
   hub passes it unchanged as HANDOFF_IN to B. Once B acknowledged it the proposal counts as accepted and A may
   propose again, but it stays open for a re-handoff (below) until `handoff_timeout` after the last handoff, or until
   either side leaves the hub (B does, to join): then CLOSED reason ACCEPT to both (as built, M1a; closing at the
   acknowledgement would leave no `pid` for a re-handoff).
5. B's game opens it, leaves the hub (section 5.7) and joins the room code with the password through the
   normal rendezvous path, exactly as typed into JOIN GAME.

**Flow, invite** (A invites B): PROPOSE(kind 2, B's ID) -> PROPOSAL_IN to B -> REPLY -> RESULT to A. On ACCEPT A's game,
if it does not host yet, goes to Create Game (section 5.7: title lobby, Private) and sends HANDOFF once its room code
exists; B waits in the hub ("Waiting for Ann#AB12's game...") until HANDOFF_IN or the timeout.

**Re-handoff**: if A's room code changes before B joined (the server lost A's room, "Opening a new one"), A sends a
new HANDOFF for the same `pid` within `handoff_timeout`; B takes the newest that opens.

**Handoff blob** (120 bytes): nonce 24 (random) at 0, ciphertext 80 at 24, tag 16 at 104;
`crypto_aead_lock` with

`k = BLAKE2b-256(keyed with X25519(own handoff secret, peer handoff public), "recvx hub handoff v1" | host ID | guest ID |
host handoff pk | guest handoff pk | pid)`

and AD = `pid` (4 bytes). Plaintext (80 bytes): `kind` u8 at 0 (1 = a room on the rendezvous server this hub belongs
to), flags u8 at 1 (1 password), `RDV_VERSION` u8 at 2, zero u8 at 3, `COOP_VERSION` u16 at 4, zero u16 at 6, room
code char[8] at 8 (the 8 characters of `RDV_CODE_CHARS`, no dash), password char[64] at 16 (NUL-padded, <= 63 bytes,
the lobby's `g_coop.password`). The guest checks: it proposed or accepted exactly this `pid`, the peer's card is the
one from RESULT / PROPOSAL_IN (whose ID it saw), the blob opens, `kind` 1, versions equal its own, the code normalizes
(`rdv_code_norm`), the password is printable ASCII. Any failure: "The host's game sent no usable join information."
and nothing is joined.

**Why end to end and not "via the hub" in clear.** The hub is the one internet-facing service many strangers talk to;
if it can read handoffs, a compromised or malicious hub (or its operator's log) can join or hijack every brokered game
and learn every room password. Sealing the handoff between the two games costs one X25519 and one AEAD per join, all
from code that is already linked, and the keys are bound to the identity keys whose IDs the players chose to accept.
The hub can still drop or delay a handoff (denial of service) and knows who brokered with whom (metadata), but cannot
learn the code or the password, and cannot substitute its own (it cannot sign a card for another player's ID). The room
code alone would let a hub join a password-less room through the rendezvous server first; the end-to-end check code of
the co-op session (SERVER.md "What the server can and cannot see") remains the same as today.

**Validation by the hub**: `kind` 1..2; `game_id` listed; target ID online and not the proposer; one open proposal as
proposer per session (a second: `BUSY`); REPLY / HANDOFF only for a `pid` the sender is the right side of, in the
right state (HANDOFF only after ACCEPT, by the hosting side); CANCEL only by the proposer. The hub never looks into the
blob.

### 3.9 Reserved: emotes, calls, redirect

Laid out now so that a later version adds them without a `HUB_VERSION` bump; v1 servers drop them (`reserved`), v1
clients ignore them. `HubPose.emote` and `HUB_NOTICE` codes 100..199 are reserved likewise.

| Type | Name | Bytes | Layout |
|---|---|---|---|
| 48 | EMOTE | 4 | `emote` u16 at 0 (catalogue number, 0 none), target slot u8 at 2 (255 none), zero |
| 49 | EMOTE_IN | 4 | `slot` u8 at 0, target slot u8 at 1, `emote` u16 at 2 |
| 50 | CALL | 12 | `kind` u16 at 0 (e.g. "come here", "to the PC"), zero u16, x y z i16 at 4 (as `HubPose`), zero u16 |
| 51 | CALL_IN | 12 | `slot` u8 at 0, zero, `kind` u16 at 2, x y z at 4, zero u16 |
| 56 | REDIRECT | 68 | host char[64] at 0, port u16 at 64, `reason` u16 at 66 |

Rules for later: emotes and calls are catalogue numbers only (no text), rate-limited (1 a second), delivered only to the
sender's interest set, and muted senders' are dropped by the receiver.

### 3.10 Moderation, errors and version mismatch

* **Local** (the game, `recvx.ini`): `hub_mute = <ID hex>` and `hub_hide = <ID hex>` lines (up to 512 each).
  **Mute**: no prompts from that ID (its proposals are declined silently), its games not listed, later its emotes not
  shown. **Hide**: mute and the ghost not drawn, its name not shown anywhere. The UI: PLAYERS list on the PC, and the
  action button facing a ghost (section 5.6). The hub settings beside them: `hub_players_drawn` ("Players Drawn", 5.3)
  and `hub_name_tags` ("Name Tags" 0 On, 1 Nearby, 2 Off, 5.5).
* **Global** (the server, `ban_file`, lines `ban|hide ID-hex expiry-unix [ip-hash]`): **ban** refuses AUTH (`E_BANNED`,
  `detail` = seconds left) and ends a live session (BYE `B_BANNED`); optional `ip`: a keyed hash of the address (key in
  `key_file`'s secret, never the address itself) is banned with it. **hide** (`WF_RESTRICTED`): the player may walk the
  hub but is shown as "Player" (`RF_HIDDEN`), cannot PUBLISH, PROPOSE or later EMOTE (`RESTRICTED`).
* BYE `reason` (u16 at 0, `seconds` u32 at 4): 0 normal, 1 `B_BANNED`, 2 `B_KICKED`, 3 `B_TIMEOUT`, 4 `B_SHUTDOWN`.
  NOTICE (`code` u16 at 0, zero u16, `arg` u32 at 4): 1 `N_SHUTDOWN` (in `arg` s), 2 reserved, 3 `N_RESTRICTED`, 4 `N_HALL_CLOSING` (a lowered `halls` closes this hall to newcomers; members stay).
  FAIL (`code` u16 at 0, zero u16, `ref` u32 at 4: the `cid`, `req` or 0 it answers) for in-session errors.

Error codes (`HUB_E_*`, in ERROR, FAIL, PUBLISHED):

| Code | Name | Game shows |
|---|---|---|
| 1 | VERSION | "The hub speaks version N; this game M. Update the game." (also when the hub is older) |
| 2 | COOKIE | (stale: start again with HELLO; not shown) |
| 3 | BANNED | "You are banned from this hub (H h left)." |
| 4 | FULL | "The hub is full. Try again later." |
| 5 | RATE | "Too many requests. Wait a moment." (a switch: "You can change halls again in N s.") |
| 6 | SESSION | (unknown or expired session: reconnect; not shown) |
| 7 | NAME | "Choose another player name." (empty or invalid characters) |
| 8 | NO_GAME | "That game is gone." |
| 9 | NOT_YOURS | (a REPLY/HANDOFF for someone else's proposal; logged) |
| 10 | RESTRICTED | "You cannot do this on this hub." |
| 11 | TOO_MANY | "Too many games from your address." |
| 12 | HALL | "The hub expects another hall version. Update the game." |
| 13 | AUTH | (bad signature or key; logged, not shown in detail) |
| 14 | HALL_FULL | "This hall is full." (a switch; the player stays) |
| 15 | HALLS_FULL | entering: "All halls are full (N players). Trying again..." with CANCEL, ENTER again every 30 s; a switch to a new hall: "No new hall can open now." |

**Version mismatch**: a HELLO with another `HUB_VERSION` gets ERROR VERSION (24 bytes, frozen layout) at once.
**Game compatibility** inside one `HUB_VERSION`: players of any build meet in the hub; the list shows only equal
`COOP_VERSION` and `RDV_VERSION`; PROPOSE between different versions is refused (`INCOMPATIBLE`) and the PLAYERS list
marks such players ("other game version").

### 3.11 Validation (every received field)

**Server** (everything from a client): size and type first; AUTH as in 3.3; ENTER `hall` 0, 0xFFFF or an open hall
<= `halls`, switches by 2.4; `HubModel`
kind 0..3, `num` in range for the kind, key characters and length; names; build; `HubPose`: all three coordinates
inside the hall bounds of `hall_rev` (a union of boxes, section 6.4) plus 8 units, `motion` < 512, unknown flag bits
cleared, `emote` forced 0; speed: a distance budget refilled at 45 units/s of server time (running is 31.6) and
holding at most one second of it, which each pose's distance from the last accepted one spends, with one 60-unit
allowance per 5 s for stairs and respawn (as built, M1a: a plain distance / time with a 1/30 s floor refused normal
running whenever two poses arrived bunched after a network hiccup); the first pose after ENTER within 16 units of a spawn point. A pose that fails is dropped (`pose_bounds` /
`pose_speed`), the last good one stays, and 50 failures in a minute end the session (BYE `B_KICKED`). `HubSetup`
enumerations in range, `used <= max`, `max == 2`, `state` 0..1. Proposal rules of 3.8. Unknown flag bits in client
messages: refused (`invalid`).

**Client** (everything from the hub, which it does not trust beyond availability): sizes; WELCOME's ID equals its own;
`slot` < 32 (as built: not `players_per_hall`, which a reload of the hub may raise after the WELCOME that told it); HALLS `n` <= 256 and sorted, counts <= `capacity`; ROSTER: ID nonzero, name rules (else shown as "Player"), `HubModel` rules (else the
default Claire); reliable messages arrive in any order (3.5), so ROSTER ops are applied in the order of their reliable
sequence (per slot an op older than the one applied is ignored, ops older than the hall's INSTANCE are the old hall's:
a switch) and a slot whose ID changes starts with no poses (as built: this replaces "a slot's ID may change only after
a remove", which a set delivered before its slot's older remove would break); POSES: only slots in the roster, positions inside the local
hall bounds (else the ghost is hidden for that pose), `motion` < the loaded Claire motion set's count and the motion
exists, `frame` within the motion's length (else frame 0), a pose older (`seq`) than the last shown is ignored; LIST:
`n` <= 12, `game_id` nonzero, names, builds and `HubSetup` enumerations (an unknown value is shown as "?"),
`COOP_VERSION` equal to its own (else not shown); PROPOSAL_IN / RESULT: the card checks of 3.4, `kind` 1..2, a `pid`
or `cid` it knows for RESULT, CLOSED, HANDOFF_IN; reliable messages beyond the window dropped. Unknown flag bits from the
server: ignored. Nothing from the hub indexes an array before its bound check.

## 4. Security

The co-op model ([COOP.md](COOP.md#security)) assumes two players who chose each other; the hub's job is to let
strangers choose each other without exposing anything before that choice. Its assets: player IPs, the room codes and
passwords it brokers, the players' games (memory safety), the hub's availability, and the names shown to everyone.

| Threat | Mitigation |
|---|---|
| Spoofed identity (acting as another ID) | The ID is the hash of the identity key, AUTH is signed over the cookie and both handshake keys (no replay to another session), cards are signed; clients re-check every card. The display suffix is not an identity: lists remember full IDs (3.4). |
| Spoofed source address, amplification | HELLO padded to 128, CHALLENGE 96, ERROR 24: no reply to an unverified address is larger than its request; everything after needs the address-bound cookie; per-address and global pre-session buckets; no state is created before a valid AUTH. |
| Flooding with sessions | `sessions_per_ip`, `max_players`, `hello_per_sec`; AUTH costs the server two X25519 and two signature checks (well under a millisecond): bounded by `hello_total_per_sec` and processed only with a valid cookie. |
| Spam requests and invites | One open proposal per proposer, `proposals_per_min`, `pending_per_target`, `decline_cooldown`, local mute (silent decline), global hide. Prompts never stack: one at a time, the rest queued (section 5.8). |
| Position teleport, garbage poses | Server bounds, speed and spawn checks (3.11); the client bounds-checks again and interpolates, so even a lying hub cannot place a ghost outside the hall or make the game index out of range. Ghosts have no collision and no effect on anyone's game. |
| Name abuse | Restricted character set and length, no other free text anywhere (D4), local hide, global hide replaces the name with "Player". No word filter in v1 (D10). |
| IP privacy | The hub never sends any address to a client: no address field exists in any hub message. The handoff carries only a room code and password. A player's address reaches the partner only through the rendezvous flow after acceptance (INTRO and punching), as for any co-op session today (with Hide IP Addresses for the screen). Server logs: as `recvx-server` (no addresses at normal level, /24 in verbose). |
| Malicious hub or operator | It cannot read or forge handoffs (3.8), cannot sign cards, cannot place out-of-bounds ghosts. It can deny service, lie about lists and presence, and see metadata (who proposed to whom, names, IDs, addresses). The official hubs' keys are pinned against DNS hijacking. |
| Hub crash takes games down | Separate process and port; games never depend on it once joined; a hub restart only drops presence (2.5). |
| Hostile datagrams crash the hub or game | Exact sizes, bounded counts, every field validated (3.11); fuzz ctest from M1a on (both directions), ASan/UBSan. |
| Malicious partner after acceptance | The existing co-op hardening (COOP.md "Security": every datagram checked, allowlists, the hand-in checks) is now facing strangers; acceptance is explicit, Decline is the default button, the joining player confirms once more ("Do you really want to join ...'s lobby?"), and the address exposure after acceptance is documented (section 4, USER_GUIDE.md privacy notes from M5), not shown in the prompt (D10). |
| Ban evasion by a new key | Free by design (a new `recvx.ini`); the operator can add the address hash to a ban. Accepted residual risk. |
| Replay of an old handoff | Bound to `pid` and both sessions' fresh handoff keys: an old blob does not open in a new proposal. |
| Stolen `recvx.ini` | Gives the thief the ID (as for `coop_player_key`); no secret beyond that. The file is the user's own. |

Fail closed: without OS randomness or a valid key the game does not connect, the server refuses to start; secrets are
wiped after use (`crypto_wipe`).

## 5. The client: hub game mode

### 5.1 Entering and leaving

* **Entry**: the new MULTIPLAYER screen gets a first row **HUB** ("Meet other players, find and create games."):
  HUB, HOST GAME, JOIN GAME, Co-op Settings, BACK. Without a co-op server: "Choose a co-op server first." With Menu Style
  Legacy there is no HUB.
* Entering: connect (handshake, at most 10 s with a "Connecting to the hub..." screen and CANCEL), then the game starts
  in the hub room through the title's start path with `pc_hub_on()` set (as NEW GAME starts, its room the hub room,
  Claire, empty inventory, Normal; the GAME SETUP rules, enemy options, randomizer, cutscene cast and BioRand are not
  applied in the hub), ENTER, and play.
* **Leaving**: PAUSE > RETURN TO TITLE (LEAVE, BYE) or a game start (5.7). After a game that came from the hub ends
  (ending, game over's title, RETURN TO LOBBY, a lobby closed or left, a failed join), the game goes back into the hub
  instead of the title menu (D6): `hub_return` is set when the hub hands a player to the title lobby and cleared by an
  explicit RETURN TO TITLE.
* The **hub session** (handshake, keepalive, list, proposals) lives while the player is in the hub, while it hosts a
  Public game (from the hub or the old menu), and while a proposal or handoff is open; **presence** (ENTER, POSE) only in
  the hub. During a game that is not Public the hub connection is closed.

### 5.2 Sandbox rules (all under `pc_hub_on()`, nothing changes otherwise)

| Rule | How |
|---|---|
| No enemies | The room has no enemy records; spawner, extra enemies, randomizer and co-op are off in hub mode. |
| No items | No item records; the item and status screens do not open (the button does nothing). |
| No saves | No typewriter; the save screen cannot open. |
| No map | The map screen does not open (a new room has no map data; ROOM_FORMAT.md). |
| No damage | `pc_hub_on()` short-cuts the player's damage and death paths; there is nothing to hurt it anyway. |
| No doors out | No type-0 triggers in the room; teleport, F2 tools and cheats that change rooms are off in hub mode. |
| No weapons | Claire without weapons (no aiming, no shots); the third-person camera works as usual. |
| Ghosts without collision | Ghosts are drawn only: no walls, no hit capsules, no pushing. Nobody can block a doorway or the PC. |
| No cutscenes | No events but the room's `scd0`/`scd1` (BGM, lights). |
| Play time and records | Not counted. |
| Pause | Does not stop the hub (others keep moving), as co-op. |

### 5.3 Ghosts

* Each roster member in the current POSES set is a **ghost**: name, model, and a pose buffer of the last 16 POSES
  entries (as `CoopPoseHist`). Drawn at `now - delay`, `delay` = 2 POSES intervals plus the measured jitter (100..250
  ms), interpolated linearly in position, by the shortest way in `ay`, and in `frame` within one motion; across a motion
  change or a jump over 20 units the newer pose is shown as it is. Late or lost: the last one carried on for at most 2
  intervals, then held.
* A ghost is posed and drawn with no effect on the game: no work in `ene[]`, `ply`, `sys->obwp`, no collision, no
  sound in v1: the hub is silent apart from the BGM (D10; ghost footsteps later).
* **Draw budget**: the nearest **N** ghosts (setting "Players Drawn": 4, 8, 16, 32; default 16 until M2 measures,
  then the measured value) within the camera's view; farther or more are not drawn (their names neither).

### 5.4 The ghost pool and model cache (new, `pc/glue/hub_ghost.c`)

* **No renumbering**: the display-actor slots `ACTOR_*` (0..16, `ACTOR_SLOTS` 17) keep their numbers and jobs; the
  enemy slots are not used at all. The hub adds `ACTOR_HUB` = `ACTOR_SLOTS` (17) .. `ACTOR_HUB + HUB_MODELS - 1`
  (`HUB_MODELS` 8) *after* them: one slot per distinct **model** in the cache, not per player. `ACTOR_SLOTS` and the
  arrays it sizes stay as they are; the hub range has its own array, and `actor_set/pose/draw` accept `who` in either
  range.
* **One shared source**: one Claire `BH_PWORK` with Claire's part file and motion set (loaded once at hub entry, as the
  co-op partner's model) is the skeleton every ghost is posed on. Per frame, per drawn ghost, in sequence: set the
  source's position, angle, motion and frame from the interpolated pose; `bhSetMotion` (add 0) and `bhCalcModel`; then
  either `bhPutModel` (the default Claire) or `actor_pose(ACTOR_HUB + m, src)` and `actor_draw(ACTOR_HUB + m)` for the
  cached model m. K ghosts cost K pose calculations and draws, not K models in memory.
* **Cache**: a model enters on first use by a drawn ghost, is shared by every ghost showing it, and leaves when no ghost
  in the roster has used it for 30 s (or when the budget needs room; least recently drawn first). Budget (per hub
  entry; checked before loading, measured in M2): **8 models, 24 MB of arena memory, 128 texture entries, 16 MB of
  texture heap, 40,000 triangles drawn per frame for all ghosts together**. A model that does not fit, fails to load,
  or is unknown (an import the viewer lacks or hides) is drawn as the default Claire (D5). Our own player is slot 0 as
  in every game (our own look always shown). The cache is freed at hub exit.
* Memory: the hub room leaves ~70 MB of the PC arena free (ROOM_FORMAT.md "Memory and drawing"); the cache lives in the
  arena above the room (released with it) and in the texture heap; nothing goes outside the PS2 address window.

### 5.5 Name tags

Above each drawn ghost within 80 units: `Name#XXXX` with the co-op name tag's drawing (`stream_point`, `pc_ui_text`),
smaller and fading with distance; `RF_HIDDEN` shows "Player#XXXX"; a host of a listed game gets a small "game" mark.
Setting "Name Tags" (On / Nearby / Off). Hidden players (local) have neither ghost nor tag.

### 5.6 Interactables

Two retail-style triggers (type 3, attr 0, facing direction bits, as the extras' typewriter in `extras_glue.c`) whose
use is caught in `pc_extras_scd1`'s place (a hub branch of the same hook in `event.c bhControlEvent` before `scd1`):

* **The PC** (the reception desk): opens the **HUB TERMINAL** as a pause takeover in the spoiler log's way
  (`bhSysCallEvent` pause, drawn in PAUSE's place; but the network keeps running and the hub does not stop):

| Row | Content |
|---|---|
| CREATE GAME | Listing (Public / Private), then CREATE: leaves for the title lobby as host (5.7). |
| PUBLIC GAMES | The list (pages of 12): host `Name#XXXX`, Game Type, Difficulty, changes, BioRand, extra enemies, In lobby / In game, the host's system. A row: ASK TO JOIN (then "Waiting for ..." with CANCEL). BioRand game and this device cannot generate (Android): "Needs a PC to generate this BioRand game." greyed. |
| INVITES | Incoming (ACCEPT / DECLINE / MUTE) and outgoing (CANCEL), with time left. |
| HALLS | The open halls with their player counts ("Hall 2: 30/32"), this one marked, full ones greyed ("Full", not choosable), and NEW HALL while one can open; choosing one switches (2.4; the player reappears at a spawn point there), refusals show their text. Refreshed every 2 s while open. |
| PLAYERS | This hall's roster: name, look, version mark, hosting mark; INVITE, MUTE / UNMUTE, HIDE / UNHIDE. |
| SETTINGS | CO-OP (the ui_rows CO-OP page, as PAUSE > SETTINGS > CO-OP), HUB (Players Drawn; Name Tags; Muted and hidden players), GAME SETUP and BIORAND: these work only from the title flow today (the lobby's Edit Game Setup), so they say "Opens with Create Game." and go there. |
| BACK | |

* **The locker** (the model select): opens "Character Model" (the lobby's 3D model page, GAME SETUP > CHARACTERS's
  picker) as a takeover; a change applies at once to our player and sends MODEL. The hub uses the normal Character Model
  setting (`coop_char` / `appear_*`): what you are in the hub is what you are in your next game.
* **A ghost**: action button facing a ghost within 12 units: a small menu INVITE / MUTE / HIDE / CANCEL.
* PAUSE in the hub: RESUME, Camera, SETTINGS, HUB (the HUB TERMINAL without walking to the PC), RETURN TO TITLE.

### 5.7 Starting a game from the hub

Game setup and BioRand generation only work from the title flow (locked in a game), so starting leaves the hub:

* **Host** (CREATE GAME, or an accepted invite): LEAVE (presence ends, the session stays), `hub_return` set,
  `bhReturnTitle` with a pending action that opens MULTIPLAYER's lobby as host at once (HOST GAME's path) with
  Listing as chosen (an invite: Private). The lobby is the existing one: Edit Game Setup (incl. BIORAND), START GAME,
  CLOSE LOBBY. While Public it PUBLISHes; requests show in the lobby (5.8). CLOSE LOBBY, or the session ending, goes back
  into the hub.
* **Guest** (a HANDOFF_IN): LEAVE, `hub_return` set, `bhReturnTitle` with a pending JOIN: the JOIN page's code and
  password filled from the handoff (not saved, not shown: the code row shows "From the hub"), the connection the
  Co-op Server in effect, then the existing join. A failed join comes back to the hub with the reason.
* **After the game** (ending, game over's title, RETURN TO LOBBY): into the hub (D6).

### 5.8 Prompts

Incoming proposals queue (one prompt at a time, the rest counted "+2 more"): in the hub a box at the top ("Ann#AB12
asks to join your game." / "Ann#AB12 invites you to a game: Normal, BioRand." ACCEPT / DECLINE / MUTE, Decline
preselected, time left); in the title lobby a row above START GAME; in a running game a toast with "PAUSE > CO-OP >
REQUESTS" (a new row there) to answer. A muted or hidden ID never prompts. Unanswered: TIMEOUT.

The joining side confirms once, worded softly (D10): ACCEPT on an invite and ASK TO JOIN on a listed game ask "Do you
really want to join Ann#AB12's lobby?" YES / NO (NO preselected). The prompts carry no address warning; that the two
games see each other's internet address after acceptance stays documented (section 4, and from M5 USER_GUIDE.md's
privacy notes).

### 5.9 Public/Private in the old lobby

The host's lobby (new MULTIPLAYER screens) gets **Listing**: Private (default, not saved) / Public. Public needs a co-op
server room (not Direct: "Public games need a co-op server.") and no room password ("Public games have no
password."; setting a password sets Private). Public opens a hub session (no presence) and lists the game while it has a
free place, in the lobby and in game (`state`); requests arrive as in 5.8. The guest's lobby and everything else stay
as they are.

### 5.10 RETURN TO LOBBY

A new row **RETURN TO LOBBY** below RETURN TO TITLE in PAUSE (new menu), shown when the game was started from the hub
(`hub_return`), never otherwise (D10: not in a single player game from the title, not in co-op from the old menu). It asks as RETURN TO TITLE does and does to a
co-op session exactly what RETURN TO TITLE does today (host: the session ends for both, the partner sees the host left;
guest: it leaves, the host plays on); then it enters the hub instead of the title menu. The partner goes back to its own
hub if its game came from the hub, else to its title as today.

### 5.11 Android, touch, gamepad

Hub screens are `ui_rows` and the takeover screens of the existing menus: gamepad, keyboard, mouse and touch already
work there. Interactables use the action button (touch: the existing on-screen action button). The prompt box takes
touch on its buttons and the pad's confirm/cancel. The ghost budget defaults lower on Android (8) until the tablet gate
(6.5) says otherwise.

### 5.12 Translations

New rows in `pc/src/host/tr_table.inc` for every language (`test_menu_tr`), `tr_snprintf` with buffers for the longest,
Arabic right to left: HUB and its help; HUB TERMINAL, CREATE GAME, PUBLIC GAMES, INVITES, PLAYERS, ASK TO JOIN, INVITE,
ACCEPT, DECLINE, MUTE, UNMUTE, HIDE, UNHIDE, CANCEL, REQUESTS, RETURN TO LOBBY, HALLS, NEW HALL, Full; Listing, Public,
Private, Players Drawn, Name Tags, Nearby, "Muted and hidden players"; "Connecting to the hub...", every `HUB_E_*` text of 3.10,
the prompt texts of 5.8, "Waiting for %s...", "Waiting for %s's game...", "Needs a PC to generate this BioRand game.",
"Opens with Create Game.", "Do you really want to join %s's lobby?", "This hall is full.",
"All halls are full (%d players). Trying again...", "No new hall can open now.", "You can change halls again in %d s.",
"Hall %d: %d/%d", "Public games need a co-op server.", "Public games have no password.", "From the hub", "other
game version", "In lobby", "In game", "Player", "Hall %d", the `HubSetup` value names (reuse the existing GAME SETUP
strings where they exist).

## 6. The hub room

### 6.1 What it is

A recreation of the RPD main hall (the hall Outbreak File #2 shows): ground floor with the statue, the reception desk
(the PC), the side passages as dead ends, the stairs to the balcony and the balcony itself, no doors that open. **Our
own geometry**, modelled for this budget (D1: "really optimized, no RE4-map repeat"), shipped with the port. Textures:
native Code: Veronica TIM2s taken from the player's disc (donors by `room:list:texture`, as `re4_materials.json`) until
our own textures exist (M5). When an Outbreak File 2 disc is configured (`import_outbreak2_iso`), the original hall
geometry may be imported at runtime and drawn instead (6.6).

### 6.2 Room id, sound, music

* **RM_1900** (stage 1, room 90, case 0): stage 1's free range (ROOM_FORMAT.md: 1150..1990), away from the RE4 rooms
  (1260..1310) and the test rooms (1280, 1290). M1c checks that no code path special-cases stage 1 room 90 and that a
  missing map, view clip and background table entry give the defaults (ROOM_FORMAT.md "Per-room data").
* The hub room is served only in hub mode by the port's room-file hook (as mods are asked first) from memory; a
  `mods/RM_1900.RDX` of the user is never shadowed outside hub mode and never used by it.
* Sound bank: SPQ key **1080** (RM_1080's: the save room's sounds), as the `RM_xxxx.SPQ.key` alias. Music: `scd0`
  `BgmOn2` with **track 3** (the save room theme). No ambient sound effects of our own.

### 6.3 Performance budget

The whole hall must fit, because Over Shoulder sees all of it; the RE4 village (130k triangles, 217 nodes, 18 MB
expanded) is the lesson of what not to do.

| Item | Budget | Why |
|---|---|---|
| Room-model triangles | **<= 12,000** total (target 9,000) | a retail room's P90 is 7,629, max 13,639; the whole hall is visible at once in OTS |
| Nodes | <= 96, each spatially compact (<= ~150 units across), all below index 512 (hideable), <= 2,729 triangles each | culling by bounding sphere; hide masks per fixed cut |
| Chunks | one material + strip chunk per texture per node; vertices shared within a node | draw calls and vertex work |
| Textures | <= 64 TIM2, 256x256 or smaller, 8-bit or 4-bit, own CLUT (no shared PLI banks), <= 4.5 MB | 64 x 66,560 bytes; one texture per material, repeated |
| Alpha | <= 4 alpha textures, <= 300 alpha triangles, no large alpha planes | ordering table and blending cost; 32 ghosts need the OT |
| Lights | <= 3 point lights per frame (the engine's), 4 ambient slots, fog, flicker and pulse via `light.c` types 1-4 and 10-12; lights 4.. hidden per cut | no new light code |
| Cameras | fixed cuts <= 10, inside the shell, pitched down, hide masks for what is behind them; OTS / first person use the whole-hall budget | |
| Collision | <= 120 wall boxes; flat floors; 2 floor levels (ground, balcony); stairs as the retail stair triggers (no slopes) | cheap and proven |
| Triggers | PC, locker, 2 stairs, no doors | |
| Effects, enemies, items, objects | none (M5 may add dust) | |
| Expanded file | <= 3 MB | |
| Ghosts | 16 drawn (default), <= 40,000 ghost triangles (5.4) | measured in M2 |

### 6.4 Hall bounds and spawn points

`pc/src/net/hub_hall.h` (shared by the server and the game): `HUB_HALL_REV` (u16), the walkable area as up to 16 boxes
(x0, z0, x1, z1, y0, y1 in units), 8 spawn points around the statue. The room's entry positions are the spawn points;
the server checks poses against the boxes (3.11); the client draws ghosts only inside them. A change of the walkable area
raises `HUB_HALL_REV` (old games then get `HUB_E_HALL`).

### 6.5 Packaging (no game data in the repository)

* Tracked: the hall's own geometry source (`pc/hub/room/` or `pc/tools/hub/`: OBJ + `room.json` for `rdxbuild.py`, the
  material table naming donor textures by `room:list:texture`, cameras, walls, triggers, lights, `scd0`), and the
  build step that compiles it at build time into `hub_room.bin`: the room file **without textures**, with a donor
  table in place of the texture section. Installed next to the game data (all packages, Android assets). It contains
  nothing from any disc.
* At each hub entry (`pc/src/host/hub_room.c`), in memory: read the donor TIM2s from the player's disc room files
  (`actor_room_file`, the native payloads as they are; `Gindex` renumbered into a range no retail texture uses, so
  nothing is shared by accident), splice them into the texture section, and give the loader the file in the form it
  expects: wrapped in an all-literal LZ stream (every descriptor bit 1: `Expand` copies 8 literal bytes per descriptor;
  12.5 % larger, no compressor needed). Milliseconds; no cache file, no import question. A donor that cannot be read
  (another disc revision): the hub does not open ("The hub room could not be built from your disc.").
* The OB2 variant (6.6) is an import of the user's own disc into the import folder, like the character imports.

### 6.6 Optional: the original Outbreak File #2 geometry

An IMPORT source "Outbreak File #2: RPD hall" (`pc/src/import/ob2.c` reading the scenario archive's room `.nbd` and
`.sld`, converted to the room-model chunk format with its own textures) writes `outbreak2/hub/hall_ob2.bin` with a
version in `import_versions[]`. HUB settings then offer "Hall: Recreation / Outbreak File #2". Only the room model is
replaced: collision, cameras, triggers, lights and bounds stay ours (the import records the transform that aligns it;
M1c fits it). It must pass the same gate (6.7) or be marked "may be slow" in the setting; it is also the development
reference to compare the recreation against (looks and frame time).

### 6.7 Performance gate (M1c, again in M2 with ghosts)

Measured with `RECVX_PERF_LOG=1`, the `gl:` line stated with every number, 5 minutes per case, Over Shoulder walking
the hall's perimeter and standing at the PC:

* **Reference**: the retail room with the most strip triangles (the census maximum, 13,639; M1c names it) with the same
  camera and duration.
* **Gate**: on the AMD iGPU (radeonsi, `__EGL_VENDOR_LIBRARY_FILENAMES=.../50_mesa.json`) and on the tablet, the hub's
  p50 and p99 frame times at most 10 % above the reference's, and no frame over 33.3 ms in a 5-minute run, with 0 and
  (M2) 16 drawn ghosts of mixed models. The RTX 4090 run is recorded but not a gate.

## 7. Milestones

### 7.1 Interfaces (fixed by this document, so the milestones run in parallel)

| Interface | Owner | Users | Content |
|---|---|---|---|
| `pc/src/net/hub_proto.h/.c` | M1a (first deliverable, within its first commit) | M1b, fuzz | constants, `HUB_*_LEN`, `HubMsg` parse/build (`hub_parse`, `hub_build`), seal/open, handshake derivations, card make/check, handoff seal/open, ID and `#XXXX`; byte layouts of section 3 exactly |
| `pc/src/net/hub_hall.h` | M1c | M1a, M2 | `HUB_HALL_REV`, bounds boxes, spawn points (a provisional rectangle from this spec until M1c measures) |
| `pc/src/net/hub_client.h` | M1b | M2, M3, M4 | below |
| room file + `hub_room.c` | M1c | M2 | `hub_room_build()`, trigger numbers of PC, locker, stairs; cuts |
| `pc/glue/hub_glue.c` (`pc_hub_on`, enter/leave, sandbox hooks), `hub_ghost.c` | M2 | M3, M4 | `hub_ghost_draw()`, `hub_enter()`, `hub_leave_for(action)` |

`hub_client.h` (game thread; no blocking calls; DNS on the existing background resolver). As built (M1b) it adds to the
list below: `hubc_self(name, plat, caps, build)` before connecting; `hubc_input(from, b, n)` for every datagram of
net.c's one socket (1 = the hub's) and `hubc_own_socket(on)` (hubc_tick reads the socket itself unless co-op's receive
loop does and passes hub datagrams on); `hubc_error(&detail)` (`HUB_E_*` or `HUBC_E_*`), `hubc_hub_version()`,
`hubc_restricted()`, `hubc_halls_req()`, `hubc_hall()`; `extern int (*hubc_motion_len)(int)` (the game's motion
check for ghosts); events `HUBE_*` (`HubEvent`: proposals, results, closed, handoff / bad handoff, instance, fail,
notice, published, list, halls, reconnected); several clients in one process (`hubc_new`, `hubc_select`, `hubc_free`,
`hubc_test_seed`: the fake players and the tests); the identity and local lists (`g_hub`, `hub_marks`,
`hub_set_mark`, `hub_my_id`, `hub_ini_line` / `hub_ini_write` for config.c).

```c
int  hubc_connect(const char* host, int port);          /* 0 started; state via hubc_state() */
void hubc_tick(uint64_t now_ms);                         /* once per game frame at the frame hand-off, as coop */
void hubc_close(int reason);
int  hubc_state(void);                                   /* HUBC_OFF, _CONNECTING, _READY, _IN_HALL, _FAILED (+ error) */
int  hubc_halls(HubHallView* out, int max);            /* after HALLS_REQ: open halls, counts, full */
void hubc_enter(int hall, const HubModel* m);           /* 0 automatic, 0xFFFF new; in a hall: a switch */ void hubc_leave(void); void hubc_model(const HubModel* m);
void hubc_pose(const HubPose* p);                        /* rate-limited inside to pose_hz */
int  hubc_ghosts(HubGhostView* out, int max, uint64_t now_ms);   /* interpolated, validated, nearest first */
int  hubc_roster(HubRosterView* out, int max);
int  hubc_list(int page);  int hubc_games(HubGameView* out, int max, int* pages);
int  hubc_propose_join(uint32_t game_id); int hubc_invite(const uint8_t id[16]); void hubc_cancel(void);
void hubc_reply(uint32_t pid, int accept);
int  hubc_publish(const HubPublish* g); void hubc_unpublish(void);
int  hubc_handoff(uint32_t pid, const char code[8], const char* password);
int  hubc_event(HubEvent* ev);                           /* proposals in, results, handoffs, notices, errors */
```

A headless test aid (`RECVX_HUB_FAKE=N`, and `recvx-hub-client load N`) drives N fake players walking scripted paths,
so M2 and M3 work without real players. As built: `hub_fake_start(host, port, n)` / `hub_fake_tick` / `hub_fake_stop`
in hub_client.c (at most 32, throwaway identities never saved, names "Fake 01".., each a circle of 40 units at
15 units/s through a spawn point of `hub_hall.h`, looks Claire and 1..6 in turn), started by the game's `hubc_connect`
when `RECVX_HUB_FAKE` is set. They share the game's socket and address, so a hub needs `sessions_per_ip` above N.

### 7.2 Deliverables and proofs

| Milestone | Deliverables | Proofs |
|---|---|---|
| **M1a** server | `hub_proto.*` first, then `pc/hub/` (core, main, config, client), halls (`halls`, `players_per_hall`, automatic placement, switching, full handling), interest management, roster, list, proposals, handoff relay, moderation and ban file, rate limits and budgets, metrics, STATUS/OPER, systemd unit, Dockerfile, example config, server manager integration as 2.7 (hub service, Edit page fields, Hub config page with Halls per server and Players per hall, per-hall status, moderation buttons; Portainer tar rebuilt; may move to M5) | ctest `hub` (`test_hub.c`: every message round trip and exact-size refusal, handshake incl. bad signature/cookie/replay, amplification invariant over every reply, ID and suffix, cards, handoff seal/open and tampering, proposals state machine incl. every timeout and cooldown, list filtering, roster, halls (automatic placement and `hall_fill`, all full -> HALLS_FULL, switch ok / full / rate / cooldown, new hall, a reload raising and lowering `halls` and `players_per_hall`, per-hall metrics), bounds and speed checks, budgets, config parser equals the example, log privacy, ban file round trip); ctest `hub_fuzz` (both directions, ASan + UBSan, 300,000 inputs, libFuzzer-ready); `hub_load` (`pc/hub/test_load.sh` under `unshare -rn`: 200 fake clients at 15 Hz in 7 instances for 5 minutes: no session lost, server CPU < 10 % of a core, RSS < 32 MB, POSES p99 age < 100 ms, drops only where the test provokes them) |
| **M1b** client net + identity | `hub_client.c` (handshake, reliability, interpolation buffer, validation of 3.11, proposals and handoff), identity key in `config.c` (`hub_identity`, `hub_mute`, `hub_hide`, hub settings), the fake-player test aid | ctest `hub_client` (against the server core on a fake network and clock, as `rdv_client`: loss, reorder, duplicate, restart of the hub, NAT rebinding, stale session, version mismatch, hostile server values); ctest `hub_handoff` (two clients and a core: request and invite flows end to end, a tampering hub cannot read or alter the blob); crossplay of the wire: the same test built i686, x86_64, arm64 (qemu), Windows build only |
| **M1c** room v0 | geometry source (graybox), `room.json`, build step, `hub_room.c`, `hub_hall.h`, cameras, lights/fog/flicker, SPQ 1080, BGM 3; optional OB2 import (6.6) as a stretch | offline validation of `rdxbuild` (budgets of 6.3, entries clear, cameras cover the walk area); in game: every cut both ways, the perimeter with collision, stairs both ways, PC and locker triggers, 10 minutes idle; perf gate 6.7 with 0 ghosts; disc-free test that the shipped file contains no donor bytes |
| **M2** game mode + ghosts | `hub_glue.c` (entry/exit, sandbox rules, hub pause), `hub_ghost.c` (pool, cache, budgets, fallback), name tags, RETURN TO LOBBY plumbing (`hub_return`) | `identity_check.sh` native and `RECVX_NATIVE3D=0`, i686 vs x86_64 (the normal game is unchanged: every hook behind `pc_hub_on()`); the all-scenes sweep (vanilla, cast + imports, extra enemies) on i686 and x86_64; 30 minutes crash-free with 16 fake players (`RECVX_HUB_FAKE=16`) and 32 in the instance on i686, x86_64 and the tablet; the measured draw budget N (frame time vs ghosts drawn on the iGPU and the tablet) written into 6.3; perf gate 6.7 with 16 ghosts |
| **M3** interactables + screens | HUB TERMINAL, locker, ghost menu, prompts, MULTIPLAYER > HUB, Listing row, PAUSE > CO-OP > REQUESTS, translations | `test_menu_tr`; `layout_check.sh` and `screens_check.sh` with the new screens (all languages, Arabic); touch and gamepad on the tablet; legacy menu unchanged (screens check) |
| **M4** join/invite end to end | title pending actions (host lobby with Listing, guest join with handed-off code), publish/unpublish from the lobby and in game, prompts wired, return to the hub after games and lobbies | `pc/tools/hub_check.sh` (two game instances and a local `recvx-hub` + `recvx-server` under `unshare -rn`, `--coop-conn auto`: request accepted -> co-op session up; declined; timeout; invite with Create Game; re-handoff after a server room loss; return to hub after LEAVE); `coop_crossplay_check.sh` variant through the hub (i686 vs x86_64, arm64 qemu); Windows builds only; existing `coop_*_check.sh` unchanged results |
| **M5** polish + ship | own textures, atmosphere pass, server manager deployment of both hubs, docs (COOP, SERVER, USER_GUIDE, ANDROID, MENUS, this file to "as built"), CHANGELOG (Unreleased > Changes), tablet run, release checklist (dependency check) | the full test table; perf gate on the final room; a 1-hour public soak on one hub with metrics |

### 7.3 Risks

* **Arena and texture heap with 8 cached imports** (OB2 high-detail models 5,400-6,900 vertices, 512x512 textures):
  the budget of 5.4 may fall to 3-4 heavy models; the fallback keeps it safe, M2 measures.
* **The ordering table** with 32 ghosts plus alpha (4,096 entries reserved for actors and effects in the RE4 room):
  measure OT use with ghosts; the alpha budget is tight on purpose.
* **Stage 1 room 90 special cases** in C code that tests `stg_no`/`rom_no` (ROOM_FORMAT.md list): M1c audits them.
* **The title-flow round trip** (hub -> title lobby -> game -> hub) touches `bhReturnTitle`, the title task and the
  lobby: the identity proofs must show the normal title flow unchanged.
* **Hosting while answering** in game: a toast is easy to miss; requests time out after 60 s by design.
* **Abuse at scale** (bots, name spam): only IDs and rate limits in v1; global hide is manual.
* **Server key pinning**: a lost hub key needs a game update unless the second pinned key is used: keep the next key
  offline from day one.

### 7.4 Questions answered (user, 2026-12-12, second round: D9, D10)

All of M0's open questions are decided; the answers are worked into the sections named.

| # | Question | Decision |
|---|---|---|
| 1 | HUB's place in MULTIPLAYER | the first row (5.1) |
| 2 | RETURN TO LOBBY | only in games that came from the hub (5.10) |
| 3 | `#XXXX` suffix | 4 characters are fine (3.4) |
| 4 | Name word filter | none in v1 (4) |
| 5 | Games in progress with a free place | listed (3.7, 5.9) |
| 6 | Hall choice | automatic on entry, switching allowed: HALLS list and switch, limits (2.4, 3.6, 5.6) |
| 7 | Room id, port | RM_1900 and UDP 48400 (6.2, 2.2) |
| 8 | Hub keys | official hubs' keys built in, Custom unchecked (3.3) |
| 9 | Ghost footsteps | later; the v1 hub is silent apart from the BGM (5.3) |
| 10 | Prompt wording | soft: "Do you really want to join Name#XXXX's lobby?", no address warning in the prompt; the fact stays documented (4, 5.8) |
| new | Halls per server | configurable (`halls`, `players_per_hall`), set in the server manager (2.3, 2.7) |

## Decisions (user, 2026-12-12)

| | Decision |
|---|---|
| D1 | Map: our own rebuilt RPD hall, really optimized, shipped; own textures later, until then from the player's CVX disc; the original OB2 geometry may be used when an OB2 disc is there (runtime import), also for development comparison. |
| D2 | Public/Private; default Private in the old co-op menu (otherwise unchanged), Public from the hub. |
| D3 | 32 players per hall instance (measure how many are drawn). |
| D4 | No chat. Emotes and calls later: room reserved in the protocol now. |
| D5 | Others see each player's chosen model; default Claire only when it is not available locally or the budget is exhausted: a per-model cache with a budget. |
| D6 | After a game ends or a lobby is quit: back to the hub; RETURN TO LOBBY below RETURN TO TITLE. |
| D7 | Moderation: mute/hide per player ID locally and a global server-side ban/hide by ID. |
| D8 | Same domains (eu./us.cvxenhanced.de), a new port ending in 00, distinct from the game server's port. |
| D9 | Players land in a hall automatically and can switch to another (list with counts, full halls not joinable). The number of halls per hub server is configurable and set in the server manager (halls per server, players per hall default 32, port). |
| D10 | HUB first in MULTIPLAYER; RETURN TO LOBBY only in games from the hub; 4-character suffix; no word filter in v1; games in progress listed; RM_1900 and 48400; built-in official keys, Custom unchecked; silent hub in v1 (footsteps later); a soft join prompt without an address warning. |
