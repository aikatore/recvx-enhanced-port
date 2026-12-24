# Co-op hub (specification)

Status: **M0 design**; built so far: M1a (server), M1b (client net layer), M1c (the room), M2 (the game mode and the ghosts: 5.13), M3 (the screens: 5.14), M4 (join, invite, listing, the way back: 5.15), M6 (the host stays in the hub until it accepts: 5.17), M5 (the keys in the server manager, the docs, the tablet run, the release
checklist: 2.7, 3.3, 5.16, 7.5); the "as built" notes say where the code differs. This document is the contract between the parallel milestones
(server, client net layer, room, game mode); a change to a layout or rule here comes first, the code follows. The
user's decisions of 2026-12-12 are binding and quoted where they apply ("D1".."D10", see the end). Related:
[COOP.md](COOP.md) (the 2-player co-op this brokers, its security model), [SERVER.md](SERVER.md) (the rendezvous
server the sessions keep using), [ACTORS.md](ACTORS.md) (models, display actors), [modding/ROOM_FORMAT.md](modding/ROOM_FORMAT.md)
and [modding/BUILDING_ROOMS.md](modding/BUILDING_ROOMS.md) (rooms and budgets), [MENUS.md](MENUS.md).

## 1. Overview

The hub is a public 3D lobby: the Antarctic mansion hall of the game (a copy of the retail room made from the player's
disc at runtime, section 6; first planned as a recreation of the RPD main hall, now parked) where up to 32 players per
**hall instance** walk around and see each other. A PC in the hall creates and finds games; a second object picks the
player's look. Instead of passing room codes around, a player **asks to join** a listed game or **invites** another
player; on acceptance the two games hand the room code (and password) to each other and join through the existing
rendezvous flow. The game session itself is the unchanged 2-player co-op.

```
 game A --- UDP 48400 ---\                 /--- UDP 48400 --- game B     presence, list, requests, invites, sealed handoff
                          recvx-hub (eu./us.)
 game A --- UDP 7141 ----\                 /--- UDP 7141 ---- game B     after acceptance: the normal rendezvous (SERVER.md)
                          recvx-server (eu./us.)
 game A <=================== co-op protocol 64, direct or relayed ===================> game B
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
| `key_file` | `key` next to the config | path | the server's static X25519 secret(s): 1 or 2 lines of 64 hex (line 1 = key index 0, line 2 = index 1, section 3.3). Mode 0600 required, else refused. Missing: generated at first start (index 0) and its public key logged once |
| `key_index` | 0 | 0-1 | (M5) the line of `key_file` in use. Reload: the key file is read again and this applied (no restart; running sessions keep their keys); an index the file has no line for is refused at start (exit 1) and ignored on a reload (logged, the running key stays) |
| `ban_file` | `bans` next to the config | path | the persistent bans and hides (section 3.10); written by atomic rename; the only file the hub writes |
| `region` | 0 | 0-255 | sent in WELCOME and list entries (0 unknown, 1 EU, 2 US); for later region choice |
| `max_players` | 2048 | 1-65535 | sessions at once (~2 KB each). Restart to change |
| `halls` | 8 | 1-256 | the most hall instances this server hosts at once (D9; the hub opens them, players never: `halls_min`, `halls_open_at`): at most `halls` x `players_per_hall` players in halls (8 x 32 = 256 by default). Reload: a raise applies at once; a lower value closes the surplus halls to newcomers, and each closes when its last player left |
| `players_per_hall` | 32 | 2-32 | players per hall (D3). Reload: applies to entries from then on (nobody is moved out) |
| `halls_min` | 5 | 1-256 | (M6) halls always open: from the start, after a restart and a reload. Clamped to `halls`. A hall above it closes 60 s after its last player left, unless the other open halls would be at `halls_open_at` without it; never below `halls_min` |
| `halls_open_at` | 80 | 1-100 % | (M6) the hub opens one more hall (up to `halls`) when the players in the halls open to newcomers fill this percent of those halls' places together (2.4). Defaults: 5 open (160 places), a 6th at 128 players, a 7th at 154, an 8th at 180 |
| `hall_fill` | 24 | 1-32 | automatic placement (2.4): the fullest open hall below this; when all are at or above it, the emptiest hall with a free place. Clamped to `players_per_hall` |
| `switches_per_min` | 4 | 1-60 | hall switches (2.4) per session and minute |
| `switch_cooldown` | 10 | 0-600 s | time after an entry or switch before the next switch |
| `ghosts_k` | 16 | 1-32 | poses per POSES datagram: the nearest K of the hall |
| `pose_hz` | 15 | 5-30 | the rate the client sends POSE at (told in WELCOME); more than 1.5x is dropped |
| `poses_hz` | 15 | 5-30 | POSES per second to each client in a hall |
| `sessions_per_ip` | 4 | 1-1000 | hub sessions one IPv4 address may hold |
| `hello_per_sec` | 10 | 1-1000 | per second, bursts of 2 s, in two budgets: AUTHs with a valid cookie per address (whatever the port), and the datagrams nothing vouches for (HELLO, sealed datagrams from an address not the session's) per address and port. 4096 buckets each under a keyed hash; a newcomer takes an unverified bucket over, full, so forged sources leave no bucket empty for a real player |
| `hello_total_per_sec` | 2000 | 1-1000000 | AUTHs with a valid cookie from all addresses together (the X25519 work); HELLOs do not count here (one hash each), so HELLOs from forged sources cannot lock real clients out |
| `msgs_per_sec` | 40 | 10-1000 | sealed datagrams per session (POSE 15 + keepalive + requests), bursts of 2 s |
| `in_kb_per_sec` | 8 | 1-10000 | per session, KB/s received |
| `out_kb_per_sec` | 24 | 4-10000 | per session, KB/s sent (POSES are trimmed to fit, never queued) |
| `total_out_kb_per_sec` | 25600 | 0-10000000 | all sent traffic; 0 = no limit |
| `list_per_min` | 30 | 1-1000 | LIST_REQ per session |
| `proposals_per_min` | 6 | 1-100 | join requests and invites a player sends per minute; all sessions of one address together: twice that (a new ID is no new budget) |
| `pending_per_target` | 4 | 1-32 | open proposals one player or game can receive at once (more: `BUSY`) |
| `proposal_timeout` | 60 | 10-600 s | unanswered: `TIMEOUT` |
| `handoff_timeout` | 120 | 30-600 s | accepted but no HANDOFF from the hosting side: `TIMEOUT` (the host has to reach the title lobby and get a room code) |
| `decline_cooldown` | 120 | 0-3600 s | after a decline, the same proposer cannot ask the same target again for this long |
| `games_per_ip` | 2 | 1-100 | listed games per address |
| `max_games` | 4096 | 1-65535 | |
| `session_timeout` | 10 | 5-120 s | no authenticated datagram: the session ends (leaves its hall, unlists its game, closes its proposals) |
| `idle_timeout` | 600 | 0-86400 s | only when every place is taken (all halls full for a newcomer, or `max_players`): the session whose player gave no sign for longest, and at least this long (no step, no turn, no request; keepalives and the same pose do not count), ends with BYE TIMEOUT and the newcomer gets its place. Never a session with a listed game or an open request. The idle game connects again by itself and waits for a place (for `idle_timeout` it takes nobody's in turn). 0 = never |
| `oper_secret` | empty | text, up to 63 | empty: OPER is answered to 127.0.0.1 alone; set: every OPER must start with it and a space (`recvx-hub-client` sends `RECVX_HUB_OPER_SECRET` from its environment), 2.6 |
| `log_level`, `verbose`, `stats_interval` | as `recvx-server` | | same log budget (20 lines/s, bursts of 200), no IP beyond /24 in verbose, no IDs in normal level beyond their first 4 hex |

Memory: ~2 KB per session, ~150 bytes per listed game, ~3 KB per hall; at the defaults under 8 MB. `max_players` counts
every hub session (also hosts of Public games outside the hub); halls cap only the players walking in them.

### 2.4 Halls, limits, budgets

* **Halls** (hall instances, "Hall 1", "Hall 2", ...): at most `halls` open at once, each with up to
  `players_per_hall` players. The hub opens them, players never (M6, user decision): `halls_min` are always open, one
  more opens when the open halls are filled to `halls_open_at` (below), and a hall above `halls_min` closes 60 s after
  its last player left (unless the rest would be at the threshold without it). Numbers are reused lowest first
  (1..`halls`).
* **Entering is automatic** (D9): ENTER with hall 0 places the player by `hall_fill`. When every hall is full and
  `halls` are open, ENTER gets `FAIL HALLS_FULL` with the hub's capacity in `ref`: the game shows "All halls are full
  (256 players). Trying again..." and repeats ENTER every 30 s (with up to 5 s of random spread, so a full hub is not
  hit in waves) until it gets in or the player cancels (back to MULTIPLAYER). The hub session stays up meanwhile: the
  player can still answer invites, and a Public game stays listed.
* **Switching**: a player in a hall may move to another open one (HALLS list, ENTER with that hall's number). The
  target must be open and have a free place (else `FAIL HALL_FULL`, the player stays where it is; an older game's
  NEW HALL, 0xFFFF, gets `HALLS_FULL`: 3.6); at most `switches_per_min`, and not within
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

**As built (M6): halls.** Players cannot open halls any more (user decision, 2026-12-13): the HALLS page lost NEW HALL,
and the hub follows its own policy. `halls_min` (5) halls are open from the start, so a hub restart or reload finds them
at once. **The threshold** is the total: when the players in the open halls (not closing) reach `halls_open_at` (80) %
of their places together, `players x 100 >= halls_open_at x open x players_per_hall`, one more hall opens (the lowest
free number, up to `halls`); checked before every placement and on every tick, so a reload that raises `halls_min` or
`halls` or lowers the threshold acts at once. The rule "every open hall at X %" was not taken: automatic placement fills
the fullest hall below `hall_fill` first and leaves the others empty, so that rule would wait on halls nobody is sent to
and never open one while players crowd the first halls; the total follows the crowd and keeps players together (they
fill the halls that are open; the next opens only when those are mostly taken). An empty hall above `halls_min` closes
when its 60 s are over unless the remaining open halls would meet the threshold without it (else it would open again at
once); the empty halls close in the order their 60 s end. Placement (`hall_fill`) is unchanged: with the always-open
halls empty it still fills hall 1 to `hall_fill`, then hall 2, ..., then the emptiest with a free place. An older game
that still sends NEW HALL (ENTER 0xFFFF) is answered by 3.6; a closed hall's number is no longer opened by a re-ENTER
(2.5). `HUB_VERSION` and the wire are unchanged; HALLS' header flag 1 ("a new hall can open") is always 0 now.

### 2.5 State on restart

The hub keeps only soft state: sessions, halls, poses, the game list and open proposals live in memory and are
rebuilt by the clients. On a restart every client sees its next sealed datagram answered with `ERROR E_SESSION` (or
nothing) and reconnects by itself within 3 s (the ERROR is not authenticated, so a client takes it only when a second
one comes at least 0.5 s after the first and no sealed datagram follows for 1.5 s, and silence only after 10 s; new handshake; ENTER again with its hall number, the
automatic choice if that is full (as built: FAIL HALL_FULL to that re-ENTER makes the client send ENTER 0; since M6
the `halls_min` halls are open again at once, so their players regroup, and a number above them is not opened by a
re-ENTER: its players are placed automatically and the hub opens more halls by its threshold); PUBLISH again;
pending proposals end with `CLOSED` reason `R_SERVER` on the client side). A reconnect whose handshake gets no answer
for 10 s ends as "No reply from the hub server" (the game decides whether to try again). A hub stopped by SIGTERM (a systemd restart, an
update) sends every session `BYE B_SHUTDOWN` first: the client takes it as the same restart and reconnects at once (so
does `BYE B_TIMEOUT`, a session the hub ended; `B_NORMAL`, `B_KICKED` and `B_BANNED` end the connection). Running co-op games are not affected at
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
* "Localhost only" is the source address 127.x: anything on the hub machine that relays UDP to the hub's port (a proxy,
  a tunnel, a port forward to localhost) hands STATUS and OPER to everyone it relays for. Do not run one; if one is
  unavoidable, set `oper_secret` (2.3): OPER then needs `SECRET command` (`RECVX_HUB_OPER_SECRET=SECRET recvx-hub-client
  127.0.0.1 oper "..."`; wrong or missing: "refused: ..."). STATUS has no secret (metrics only, no IDs or addresses),
  but its multi-datagram answer would be a reflector behind such a relay.
* Health check: a HELLO round trip.

### 2.7 In the server manager (built in M1a, keys in M5; `/work/Projekte/recvx-server-manager/`, its README "The hub")

The manager knows one service per server today (`recvx-server`: the Edit page's **Game port**, the **Server config**
page built from `rsm/remote.py CONF_KEYS` with key, kind, default, range and "needs a restart", pushed and reloaded over
SSH, status-json polled every minute). The hub becomes a second, optional service of the same server record:

* **Edit page**: **Hub** (on / off, default off for existing servers) and **Hub port (UDP)** (default 48400, 1-65535;
  a change needs a restart, as Game port). The bootstrap snippet then also opens the hub port in ufw and writes
  `net.ipv4.ip_local_reserved_ports` for it.
* **Hub config page** (beside Server config), from a `HUB_CONF_KEYS` table in the same form as `CONF_KEYS`, validated
  as the hub validates. The first rows, the ones an operator sizes a server with: **Halls per server** (`halls`, 8,
  1-256), **Players per hall** (`players_per_hall`, 32, 2-32), (M6) **Halls always open** (`halls_min`, 5, 1-256) and
  **Open another hall at** (`halls_open_at`, 80 %, 1-100), **Hall fill** (`hall_fill`), with the line "Up to halls x
  players players in halls (now 256); min(halls_min, halls) halls always open (now 5, 160 places), another opens at
  halls_open_at % of the open places (now at 128 players)". Then `max_players` (restart), `listen` (restart), the rate limits and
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

**As built (M5): the keys in one place.** The Hub page's **Keys** card shows both public keys (index 0 and 1, read with
`recvx-hub --config ... --keys` every poll; which one the running hub offers comes from `recvx-hub-client hello`) and has:
**Generate next key** (`recvx-hub --new-key` on the server: the line not in use gets a fresh key; the secret never leaves
the server; an existing next key is replaced only when ticked), **Switch to next key** (the manager keeps `key_index` per
server and writes it into every config it pushes; switch = flip it, SIGHUP, check that hello offers the new index within
5 s, else push the old one back), **Export pins** (the exact C definition `const uint8_t HUB_EU_PK[2][32] = {...};` /
`HUB_US_PK` of this server by host or region, index 0 and 1, a missing key as zeros, with the instruction where it goes:
3.3), **Back up hub keys** (optional and explicit: the key file copied into the manager's `data/hub-keys/<id>-<time>.key`,
directory 0700, file 0600, the public keys and index in a `.json` beside it; never shown on a page or logged) and
**Restore hub keys** (a backup of any server record back to `~/recvx-hub/key` 0600 of a reinstalled server, its key
index taken over; only while that hub is stopped or not installed, a key already there kept as `key.replaced-<time>`).
Install, update, switch and roll back of the hub itself were built in M1a and are proven by the manager's
`tests/e2e_hub.py` over real SSH (7.5). Deploy steps: 7.5.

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
fresh ephemeral X25519 key per hub session. Crypto is Monocypher 4.0.3 as linked today: `crypto_x25519`,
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
| 64 | 32 | the server's static public key of that index (the client needs it for `es` and K). The game compares it with its pinned key for that index when one is pinned (non-zero) and aborts on a mismatch; a Custom (unpinned) hub's key is taken as offered the first time and remembered once that session stands (trust on first use; below) |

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

**As built (M5): pins and rotation.** `key_file` line 1 is key index 0, line 2 index 1; `key_index` (2.3) picks the one the
hub offers in CHALLENGE (before M5 the last line was used). The game's pins are indexed the same way: `HUB_EU_PK[i]` /
`HUB_US_PK[i]` (`pc/src/net/hub_proto.c`, declared in `hub_proto.h`) is the public key of line i of that server's key
file, filled in a release commit from the server manager's **Export pins** (2.7). `hub_pin_ok` decides for an official
host (`eu.` / `us.cvxenhanced.de`): an index whose entry is zero is refused, and so is a key different from its pin
(`HUBC_E_KEY`: "This is not the hub server it claims to be."), so an impostor cannot pick the unpinned index. A table of
all zeros (this source tree until the release commit) therefore refuses the official hubs altogether (fail closed: a DNS
or path attacker posing as them would see room codes and passwords); CI's release job fails a tag whose `hub_proto.c` has
a table without a non-zero byte (7.5). The host is compared without case and without trailing dots
(`eu.cvxenhanced.de.` is pinned too). A Custom
hub is never pinned, but remembered: the static key of the first session with a `host:port` is written to `recvx.ini`
(`hub_key = host:port <64 hex>`, up to 16 hubs, names up to 59 characters), and a CHALLENGE with another key for that
host is refused (`HUBC_E_KEY` detail 1: "The hub server's key has changed. To trust it, delete its line in recvx.ini
(see recvx.log)."; the log names the line, to be deleted with the game closed). The operator of a custom hub who changes its key has to tell its players so. An
official hub entered by its IP address is a Custom hub in this sense: remembered, not pinned. A rotation therefore: **Generate next key** (the other line), ship a release whose tables hold both
keys, wait until players updated, **Switch to next key** (no restart: SIGHUP reads the key file again); players of a
build that pins only the old key cannot reach the hub after the switch. The next rotation replaces the old line in turn.
The tools: `recvx-hub --config FILE --keys` prints `index N: HEX (in use|next)` per line (the server manager parses it),
`--new-key` makes the next key (written to `key.new`, 0600, fsync, renamed) and prints the same; neither needs the hub
running. The address hashes of bans (`ban ID HOURS ip`) are keyed with a random salt kept in the ban file (`salt HEX`
line), not with key 0, so they survive a rotation. ctest `hub` (`test_pins`, the ban salt across a changed key 0) and
`hub_cli` (`--keys`, `--new-key` with index 0 and 1 in use, the switch by SIGHUP with the bans kept, a `key_index`
without its line refused).

**ERROR** (s -> c, clear, 24 bytes; this layout is frozen across all `HUB_VERSION`s so an old or new client can read
it): `code` u16 at 8, the server's `HUB_VERSION` u16 at 10, `detail` u32 at 12 (seconds left of a ban, the limit
hit), `client_nonce` u32 at 16 (echo; 0 when answering AUTH), zero u32 at 20. Sent at most once a second per address,
and only in answer to a datagram at least as large.

### 3.4 Identity

* Each installation has one long-term **identity key**: 32 random bytes in `recvx.key` (beside `recvx.ini`, mode 0600) as `hub_identity = <64 hex>`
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
  players the local list knows (muted, hidden). Where it decides whom we join or let in (the prompts, a player's page)
  the game shows `Name#XXXX [1A2B-3C4D]` (`hub_who_long`: 32 more bits of the ID, bytes 3..6, as hex), and SETTINGS shows
  ours ("Your ID") so friends can compare it.
* **Card**: what one player's game needs to send the other a secret: `HubCard` (144 bytes): ID 16 at 0, identity
  public key 32 at 16, handoff public key 32 at 48, card signature 64 at 80. A receiver checks the ID is the hash of the
  key and the signature is valid (once per card, cached), whatever the hub says.
* Losing `recvx.key` gives a new ID (a fresh start for bans too: section 4).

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
`k_cs` or `k_sc`. A 64-entry replay window per direction (as `rdv_replayed`). Overhead 36 bytes.

**NAT rebinding, path validated.** A valid frame from a new address of the same session is processed, but the session
does not move on it alone: its holder has the keys and could forge any source, and the hub would then stream POSES,
lists and resends at a victim (and the holder's own address would leave the per-address limits). The new address becomes
the candidate and gets a probe: a KEEPALIVE whose `time` is a random 32-bit token, then a copy of an already
acknowledged reliable sequence (a NOTICE; the client drops it as a copy but acknowledges at once, so its next datagram
is a KEEPALIVE, whose `echo` is the token). A KEEPALIVE from the candidate echoing the token moves the session there.
Until then everything else still goes to the old address, and the candidate gets no more bytes than it sent (at most
one probe per 100 ms). No wire change: any client that echoes KEEPALIVE `time` (all do, below) passes.

Inner message: `rseq` u32 at 0 (0 = unreliable; else this direction's reliable sequence, from 1), `ack` u32 at 4
(highest contiguous reliable sequence received from the other side), `ack_bits` u32 at 8 (bit i: `ack + 2 + i`
received), then the body at 12. So a datagram is `48 + body` bytes. Reliable messages are delivered at most once, in
any order (each is complete in itself and keyed by its own ids); at most 32 unacknowledged per direction, resent after
`max(2 x RTT, 150 ms)` (at most 1 s), and 10 s without an acknowledgement ends the session. The hub holds 64 per
session: a queue full of the session's own answers (RESULT to its PROPOSE among them: a dropped one would leave the
proposer waiting) ends it; a message caused by another session (PROPOSAL_IN, CLOSED, HANDOFF_IN, ROSTER) is dropped
instead, so no player can flood another off the hub. A proposal to a session whose queue is full is answered BUSY at
once (its PROPOSAL_IN could not be queued). An `ack` above the highest sequence sent is ignored. KEEPALIVE (sent when
nothing else went for 1 s, and by the client at its next tick after every KEEPALIVE from the hub: a POSE carries no
echo, and the path validation above waits for one) carries acknowledgements and the round trip: `time` u32 at 0
(sender ms), `echo` u32 at 4 (the last `time` received).

### 3.6 Presence

**ENTER** (c -> s, 52): `hall` u16 at 0 (0 = automatic, 1..`halls` that hall, 0xFFFF an older game's NEW HALL), flags u16 at 2
(0), `HubModel` at 4. Answer INSTANCE, then ROSTER messages with every member, then POSES; or `FAIL` `HALL_FULL`,
`HALLS_FULL` or `RATE` (2.4). ENTER while in a hall is a **switch** (2.4): on success the client drops its ghosts and
roster and takes the new hall's. A client that sends no POSE for 5 s after INSTANCE stays in the roster but is not in
anyone's POSES. As built (M6): players no longer open halls (2.4). 0xFFFF from a game outside a hall is automatic
placement (as 0: INSTANCE of the hall it is put in, or `HALLS_FULL` when every hall is full); as a switch it is refused
with `FAIL HALLS_FULL` (counted `hall_switches_total{result="full"}`, not `halls_full_total`), which those games show as
"No new hall can open now.", and the player stays in its hall: it asked for an empty hall, and moving it into another
full one instead would surprise it. ENTER with the number of a hall that is not open gets `HALL_FULL` (as built in M1a
it opened that number again, for regrouping after a restart; now the `halls_min` halls are there at once, 2.5). The server's ROSTER
messages carry the current state of each slot they name (never history), so the newest reliable sequence is always
right (the client rule of 3.11).

**INSTANCE** (s -> c, 8): `hall` u16 at 0, your `slot` u8 at 2 (< `players_per_hall`), `count` u8 at 3, `hall_rev`
u16 at 4 (the hall bounds the server checks against, section 6.4; the client compares with its own and refuses a hub
with another: `HUB_E_HALL`), zero u16 at 6.

**LEAVE** (c -> s, 4): `reason` u16 (0). The session stays (listing, proposals). **MODEL** (c -> s, 48): a `HubModel`. As built (M6):
MODEL has a budget of its own besides `msgs_per_sec` (each one is a reliable ROSTER entry to every member of the hall):
0.5 a second, bursts of 3; one over it is held, not dropped (the last one wins) and applied when the budget refilled,
so the look a player ends on always arrives (`hub_server.c model_apply`, metric `recvxhub_models_held_total`, ctest `hub`
`test_models`). The game sends its look once, when the locker's choice is confirmed, at most one every few seconds.
An ENTER into the hall the session is in (the game sends one when its pose jumped, 5.2b) starts only that session over:
INSTANCE and the roster again for it, its next pose at a spawn point. The others keep its roster entry, and a new look
in that ENTER goes through MODEL's budget. Any change of a member's entry (look, in a menu, hosting) reaches its hall at
most every 500 ms, the newest state then (`roster_changed`; ctest `hub` `test_fairness`).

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
u8 at 5 (1: a new hall can open now; always 0 since M6), zero u16 at 6, then n x (`hall` u16, `count` u8, flags u8: 1 full, 2 closing:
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
   A's `pending_per_target` and queue (full: BUSY); sends A a PROPOSAL_IN with B's card. B's UI: "Waiting for Ann#AB12...".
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
new HANDOFF for the same `pid` within `handoff_timeout`; B takes the newest that opens. The hub relays at most one
HANDOFF_IN per proposal every 2 s and none while B has not acknowledged the last; a HANDOFF meanwhile is held (a newer one
replaces it) and relayed then, so a burst of HANDOFFs costs B one queued message.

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
if handoffs crossed it in clear, its logs, a memory dump or a passive tap would hold every brokered room code and
password. Sealing the handoff between the two games costs one X25519 and one AEAD per join, all from code that is
already linked, and the keys are bound to the identity keys in the cards. Against a hub that is honest but read (logs,
backups, a passive observer) that is end to end: it relays the blob and cannot open it, nor forge one for a card it does
not hold. **Not** against a hub that is itself malicious or compromised: it delivers the cards (PROPOSAL_IN, RESULT) and
every ID a player sees (roster, list), so it can put a card of its own in place of the partner's, under the partner's
name and, with about 2^20 tries of a new key, the same `#XXXX` suffix (20 bits), and so receive the handoff (a man in
the middle). Only a full ID the player already knows (a remembered or muted ID, 3.4) would show the swap. The hub can
also drop or delay a handoff (denial of service) and knows who brokered with whom (metadata). The room code alone would
let a hub join a password-less room through the rendezvous server first; the end-to-end check code of the co-op session
(SERVER.md "What the server can and cannot see") remains the same as today, and is what shows a hub in the middle of
the co-op session itself.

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
* **Global** (the server, `ban_file`, lines `ban|hide ID-hex expiry-unix [ip-hash]`, and since M5 one `salt HEX` line: the
  key of the address hashes, 3.3): **ban** refuses AUTH (`E_BANNED`,
  `detail` = seconds left; checked after the AUTH's signature, so only the ID's owner learns of its ban) and ends a live session (BYE `B_BANNED`); optional `ip`: a keyed hash of the address (key in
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
| 15 | HALLS_FULL | entering: "All halls are full (N players). Trying again..." with CANCEL, ENTER again every 30 s; an older game's NEW HALL as a switch (always refused since M6): "No new hall can open now." |

**Version mismatch**: a HELLO with another `HUB_VERSION` gets ERROR VERSION (24 bytes, frozen layout) at once.
**Game compatibility** inside one `HUB_VERSION`: players of any build meet in the hub; the list shows only equal
`COOP_VERSION` and `RDV_VERSION`; PROPOSE between different versions is refused (`INCOMPATIBLE`) and the PLAYERS list
marks such players ("other game version").

### 3.11 Validation (every received field)

**Server** (everything from a client): size and type first; AUTH as in 3.3; ENTER `hall` 0, 0xFFFF (3.6: automatic,
or refused as a switch) or an open hall <= `halls`, switches by 2.4; `HubModel`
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
| Spoofed source address, amplification | HELLO padded to 128, CHALLENGE 96, ERROR 24: no reply to an unverified address is larger than its request; everything after needs the address-bound cookie; pre-session buckets per address and port for what nothing vouches for and per address for AUTHs with a valid cookie, the global one only for the latter, so datagrams with forged sources, also in a player's own address, use up nothing a real client needs (short of its game's very port); no state is created before a valid AUTH. A session's own holder forging another source (it has the keys) does not move the session: the new address must echo a probe token first and gets no more bytes than it sent until then (3.5), so the per-address limits keep counting the holder's real address. |
| Flooding with sessions | `sessions_per_ip`, `max_players`, `hello_per_sec`; sessions parked without a sign of their player give way once every place is taken (`idle_timeout`; a client that fakes steps keeps its place, so this only raises the cost); AUTH costs the server two X25519 and two signature checks (well under a millisecond): bounded by `hello_total_per_sec` and processed only with a valid cookie (checked first, before any budget is charged). |
| Spam requests and invites | One open proposal per proposer, `proposals_per_min` (per session, and twice that per address: new IDs are no new budget), `pending_per_target`, `decline_cooldown`, local mute (silent decline), global hide. Prompts never stack: one at a time, the rest queued (section 5.8); in the hub the pause opens by itself for three requests in a row and then for one more every 3 minutes, the others wait as the note and under INVITES. One HANDOFF_IN per proposal at a time and at most every 2 s (3.8); a reliable queue full because of another session's messages drops them rather than ending its owner, and a proposal to it is answered BUSY at once (3.5). |
| Position teleport, garbage poses | Server bounds, speed and spawn checks (3.11); the client bounds-checks again and interpolates, so even a lying hub cannot place a ghost outside the hall or make the game index out of range. Ghosts have no collision and no effect on anyone's game. |
| Name abuse | Restricted character set and length, no other free text anywhere (D4), local hide, global hide replaces the name with "Player". No word filter in v1 (D10). |
| IP privacy | The hub never sends any address to a client: no address field exists in any hub message. The handoff carries only a room code and password. A player's address reaches the partner only through the rendezvous flow after acceptance (INTRO and punching), as for any co-op session today (with Hide IP Addresses for the screen). Server logs: as `recvx-server` (no addresses at normal level, /24 in verbose). Proofs: ctest `hub_privacy` (every server-to-client plaintext scanned for the other clients' addresses) and `hub_check.sh` (two real games: up to the acceptance neither exchanged a datagram with any address but the hub's and the co-op server's, 5.15). |
| Malicious hub or operator | It cannot sign cards for another's identity key and cannot place out-of-bounds ghosts. A hub that is only read (logs, backups) cannot read or forge handoffs (3.8); a hub that is itself malicious can swap the cards it delivers for its own (same name, a ground `#XXXX` suffix) and so receive handoffs as a man in the middle, unless the player knows the partner's full ID (3.8). OPER and STATUS answer 127.x only (`oper_secret` against a local relay, 2.6). It can deny service, lie about lists and presence, and see metadata (who proposed to whom, names, IDs, addresses). The official hubs' keys are pinned against DNS hijacking (by key index; a pinned table refuses an unpinned index: 3.3). |
| Hub crash takes games down | Separate process and port; games never depend on it once joined; a hub restart only drops presence (2.5). |
| Hostile datagrams crash the hub or game | Exact sizes, bounded counts, every field validated (3.11); fuzz ctest from M1a on (both directions), ASan/UBSan. |
| Malicious partner after acceptance | The existing co-op hardening (COOP.md "Security": every datagram checked, allowlists, the hand-in checks) is now facing strangers; acceptance is explicit, Decline is the default button, the joining player confirms once more ("Do you really want to join ...'s lobby?"), and the address exposure after acceptance is documented (section 4, USER_GUIDE.md privacy notes from M5), not shown in the prompt (D10). |
| Ban evasion by a new key | Free by design (a new `recvx.key`); the operator can add the address hash to a ban. Accepted residual risk. |
| Replay of an old handoff | Bound to `pid` and both sessions' fresh handoff keys: an old blob does not open in a new proposal. |
| Stolen `recvx.key` | Gives the thief the ID (as for `coop_player_key`); no secret beyond that. The file is the user's own. |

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
| No enemies | The hub room (RM_1900, section 6) has its enemy records hidden by its entry script and marked dead at set-up (as a killed enemy on revisit, M1c: `extras_glue.c extras_room`); spawner, extra enemies, randomizer, cast swaps and co-op are off in hub mode. |
| No items | Item records hidden, pickup triggers off (M1c, `hub_room_patch`); the item and status screens do not open (5.2a). |
| No saves | No typewriter, no save screen, no save read or written (5.2a). |
| No map | The map screen does not open: RM_1900 has no map data, and the game's lookup for stage 1 room 90 is unsafe (`map.c MapGetFloorNo`: key 19000 + floor, -1 when nothing matches, then floor 0xFFFF indexes `MapCncGet` out of bounds). Hook: the map request in `system.c bhCheckSubTask` / the pause menu's MAP. |
| No damage | `pc_hub_on()` short-cuts the player's damage and death paths; there is nothing to hurt it anyway. |
| No doors out | The room's door, examine and pickup triggers are off (only the hub's props work); teleport, F2 tools and cheats that change rooms are off in hub mode. |
| No weapons | Claire without weapons (no aiming, no shots, no quick knife: `knife_glue.c` off); the third-person camera works as usual. |
| Ghosts without collision | Ghosts are drawn only: no walls, no hit capsules, no pushing. Nobody can block a doorway or the PC. |
| No cutscenes | The room's own events never start: its entry script is replaced (section 6.2), its frame script ends at once. |
| Play time and records | Not counted. |
| Pause | Does not stop the hub (others keep moving), as co-op. |

### 5.2a No save, no inventory (user, binding for M2)

The hub runs on a **throwaway player state**; nothing of it reaches a save or the game started from the hub.

| Rule | How (hook) | Feasibility |
|---|---|---|
| Entering the hub loads and touches no save | The hub starts through the title's NEW GAME path (5.1), not LOAD GAME: `SYS_WORK` is initialised as for a new game (no story flags, the game's start inventory), then cleared to an empty inventory (`sys->itm[]` zero, nothing equipped) before the hub room is entered. No save file is opened. | Clean: the new-game initialisation already builds a fresh state; the inventory clear is a memset at hub entry. |
| Nothing written to the save directory | Saves are written only by the save screen (`save_glue.c` `savestore_write`), which opens only from the typewriter's question or the save prompt (`cb_flg 0x200000` in `system.c bhCheckSubTask`). The hub room has no typewriter and no save trigger (its triggers are off, section 6.2), and M2 also refuses `cb_flg 0x200000` in hub mode (belt and braces). No autosave exists. Co-op's partner-inventory files are not written (co-op is off in the hub). | Clean. One exception by design: `recvx.ini` (in the save directory) is written when a setting changes, e.g. the look chosen at the locker (5.6: the hub uses the normal Character Model setting). That is a setting, not a save; if even that must not happen, the locker's choice is kept in memory until the hub is left. |
| No inventory screen, no item or weapon use | `system.c bhCheckSubTask` opens the item/status screen on the status button (`pad_ps 0x4000`) or `cb_flg 0x64010`: in hub mode that branch opens the HUB TERMINAL (5.6) instead. With nothing in the inventory no weapon can be equipped, aimed or fired; the port's quick knife (`knife_glue.c`) and the weapon cheats are off in hub mode. No pickups exist (6.2). | Clean: one guarded branch in `bhCheckSubTask` (decomp, `#ifdef TARGET_PC`), plus the knife's own switch. |
| No save prompts | None of the hub room's scripts runs (section 6.2), so nothing asks; the game-over and ending screens cannot happen (no damage). | Clean. |
| The save is loaded only when the lobby starts the game | Leaving the hub for a game goes through the title (5.7): the host picks NEW GAME or a save in the existing title/lobby flow, the guest gets the host's state as today. Both replace the whole `SYS_WORK` (new-game initialisation or the save's load), so health, flags, inventory and position of the hub cannot leak. | Clean for the game state. To check in M2: port-side state kept across `bhReturnTitle` (cheat toggles, the extras' and hub props' records, `hub_room_active()` itself, which must be switched off when the hub is left) is reset on leaving; the identity and sweep proofs of M2 cover the started game. |

### 5.2b No cheats, no harm, no reach into other games, no addresses (user, binding for M2)

| Rule | How (hook points) | Feasibility |
|---|---|---|
| **No cheats or debug tools** that change the game state: no item giving, no enemy spawning, no teleport / warp / noclip, no infinite health or ammo, no unlock, no cheat menu, no state-changing F-key windows (the hub menu replaces them) | One switch, `pc_hub_on()`, checked where each tool acts (not only where it is opened): PAUSE > CHEATS AND TOOLS (`pause_glue.c` `I_CHEATS`: the row hidden) and its rows (`ui_rows` `MS_CHEATS`); the F2 window's spawner (`spawn_glue.c`: spawn refused), give / bag (`cheat_glue.c cheat_give`), teleport (`cheat_glue.c teleport`, `cheat_room_warp`, `cheat_put_player` except the hub's own spawn placement), noclip, unlock (`pc_unlock_*`), infinite ammo / health (`g_cheat`); the F3 co-op window (co-op off) and F9 / F1 windows only for settings that do not touch the game state; the --dev placer (`placer_glue.c`) off; BioRand's item placement and start inventory (`biorand_glue.c`) not applied (5.1). | Clean: every tool has one entry function to guard; the overlay rows are greyed with the reason "Not in the hub". |
| **Test aids** (`RECVX_TELEPORT`, `RECVX_WARP`, `RECVX_NOCLIP`, `RECVX_EQUIP`, `RECVX_SPAWN`, `RECVX_INF_*`, `RECVX_INPUT`, ...) stay usable for tests | They are read once in `cheat_glue.c cheat_frame` (`scripted`) and the spawner; in hub mode they act only when the run is a test: `RECVX_HUB_TEST=1` set (the headless checks set it; a player never does). | Clean: one condition in `scripted()` and the spawner's env path. |
| **Nobody can die or take damage** | `pc_hub_on()` short-cuts the player's damage paths (the hit / poison / grab entry of `player.c` and the `pwksub.c` damage helper: health stays full, no poison, no grab), the death and game-over path never starts, and a fall or a position outside the hall boxes (6.4) puts the player back on a spawn point (`cheat_put_player`, the hub's own). The room has nothing that hurts: no enemies, no effects that damage, no traps (6.2). | Clean for the hub room as it is (nothing can hit); the damage short-cut is a guard in one helper plus the death check. The out-of-bounds return is a per-frame bounds test against `hub_hall.h`. |
| **Players cannot affect each other** | Ghosts are drawn only (5.3, 5.4): no collision, no hit capsule, no pushing, no sound in v1; a ghost is not an enemy work and not in `ene[]`, `ply` or the object works. All a client sends is its pose and its model choice (3.6); the server checks poses (bounds + margin, speed budget, the first pose at a spawn point, 3.11: M1a `hub_server.c`, ctest `hub`), the client checks them again and draws a ghost only inside the hall boxes. Nothing from the hub starts an event, a sound or an effect in another game. The hub room has no pickups, enemies or switches a player could use (6.2), only the two props, which open local screens. | Clean: built so in M1a/M1b (pose-only protocol, validation both ways); M2's ghost pool must keep ghosts out of every collision list (its proof: a ghost standing in the terminal's trigger box and on the player's path changes nothing). |
| **IP privacy**: no player's address reaches another player in the hub | All hub traffic goes only to the hub server (its rate limits, 2.3); no hub message has an address field (section 3: the layouts), the handoff carries only a room code and password (3.8); addresses are exchanged only by the existing rendezvous flow (INTRO, punching) after an invite or join request was accepted and the co-op lobby starts (4, "IP privacy"). | Guaranteed by the wire format (M1a `hub_proto.c`: no field can carry an address). Proven: ctest `hub_privacy` (M2: every server-to-client plaintext of a multi-client run scanned for the other clients' address bytes and ports, none; no datagram between clients) and `hub_check.sh` (M4: two games, the addresses each exchanged datagrams with up to the acceptance are the hub's and the co-op server's only, 5.15). |

The hub room mirrors these rules (6.2): it has no pickups, no enemies, no doors out, no examine texts or events that could
be triggered, only stairs and the two props.

The hub room itself forces none of this: its entry script is replaced as a whole (no item given, no flag set, no `RoomCaseNo`, no event), its pickups and examine triggers are off, its enemies hidden (section 6.2; RM_5820's own entry script sets story flags, starts two events and a cutscene: none of it runs).

### 5.3 Ghosts

* Each roster member in the current POSES set is a **ghost**: name, model, and a pose buffer of the last 16 POSES
  entries (as `CoopPoseHist`). Drawn at `now - delay`, `delay` = 2 POSES intervals plus the measured jitter (100..250
  ms), interpolated linearly in position, by the shortest way in `ay`, and in `frame` within one motion; across a motion
  change or a jump over 20 units the newer pose is shown as it is. Late or lost: the last one carried on for at most 2
  intervals, then held.
* A ghost is posed and drawn with no effect on the game: no work in `ene[]`, `ply`, `sys->obwp`, no collision, no
  sound in v1: the hub is silent apart from the BGM (D10; ghost footsteps later).
* **Draw budget**: the nearest **N** ghosts (setting "Players Drawn": 4, 8, 16, 32; default 16 until M2 measures (M2: 16 stays, 6.7),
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
  or is unknown (an import the viewer lacks or hides) is drawn as the default Claire (D5). Loads have a budget too
  (a load stalls the frame): 8 at once, then one every 2 s; a look over it is Claire until its turn, so players who keep
  changing looks cannot stall the others' games. Our own player is slot 0 as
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

* **The terminal** (the office desk, `HUB_PROP_TERMINAL`, 6.5): opens the **HUB TERMINAL** as a pause takeover in the spoiler log's way
  (`bhSysCallEvent` pause, drawn in PAUSE's place; but the network keeps running and the hub does not stop):

| Row | Content |
|---|---|
| CREATE GAME | Listing (Public / Private), GAME SETUP and BIORAND (the next game's), then CREATE: the game is open and listed while the host stays in the hub; an accepted request leaves for the title lobby as host (5.7, as built M6: 5.17). |
| PUBLIC GAMES | The list (pages of 12): host `Name#XXXX`, Game Type, Difficulty, changes, BioRand, extra enemies, In lobby / In game, the host's system. A row: ASK TO JOIN (then "Waiting for ..." with CANCEL). BioRand game and this device cannot generate (Android): "Needs a PC to generate this BioRand game." greyed. |
| INVITES | Incoming (ACCEPT / DECLINE / MUTE) and outgoing (CANCEL), with time left. |
| HALLS | The open halls with their player counts ("Hall 2: 30/32"), this one marked, full ones greyed ("Full", not choosable); choosing one switches (2.4; the player reappears at a spawn point there), refusals show their text. Refreshed every 2 s while open. |
| PLAYERS | This hall's roster: name, look, version mark, hosting mark; INVITE, MUTE / UNMUTE, HIDE / UNHIDE. |
| SETTINGS | CO-OP (the ui_rows CO-OP page, as PAUSE > SETTINGS > CO-OP), HUB (Players Drawn; Name Tags; Muted and hidden players), GAME SETUP and BIORAND (as built M6: the next game's setup in the pause, as CREATE GAME's, 5.17; before M6 they said "Opens with Create Game."). |
| BACK | |

* **The locker** (`HUB_PROP_LOCKER`, 6.5; the model select): opens "Character Model" (the lobby's 3D model page, GAME SETUP > CHARACTERS's
  picker) as a takeover; a change applies at once to our player and sends MODEL. The hub uses the normal Character Model
  setting (`coop_char` / `appear_*`): what you are in the hub is what you are in your next game.
* **A ghost**: action button facing a ghost within 12 units: a small menu INVITE / MUTE / HIDE / CANCEL.
* PAUSE in the hub: RESUME, Camera, SETTINGS, HUB (the HUB TERMINAL without walking to the PC), RETURN TO TITLE.

### 5.7 Starting a game from the hub

Game setup and BioRand generation only work from the title flow (locked in a game), so starting leaves the hub:

* **Host** (as built M6, 5.17: an accepted join request to the game CREATE GAME opened in the hub, an accepted invite,
  or OPEN LOBBY; before M6 CREATE GAME itself): LEAVE (presence ends, the session stays), `hub_return` set,
  `bhReturnTitle` with a pending action that opens MULTIPLAYER's lobby as host at once (HOST GAME's path) with
  Listing as chosen (an invite: Private). The lobby is the existing one: Edit Game Setup (incl. BIORAND), START GAME,
  CLOSE LOBBY. While Public it PUBLISHes; requests show in the lobby (5.8). CLOSE LOBBY, or the session ending, goes back
  into the hub (as built M6: a host whose hosting failed stays on MULTIPLAYER with the reason, 5.17).
* **Guest** (a HANDOFF_IN): LEAVE, `hub_return` set, `bhReturnTitle` with a pending JOIN: the JOIN page's code and
  password filled from the handoff (not saved, not shown: the code row shows "From the hub"), the connection the
  Co-op Server in effect, then the existing join. A failed join comes back to the hub with the reason.
* **After the game** (ending, game over's title, RETURN TO LOBBY): into the hub (D6).

### 5.8 Prompts

Incoming proposals queue (one prompt at a time, the rest counted "+2 more"): in the hub a box at the top ("Ann#AB12
asks to join your game." / "Ann#AB12 invites you to a game: Normal, BioRand." ACCEPT / DECLINE / MUTE, Decline
preselected, time left); in the title lobby a row above START GAME; in a running game a toast with "PAUSE > CO-OP >
REQUESTS" (a new row there) to answer. A muted or hidden ID never prompts. Unanswered: TIMEOUT. In the hub the prompt
opens the pause on its page, for three requests in a row and then for one more every 3 minutes (`PROMPT_BURST`,
`PROMPT_GAP_MS`: requests one after another, each from a new ID, must not interrupt play again and again; the others show
the note and wait under INVITES; hub_check.sh N); while the pause cannot open (a fade, an action, the way back from a game: the press runs
out after 3 s) it is asked for again in play until it opened once ("hub: the prompt asked for again"), so a proposal never
waits unseen under INVITES. Closed without an answer, it stays there without asking again.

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
(6.7) says otherwise. As built: the touch on the hub's pages was checked on the tablet in M5 (5.16); the gate with ghosts
on the tablet is still open (the test machine's firewall, 5.16).

### 5.12 Translations

New rows in `pc/src/host/tr_table.inc` for every language (`test_menu_tr`), `tr_snprintf` with buffers for the longest,
Arabic right to left: HUB and its help; HUB TERMINAL, CREATE GAME, PUBLIC GAMES, INVITES, PLAYERS, ASK TO JOIN, INVITE,
ACCEPT, DECLINE, MUTE, UNMUTE, HIDE, UNHIDE, CANCEL, REQUESTS, RETURN TO LOBBY, HALLS, NEW HALL (unused since M6), Full; Listing, Public,
Private, Players Drawn, Name Tags, Nearby, "Muted and hidden players"; "Connecting to the hub...", every `HUB_E_*` text of 3.10,
the prompt texts of 5.8, "Waiting for %s...", "Waiting for %s's game...", "Needs a PC to generate this BioRand game.",
"Opens with Create Game.", "Do you really want to join %s's lobby?", "This hall is full.",
"All halls are full (%d players). Trying again...", "No new hall can open now.", "You can change halls again in %d s.",
"Hall %d: %d/%d", "Public games need a co-op server.", "Public games have no password.", "From the hub", "other
game version", "In lobby", "In game", "Player", "Hall %d", the `HubSetup` value names (reuse the existing GAME SETUP
strings where they exist).

As built (M2): RETURN TO LOBBY, its help "Leave this game for the co-op hub.", its question "Return to the co-op hub?"
and "Not in the hub." (the locked cheats page, the F2 window's refusal) have their rows; the rest comes with M3's screens.
As built (M3): every text of the hub's screens has its row in every language (about 130; ctest `menu_tr` reads
`hub_menu.c` and `hub_glue.c` now; ctest `lang`: the Japanese and Korean rows use only the fonts' letters, Arabic without
the Arabic comma and alef madda, which its font lacks, and its "Host: %s %s. Players: %d/%d. %s." in display order).

### 5.13 As built (M2): the game mode, the sandbox, the ghosts

`pc/src/host/hub.h` is the API; `pc/glue/hub_glue.c` the mode and the rules, `pc/glue/hub_ghost.c` the ghosts. No
decomp change: every hook is port-side, and every one is behind `pc_hub_on()` (the proofs of 7.2: the normal game
frame-, stream- and audio-identical).

**Entering** (M2's entry until M3's MULTIPLAYER > HUB): `--hub [HOST:PORT]` or `RECVX_HUB=host[:port]` (default: the Co-op
Server's host on 48400). At each title set-up `lobby_glue.c pc_title_menu_init` calls `hub_title`, which makes the hub's
room (`hub_room_set(1)`), connects (`hubc_self` with the co-op name, platform and caps; `hubc_connect`) and marks a start;
PRESS START is passed at once (`host.c pc_skip_intro_press_start`: no attract demo), and the menu's first frame
(`pc_title_mouse`) goes to mode 30, where `pc_lobby` returns "new game" (Normal). In the new game's set-up
(`system.c bhSysCallMonitor` -> `coop_glue.c pc_quick_start` -> `hub_new_game`) the stage, room, case, position,
character (Claire), costume and the empty bag are set, and BioRand's stamp, "Randomize Played as" and co-op's quick
start are skipped. The room's set-up then runs without the game's enemy, item and cast options (`enemyopt_glue.c
enemy_room_finished` returns after the extras' props; `enemy_extras_frame` off). At the hand-off after the room is in,
the player is put on a spawn point (`hub_hall_spawns`, `cheat_put_player`, height and floor set) and ENTER goes out with
our look.

**Every frame** (`hub_frame` at the hand-off in `libgraph.c`, after `coop_frame`): `hubc_tick`, the hub's events (logged;
a proposal is declined until M3 answers it), and in the hub's room: health topped up, poison cleared, a death mode
undone (nothing in the room hurts; this is the guarantee); the screen requests status/item box/map/typewriter/computer
(`cb_flg 0x64010 | 0x10000 | 0x200000 | 0x400000`) cleared before the game's next frame reads them; 15 frames outside
the hall's boxes (+ margin) put the player back on a spawn point (no pose goes out while outside; after a jump of more than 30
units our own hall is entered again, so the hub's speed check starts over at that spawn point instead of refusing every
later pose and ending the session: 50 bad poses a minute, found by the soak); our look (`my_chr()` as `HubModel`: Claire, a player
file, a catalogue entry by name, an import by `import:<source>/<id>`) announced when it changes; our pose (position,
`ay`, the motion and frame of Claire's own set, moving / in a menu) for `hubc_pose`; the ghosts of the next frame
(`hub_ghost_frame`). The game's y is up, as the hall's: the wire carries `py` as it is.

**The sandbox's hooks** (5.2, 5.2a, 5.2b):

| Rule | Where |
|---|---|
| No status/item screen, map, aiming, firing | `weapon_glue.c wpn_pad` (pad.c's last PC input step): in the hub `hub_pad` drops the status (0x4000), map (0x2000) and aim (0x10) bits (without aiming 0x100 is the action button: the props stay usable, no shot); the status button logs "the hub menu" (M3: the HUB TERMINAL); no weapon shortcuts |
| No quick knife | `knife_glue.c knife_pad` returns at once |
| No screens from scripts, triggers or tools | the `cb_flg` requests cleared at the hand-off (above) |
| No cheats, tools, windows | `cheat_glue.c cheat_frame`: every request of the F2 window and its keys refused ("Not in the hub."); `cheat_give` refuses; `pc_noclip`, `pc_unlock_held`, `pc_unlock_examine` off; `cheat_room_warp` refuses (every caller: F2, the test scenes, co-op's follow); `spawn_glue.c spawn` refuses (F2 and `RECVX_SPAWN`); `placer_frame` off; `overlay.cpp overlay_frame` closes the F2, F3, F6 and F9 windows however opened; `settings.c settings_locked`: the Cheats page locked ("Not in the hub."); PAUSE hides GAME SETUP, SPOILER LOG and CHEATS AND TOOLS |
| No co-op | `coop_glue.c coop_frame` refuses every request but STOP |
| Test aids only in a test | `cheat_frame` runs `scripted()` (the `RECVX_*` aids) in the hub only with `RECVX_HUB_TEST=1` |
| No save written | none of the above can open a save screen; the save folder is byte for byte unchanged by a hub visit (`hub_sandbox_check.sh`; recvx.key and recvx.ini change only on a first visit: the hub identity, a setting) |

**Leaving**: PAUSE > RETURN TO TITLE: at the title `hub_title` ends it (`hub_off`: LEAVE, BYE, the ghosts' models and
skeleton freed, the room no longer served). `hub_leave_for(HUB_LEAVE_TITLE | HOST | JOIN | GAME)`: presence ends and
`bhReturnTitle`; HOST / JOIN keep the session and set `hub_return` and a pending action for M4 (`hub_pending()`), GAME
(a test aid) starts a plain new game from the title as if the hub's lobby had. When a game with `hub_return` ends at the
title (any way but RETURN TO TITLE: `options_glue.c pc_options_quit_title` -> `hub_quit_done` forgets `hub_return`
for that one), `hub_title` enters the hub again. PAUSE shows RETURN TO LOBBY below RETURN TO TITLE only then
(`pause_glue.c I_LOBBY`, `hub_return_shown`), with its own question. The pause keeps the hub going (the hand-off runs).

**Ghosts** (5.3-5.5): the shared skeleton is the co-op partner's work `ply2` (co-op is off in the hub), loaded once with
Claire's model and motions (`coop_look.c coop_ghost_source`, as a partner playing Claire) and her ponytail held rigid
(its swing is one head's state). For each ghost in turn: `coop_ghost_pose` (place, `ay`, motion, frame, no blend from the
ghost before), then Claire herself (`coop_ghost_put`) or `actor_pose` + `actor_draw` of the cached model. Drawn from
`placer_glue.c placer_draw` (in `bhAllDrawModel`, after the room's objects), lit as players (`bhSetHalfLight`). The
model cache: `ACTOR_HUB` (= `ACTOR_SLOTS`) .. + `HUB_MODELS` (8) as specified, but **their Disguise works are not a static
array**: the image's `.bss` is at the end of the 256 MB window (8 more Disguises, 560 KB, did not fit below 0x40000000),
so they are made in the spawner's pool at the first model's load in the hub's room (the room has no enemies; the pool is
emptied with them at the next room's set-up, `actor_pool_reset`, and the cache notices that every frame). `actor_glue.c`
reaches the slots through `slot(who)`; the story's slots and arrays are unchanged. The costs, measured at each load
(`hub: model N in the cache`): a player file 47..606 KB of pool (the first one with the 560 KB of works), 7..13 textures,
252..282 KB of texture heap, 1,320..1,630 triangles; Alfred Ashford (catalogue) 168 KB, 17 textures, 340 KB, 2,990
triangles; the shared Claire 1,594 triangles with her ponytail and hands. A look this game lacks (an import it does not have or
hides, the Dreamcast Steve without its import, an unknown name), one that fails to load or would break the budget (8
models, 24 MB, 128 textures, 16 MB) is Claire, and is tried again after 30 s. Per frame at most 40,000 triangles for all
ghosts (`actor_model_tris`: the strips counted) and the nearest "Players Drawn" (`hub_players_drawn`) whose feet, middle
or head project into the screen (+ 60 px).

**Hands and ponytail** (fixed after M6: "hands missing, ponytail stiff"): a player file has no hand meshes, the game draws
its hands as the weapon file's pieces. The shared Claire now loads the unarmed ones (weapon 0, file 20, as a partner
with no weapon; `coop_ghost_motion_len` still refuses motions 100+), drawn in `coop_ghost_put`; a cached model without
hands of its own (a player file, a cast model) gets a character's unarmed pieces as the cutscene cast does
(`actor_cast_hands`, drawn by `actor_draw` for a hub slot; their works in the spawner's pool with the slots, 89 KB, as
`.bss` has no room); an imported model keeps its own hands (its skinned mesh) and gets none. Claire's ponytail (head
part id 1211) swings per ghost: `hub_ghost.c hair` keeps each drawn ghost's `bhObjClpn` work (history, springs,
`HAIR_WORK`, the node angles; 32 of them on the heap, 0.5 MB, by player id) and runs one `bhObjClpn` per frame from the
ghost's interpolated pose with it swapped into the shared head part (the Claire skeleton's `p2obj[2]`, a cached Claire
costume's). Before, the shared head part was drawn unswung (its bind pose: straight out behind the head). Nothing on
the wire.

**Name tags**: `Name#XXXX` (`hub_id_suffix`) above the head of each drawn ghost within 80 units, drawn with the game's
font after the 3D (`weapon_glue.c wpn_draw` -> `hub_tags_draw`): smaller (0.30..0.52) and fainter over the far half;
with a fixed camera only for ghosts in the area of the current cut (`bhCheckCutArea`: the walls and stairs between hide
the ghost, so its tag goes too); a tag that would cover a nearer one's is lifted once above it, else left out; "Nearby"
(`hub_name_tags = 1`): the nearest 4. The host of a listed game (`RF_HOSTING`) gets a small gold "Game" after its name
(M3; `tr_ctx("Game", "name tag")`, before the name in Arabic).

**Tests**: `pc/tools/hub_sandbox_check.sh` (ctest `hub_sandbox`, label disc: the disc and `unshare -rn`, else skipped)
tries every rule in game and shows each refused (`RECVX_HUB_TRY`, every game button), the aids inert without
`RECVX_HUB_TEST`, the save folder unchanged, and the way back into the hub after a game from it (`RECVX_HUB_LEAVE`,
`RECVX_TEST_TITLE`). ctest `hub_privacy` (`test_hub_client privacy`) is the IP-privacy proof of 5.2b: three clients on
three addresses with the real hub core walk, list, request, accept and hand off, invite and decline; every plaintext
the hub sends to a client (the sealed frames before sealing: `hub_server.c hub_tx_plain`, a test hook; the unsealed
ones on the wire) is scanned for the other clients' address bytes (either order, as text, with the port): none, and no
datagram goes from one client to another.

**Proofs (M2, 7.2)**: `identity_check.sh` (intro, play, door, fx, water, tour, spawn, movie) native and
`RECVX_NATIVE3D=0` against main (384820d, and again after merging main 55d4447) on i686 and x86_64, and i686 against
x86_64: every frame, stream and sample identical. The all-scenes sweep (541 scenes; vanilla, cast + imports, extra
enemies; i686 and x86_64): every scene's result the same as the baselines' (the stuck, battle-game, not-reached and
time-out scenes and the cast config's one crash, scene 519, are main's too). 30 minutes in the hub with 16 and with 31
fake players (32 in the hall) on i686 and x86_64, walking, put on another spawn point every 10 s, the status button now
and then: alive, no crash, no session lost; memory flat (i686 about 330..380 MB, x86_64 390..440 MB; a run under heavy
outside load held more, once, for its render queue). ctest (all, and the network tests in a namespace) on i686 and
x86_64; `hub_sandbox_check.sh` on both. Windows i686/x64 and the Android arm64 debug APK build. Not done: the tablet (it
cannot reach a hub on this machine, the network tests stay in a namespace, and there is no offline ghost mode: M5). The
soak found one bug, fixed: after the out-of-hall respawn the hub refused every pose and ended the session.

### 5.14 As built (M3): the screens

`pc/glue/hub_menu.c` (the pages), `pc/glue/hub_glue.c` (opening them, proposals, notes, texts), `pause_glue.c` (their
host), `lobby_glue.c` (MULTIPLAYER > HUB, Listing), `hub_client.c` (`hubc_halls_cap`, the fakes' test aids). Every change
outside the hub is behind `pc_hub_on()` or shows only with a hub session (the PAUSE rows), so the game without the hub is
the same (the proofs below).

**Where the screens live (deviation from 5.6).** Not a takeover in the spoiler log's way but **pages of PAUSE** (the
game's OPTION task in a game, drawn in level 0's place): PAUSE already drives the gamepad, the keyboard, the mouse and the
touch pad (a virtual gamepad plus taps as the mouse), has its button bar, its RTL mirroring and the SETTINGS row screen at
level 4 (the terminal's CO-OP is `ui_rows_only(MC_COOP)` there, as the lobby's). OPTION does not stop the hub: `hub_frame`
runs at every hand-off, and in OPTION our pose goes on standing with `HUB_PF_MENU` (else the hub would stop listing us
after 5 s), our look is announced at once. The world is not drawn behind the pages (OPTION has pushed the room's textures;
PAUSE shows the darkened OPTION picture, as everywhere). Opening: `hub_menu_request(page)` remembers the page and `hub_pad`
presses OPTION's button (pad bit 0x8000, every other frame until OPTION opened, at most 3 s), `pc_new_menu_entry` takes it
(`hub_menu_take`). Only with the new menu (Menu Style Legacy's OPTION has no such pages; the hub is entered there only by
`--hub`). Leaving the hub from a page (CREATE GAME) waits for OPTION to close: `hub_leave_later`, done at the next
hand-off in play (`bhReturnTitle` inside OPTION broke its drawing: a crash found by the `create` run).

| Opened by | Page |
|---|---|
| the terminal (`HUB_PROP_TERMINAL`, `extras_glue.c hub_prop_used` -> `hub_prop_open`), the status button (`hub_pad`, 0x4000), PAUSE > HUB | HUB TERMINAL (from PAUSE: BACK returns to PAUSE, else it closes) |
| the locker (`HUB_PROP_LOCKER`) | CHARACTER MODEL |
| the action button facing a ghost within 12 units, +-45 degrees (`ghost_faced`; the game's forward is (-sin ay, -cos ay)) | that player's page (CANCEL closes). A prop in front wins: the press goes on to the room, and the ghost's menu opens only when no prop took it within 3 frames (`hub_sandbox_check.sh` walks to the terminal among 31 ghosts) |
| an incoming proposal (`HUBE_PROPOSAL` in the hub) | INVITES with the prompt over it (also when PAUSE is already up; at level 4 it waits for PAUSE) |
| PAUSE > CO-OP > REQUESTS (only while a proposal waits: hosting a Public game outside the hub, M4) | INVITES |

**The pages** (rows: hm_row; menu pages in PAUSE's rows with the right panel, list pages over the whole width, 22 px rows,
scrolling, a scroll bar):

* **HUB TERMINAL**: CREATE GAME, PUBLIC GAMES, INVITES (the waiting count), HALLS ("Hall 1"), PLAYERS, SETTINGS, CLOSE /
  BACK; the panel: the hall, the players in it, the waiting invites and requests, our own request.
* **CREATE GAME** (M3; changed in M6: 5.17): Listing (Private / Public; Public clears a room password: "Public games have no password."), CREATE:
  `hub_leave_later(HUB_LEAVE_HOST)`; at the title `pc_title_mouse` sees `hub_pending() == HUB_LEAVE_HOST` and opens
  MULTIPLAYER's lobby hosting at once (HOST GAME's path, `nm_hub_host`), Listing as chosen. (This is the first half of
  M4's "title pending actions"; publishing the Public game is M4's.)
* **PUBLIC GAMES**: "Page 1/3" (Left / Right, L1 / R1: `hubc_list(page)`; refreshed on opening, on a page change and every
  10 s), then the page's games: `Name#XXXX` and the setup in the viewer's language ("Easy, BioRand, 2 changes, Extra
  Enemies 1, Enemy Randomizer: Mild"; an unknown value "?"); the help line the host's system, build, players and In lobby /
  In game. Muted and hidden hosts' games are left out; a BioRand game this build cannot generate (Android) and another
  `COOP_VERSION` are greyed with their reason. A game: "Do you really want to join Name#XXXX's lobby?" (NO first), YES:
  `hub_ask_join` -> `hubc_propose_join`, the note "Waiting for Name#XXXX...". The compatibility filter is the hub's (3.7:
  only equal `COOP_VERSION` / `RDV_VERSION`) plus these.
* **INVITES**: the incoming ones ("Invite, 52 s left" / "Join request, ...": a row opens the prompt) and our own ("Waiting
  for ...", Confirm: CANCEL, `hubc_cancel`). "No invites or requests." when empty.
* **HALLS**: `hubc_halls_req` on opening and every 2 s; "Hall 2: 30/32" (`hubc_halls_cap`: the HALLS' capacity, new in
  `hub_client.h`), ours "You are here", full or closing ones greyed "Full". (M6: NEW HALL is gone, players no longer open
  halls, 2.4; the page lists the open halls and switches between them.) A choice: `hub_switch_hall` -> `hubc_enter(hall, our look)`; at its INSTANCE we are put on a spawn point of
  the new hall (its speed check starts there, 2.4); refusals as notes ("You can change halls again in 6 s.", "This hall is
  full."; "No new hall can open now." only answered to an older game's NEW HALL).
* **PLAYERS**: the hall's roster without us: `Name#XXXX`, the look (a player file's name, a catalogue entry's or an
  import's key, else Claire), "Game" for a host, "other game version", Muted / Hidden; a row opens the player's page.
* **A player's page**: INVITE (`hub_invite_player`), MUTE / UNMUTE, HIDE / UNHIDE (`hub_set_mark`; HIDE also mutes; the
  lists are recvx.ini's `hub_mute` / `hub_hide`); the panel: name, look, hosting, version, marks.
* **SETTINGS**: CO-OP (SETTINGS > CO-OP alone), Players Drawn (4 / 8 / 16 / 32, `hub_players_drawn`), Name Tags (On /
  Nearby / Off, `hub_name_tags`), Muted and hidden players (a list: Confirm unmutes and unhides), GAME SETUP and BIORAND
  ("Opens with Create Game.": they go to CREATE GAME). Players Drawn and Name Tags are the hub's own rows (written with
  `settings_save_later`), not rows of the settings table: no other screen changes.
* **CHARACTER MODEL** (the locker): Your Look, the Character Model setting (Claire's Model with separate looks) stepped
  with Left / Right as the pause menu's look rows step it (the 3D picker needs the title's mode 30); our player wears it at
  once and MODEL goes out at once (`own_look`, also in OPTION). The setting is saved as usual (5.2a: a setting, not a save).
  As built (M6): the title's 3D look picker over PAUSE (`lobby_glue.c pc_hub_look_*`: the list, the games' check boxes,
  imports shown / hidden, pages; mouse, touch, keys), its preview in display slot 1 (co-op's, free in the hub; slot 0 is
  our own look) with the scene's screen, aspect, 3D flags and lights put back after it, released on confirm, cancel, the
  pause closing and a texture release; browsing changes nothing in the room and sends nothing; confirm sets the
  Character Model setting and MODEL goes out once, cancel changes nothing. `own_look` sends at most one MODEL every 3 s
  (the last look wins), and the hub has a MODEL budget of its own (3.6). ctest `hub_locker` (`hub_locker_check.sh`).
* **Prompts** (5.8): ACCEPT / DECLINE / MUTE with DECLINE chosen first, the setup and "52 s left", "+2 more"; ACCEPT on an
  invite asks "Do you really want to join Name#XXXX [1A2B-3C4D]'s lobby?" (NO first; NO declines; the long fingerprint of
  3.4 here and in the prompt's own line); Cancel closes the dialog (the
  proposal stays under INVITES until it times out). A prompt that opened PAUSE closes it when answered. MUTE declines and
  mutes. Queue: 8 (more are declined at once); a proposal ends with its CLOSED, else 5 s after its 60 s.
* **The note line**: refusals and answers ("Ann#AB12 declined.", "That game is gone.", the `HUB_E_*` texts of 3.10, all in
  `hub_error_text`) on the pages above the help, and in play at the top for 5 s (`hub_prompt_draw`).
* **The apostrophe**: the game font's `'` sits at the left of a whole cell ("Ann' s"); the hub's texts draw it with a
  narrow advance (`pc_ui_tight_apos`, `lobby_glue.c`), the other menus are unchanged.

**MULTIPLAYER > HUB** (5.1): the first row of the new MULTIPLAYER ("Meet other players, find and create games."). Without a
co-op server: "Choose a co-op server first." `hub_start` (`hub_enter`), then "Connecting to the hub..." with CANCEL
(`hub_cancel`); connected (`hub_ready`): the hub's game starts as the title's new game (`pc_lobby` returns 2); failed: the
error's text on the help line (10 s without a reply: "No reply from the hub server."). **Listing** (5.9): a value row of the
host's lobby after Room Password: Private by default (HOST GAME sets it, not saved), Public locked without a server room
("Public games need a co-op server."), Public clears the room password (the room opens again), a password typed makes it
Private. A Public listing is for one co-op session: when it ends (hosting stops, our game in the hub not open) it is
Private again (`broker`, "the co-op session ended: Private again"), so a later game hosted another way is never listed.

**Not specified, not built**: a Report row (no reporting in v1: moderation is local mute / hide and the operator's ban).

**TODO(M4)** (done in M4, 5.15): accepting a join request to our listed game sends the handoff from the lobby
(`hubc_handoff(pid, room, password)`); an accepted invite of ours leaves for the host's lobby (Private) and hands off once
the room code exists; a `HUBE_HANDOFF` leaves for the title's JOIN with that code ("From the hub"); publishing from the
lobby and in game; outside the hub the prompts as the lobby's row above START GAME and a toast in game (PAUSE > CO-OP >
REQUESTS is in); CLOSE LOBBY back into the hub.

**Test aids**: `RECVX_HUB_FAKE_ACT` (fakes publish games, invite us), `RECVX_HUB_FAKE_ANSWER` (they accept or decline our
invites), `RECVX_HUB_FAKE_STILL` (they stand on their spawn points), docs/ARCHITECTURE.md. The screen tours of M3 (each a
local `recvx-hub` under `unshare -rn`): terminal, prompt, decline (and mute), locker, ghost, status (and halls), mp
(MULTIPLAYER > HUB), mpfail (no hub answering), create (CREATE GAME to the host's lobby), tags, inputs (the keyboard's
Down / Return / Escape, `RECVX_MENU_MOUSE` clicks, `RECVX_TOUCH_SCRIPT` taps on the pages: it found the pages' clicks used
up by PAUSE's own mouse take, fixed); the terminal and prompt tours in all eleven languages (Arabic mirrored).

**Proofs (M3, 7.2)**, after merging main 95e6b08, against main's build: `identity_check.sh` (intro, play, door, fx, water,
tour, spawn, movie) native and `RECVX_NATIVE3D=0` on i686, native on x86_64, and i686 against x86_64: every frame, stream
and sample identical. `layout_check.sh` MENU=legacy and MENU=new: 0 differ; `screens_check.sh` MENU=new, MENU=legacy and
MENU=new in Arabic (`language = ar`, the imported languages): 0 differ (the legacy menus and the game's screens are
unchanged; the new MULTIPLAYER page and the host's lobby differ by design: the HUB and Listing rows). ctest `menu_tr`
(now reading `hub_menu.c` and `hub_glue.c`) and `lang`; ctest all on i686 and x86_64 and the network tests in a namespace;
`hub_sandbox_check.sh` 21/21 on both (its walk among 31 ghosts now opens the terminal: a prop wins over a ghost's menu).
`hub_sandbox` made robust under a parallel ctest: its games end at a frame (`RECVX_EXIT_FRAME`), the clock is only a net,
and it runs alone (`RUN_SERIAL`). Windows i686 and x64 and the Android arm64 debug APK build. Not done: the tablet (as M2:
no hub reachable from it here); touch was driven by the desktop's touch simulation. No shared game logic changed (every
change is behind `pc_hub_on()` or a hub session), so no all-scenes sweep.

### 5.15 As built (M4): join, invite, listing, the way back

`pc/glue/hub_glue.c` (the brokering at every hand-off, `broker`), `lobby_glue.c` (the title's pending actions, the
request row, the way back), `coop_glue.c` (one socket), `setup_glue.c setup_hub` (`HubSetup`), `hub_menu.c` (the toast).
Nothing of it runs without a hub session, so the game without the hub is the same (the proofs below). Co-op protocol 63,
the rendezvous protocol and `HUB_VERSION` are unchanged.

**The session outside the hub** (5.1): `session_frame` keeps it while we are in the hub, while a game of ours is Public
(`pub_want`: hosting, Listing Public, a co-op server room, no password; outside the hub it connects for that, again every
15 s while the hub does not answer), while a proposal we host waits for its handoffs, and while our accepted proposal
waits for the host's room; 3 s with none of these and it closes ("hub: nothing to broker"). The guest closes it once it is
in the host's lobby (the hub then closes the proposal for both with ACCEPT).

**One socket**: net.c has one UDP socket. While a co-op session runs, its receive loop hands every datagram from the hub's
address with the hub's magic to `hubc_input` first (`coop_glue.c receive`); the hub client reads the socket only while
co-op is off (`hubc_own_socket`), and opens one when co-op's end closed it. Hosting binds the co-op port: the hub sees
that as a NAT rebinding of the session (3.5) and answers there.

**Host side** (3.8 step 4): a join request accepted (the hub's prompt, the lobby's row, PAUSE > CO-OP > REQUESTS) or our
invite accepted adds the proposal to `gives` (4); at each hand-off, once we host and the co-op server gave a room code,
`hubc_handoff(pid, g_coop.room, g_coop.password)` seals it for the guest. When the room code changes (the server lost the
room: "Opening a new one"), the same proposal gets the new code (the **re-handoff**); a proposal leaves `gives` with its
CLOSED or 125 s after its last handoff. An entry is bound to the co-op session it was accepted for (`gives_frame`, every
frame): once we hosted for it (or handed it a code) and hosting stops (the lobby closed, the game over), it goes ("its
co-op session ended"; our own accepted invite is cancelled at the hub, a join request ends with the hub's
`handoff_timeout`), so a later game's room code and password are never sealed to a guest accepted for an earlier one
(`hub_check.sh` case S). An accepted invite in the hub: Listing Private, `hub_leave_later(HUB_LEAVE_HOST)`,
and the title opens the lobby hosting (`hub_pending`, `nm_hub_host` 1).

**Guest side**: a `HUBE_HANDOFF` for our proposal is kept (`got`: the code and the password, the newest wins). In the hub
we leave for `HUB_LEAVE_JOIN` (the hub's pages close themselves, `hub_leaving`); the title opens MULTIPLAYER's JOIN page
(`nm_hub_host` 2) and the lobby takes the code (`hub_join_take`, once): `g_coop.join` and `g_coop.password` set, the
code row shows "From the hub", JOIN as if typed. The typed `coop_join` comes back once the join took the code (a handed
code is never written to recvx.ini); the password is never saved anyway. A newer code while joining (or after a failed
join, back in the hub) is joined again.

**Listing** (3.7, 5.9): `host_frame` publishes while `pub_want` and the room code exists: `setup_hub` (Game Type,
Difficulty, Start From, the changes counted as the lobby's GAME SETUP box counts them, the session's `opts`/`opts2`,
extra enemies, randomizer variety, cutscene cast, BioRand seed), `used` 2 while a partner is in (the hub unlists a full
game), `state` 1 in game. Private, a password (typed: Listing goes Private, 5.9), CLOSE LOBBY or the session's end
unpublishes. A refusal (PUBLISHED with an error) shows its text and is not retried until the conditions change.
Compatibility is the hub's filter (equal `COOP_VERSION` and `RDV_VERSION`, 3.7); `hub_check.sh` watches with a viewer of
another version, which never sees a game.

**Requests outside the hub** (5.8): the host's lobby shows **REQUESTS** (`NR_REQ`, the oldest's `Name#XXXX`) above START
GAME; Confirm opens ACCEPT / DECLINE / MUTE (DECLINE first; `pc_ui_dialog_btns`). In a game the note "Name#XXXX asks to
join your game." with a line "PAUSE, CO-OP, REQUESTS" under it (a menu path as the helps write it; `hub_prompt_draw` now also outside the
hub, drawn only while a hub session has a fresh note). An invite to a player who hosts outside the hub is declined by its
game at once (no game is left for another).

**Back into the hub** (5.1, 5.10, D6): `hub_back(why)` when a lobby that came from the hub ends (CLOSE LOBBY, a guest's
LEAVE, the session's end: the host closed it, a failed join with its reason) and `hub_title` after a game from the hub
(any end but RETURN TO TITLE); both set `hub.back`, and the title enters the hub once co-op is off (`hub_title_go`), the
reason as the hub's note.

**Test aids** (with `RECVX_HUB_TEST=1`; ARCHITECTURE.md): `RECVX_HUB_DO` (ask, invite, create, createpub, cancel, terminal, locker at a hub
frame), `RECVX_HUB_MENU` (the terminal or locker closes after F frames), `RECVX_HUB_ANSWER` (accept / decline / mute / none, after ms), `RECVX_HUB_HOLD` (hold a handoff), `RECVX_HUB_LOBBY`
(start, solo, close, pw, leave in the lobby), "test: hub peers WHEN (own port N): ..." (every address this game exchanged
a datagram with so far, `net.c net_peers_track`), "test: hub handed our room" / "test: hub room handed". `recvx-hub-client
HOST list SECS [COOP_VERSION]`: a viewer of the public list.

**Tests**: `pc/tools/hub_check.sh` (ctest `hub_check`, label disc, alone), each case in its own namespace with a local
`recvx-hub` and `recvx-server`, two games, Connection Automatic: J (a request accepted, both in 0/0), D (declined), T
(timeout), I (an invite: A's Private lobby, never listed; CLOSE LOBBY takes both back), R (the re-handoff after a restart
of the co-op server lost A's room; B joins the new code), L (B's LEAVE back into the hub, A listed again, A's game in
progress listed "game 1/2", its end back into the hub), G (in game: B's game ends, B back in the hub, A's game listed again
with its free place; A's end), P (a password unlists for good); in every case another version's viewer sees nothing; in
the joins no pointer on the wire (`RECVX_COOP_PTRSCAN`) and, up to the acceptance, no address but the hub's and the
co-op server's in either game (the IP privacy of 5.2b end to end; the wire scan is ctest `hub_privacy`). `RECVX_BIN2`
runs B on another build: i686 against x86_64 both ways is the crossplay through the hub.

**Proofs (M4, 7.2)**, against main's build (0aa0ee0): `identity_check.sh` (intro, play, door, fx, water, tour, spawn, movie)
native and `RECVX_NATIVE3D=0` on i686, native on x86_64, and i686 against x86_64: every frame, stream and sample identical.
`layout_check.sh` and `screens_check.sh` (MENU=legacy and new): 0 differ. `hub_check.sh` all cases (J D T I R L G P): every
check passed on i686, and as crossplay with B on x86_64 (A i686) and B on i686 (A x86_64); a join with B on arm64 under qemu
(the J case by `pair.sh`, the arm64 cross build): B asked, joined A's lobby and A's game in 0/0, "the partner plays on Linux
arm64", no pointer on the wire. Every `coop_*_check.sh` (13, `coop_crossplay_check` with an x86_64 guest) passes as
before. ctest on i686 (77) and x86_64 (78, with `hub_check` and `hub_sandbox` and the disc) and the network tests in a
namespace on both; `menu_tr` and `lang` with the new row ("From the hub"). Windows i686 and x64 and the Android arm64 debug
APK build. No shared game logic changed (every change runs only with a hub session or a lobby from the hub; the co-op
receive loop hands on datagrams with the hub's magic from the hub's address only), so no all-scenes sweep. Not done: the
tablet and Windows runs (as before: not run here).

**Deviations from 5.8**: the host's lobby row's dialog is ACCEPT / DECLINE / MUTE as in the hub (no time left shown); the
in-game toast names the path "PAUSE, CO-OP, REQUESTS" (the font has no '>'). Invites to a player who hosts outside the hub
are declined by its game (not specified).

### 5.16 As built (M5): keys, docs, the tablet

* **Dropped from M5** (user, 2026-12-13): own textures and the RPD hall; the hub keeps the repaired retail hall RM_1900
  (6.2a), the recreation stays parked (6.8).
* **Keys in one place, the server manager** (2.7, 3.3): `key_index`, `recvx-hub --keys` / `--new-key`, the reload that
  reads the key file again, strict pins (`hub_pin_ok`), the ban salt; the manager's Keys card (both keys, next key,
  switch, Export pins, backup and restore). No real key is in the repository: the pin tables stay zero until the release
  that ships the hub (7.5).
* **Docs** as built: this file, [COOP.md](COOP.md) (privacy, pins), [SERVER.md](SERVER.md) (deploy steps on the official
  hosts), [USER_GUIDE.md](USER_GUIDE.md) (privacy: no addresses in the hub, the address after an acceptance as in
  today's co-op, mute / hide / ban, which hub is real), [ANDROID.md](ANDROID.md) (the hub by touch, Players Drawn 8,
  the room file it keeps), CHANGELOG (Unreleased > Changes: the hub, the lobby's Listing).
* **The tablet** (Xiaomi Redmi Pad Pro, Snapdragon 7s Gen 2, `Adreno (TM) 710 / OpenGL ES 3.2 V@0615.98`, the M5
  debug APK, 120 Hz, internal 2x 1536x1024, Smoother Motion on): planned against a `recvx-hub` and `recvx-server` on the
  development machine's LAN address with 16 fake players from a PC game. The tablet reached the machine (ICMP) but none
  of its UDP datagrams arrived (the hub counted no HELLO; the game: "No reply from the hub server."): the machine's
  firewall takes only established traffic, ICMP and SSH, and was not changed. So the hub with ghosts, the tablet's
  perf gate with 16 ghosts and a PC-tablet join stay open (they need UDP 48400 and 47141 open towards the test
  machine, or a test hub on the internet). (The desktop gate with 16 ghosts passed on an idle machine: 6.7.) What ran: the hub room on the tablet without a hub (it stays playable,
  the HUB TERMINAL shows "No reply from the hub server."): 25 perf reports of 5 s, game 29.5..30.1 fps (no late
  game frame: vblank lateness at most 1.9 ms), GPU 5.8..11.4 ms a frame, render exec 6.2..18.8 ms a frame (5 s means); and touch on the
  hub's screens: START (Inventory) opens the HUB TERMINAL, a tap on SETTINGS opens its page (Players Drawn, Name Tags,
  Muted and hidden players, GAME SETUP, BIORAND), BACK returns, CLOSE closes. Seen there: the touch buttons stay drawn
  over the pages (as over PAUSE), and the help line shows keyboard key caps (Enter, Esc) after taps. Android keeps
  Players Drawn 8 (5.11) until the tablet is measured with ghosts.
* The tablet's files: its `recvx.ini` was replaced by a copy with the LAN co-op server for the run and the original
  put back, as `recvx.log` and `recvx-crash.log`; the room file the hub made (`mods/import/hub/RM_1900.hub`) and its
  folders were removed; the app folder's hash list equals the one before, and the previously installed APK was
  installed again (same SHA-256).

### 5.17 As built (M6): the host stays in the hub; the CREATE GAME bounce

**The bug** (user, M5's build): CREATE GAME in the terminal threw the player to the title, then "something clicked
through" and the player was back in the hub. Two causes, reproduced headless with the user's settings (Co-op Server
Custom 127.0.0.1, Connection Via Server, `coop_port` 7141) and a local `recvx-hub` and `recvx-server`:
* the title stopped at PRESS START: `hub_title_waiting` (which lets `host.c pc_skip_intro_press_start` pass it) covered
  the hub's own start and the way back, not a pending host lobby or join; `--skip-intro`'s one pass was spent at boot
  (the M3/M4 tests entered by `RECVX_HUB` at boot, so their first title still had it: the tests passed). The hub's
  session closed there after 3 s ("nothing to broker": a pending action was no reason to keep it), and an idle title
  ran its attract demo;
* past it, the lobby could not host: the user's co-op port is the port of the co-op server on the same machine ("Port
  7141 is in use"); the session ended, `nm_frame` sent the lobby from the hub back into the hub (`hub_back`), and the
  reason was a hub note set at the title whose 5 s ran out while the hub's room loaded.

Fixed: the title passes PRESS START for a pending `HUB_LEAVE_HOST` / `HUB_LEAVE_JOIN` too (no synthetic press: the same
skip as the hub's own start, so nothing leaks into the next screen; a normal start and RETURN TO TITLE outside the hub
still show PRESS START), a pending action keeps the session, a host whose hosting failed stays on MULTIPLAYER with the
reason (HOST GAME tries again, an accepted guest still waits for the room; BACK and the BACK row go into the hub,
`hub_back`), and the reason for coming back into the hub (a failed join) is shown once we stand in the hub.

**The host stays in the hub** (user): CREATE GAME no longer leaves. Its page (`hub_menu.c HP_CREATE`):

| Row | |
|---|---|
| Listing | Public / Private (Public needs a co-op server: "Public games need a co-op server.") |
| GAME SETUP | the next game's setup ("Normal, 3 changes"): the pause's row screen at level 4 in the new context `SC_HUB` (`setup_glue.c setup_hub_open`): the host's lobby's rows and values (they live where the lobby's do, so the lobby that opens later starts with them; Game Type starts as the lobby rule BIORAND, the last used, at each hub entry); START GAME is not there; CHECK FOR UPDATES and PASTE SEED STRING say "Opens in your lobby." (their dialogs and the clipboard's answer are the title's); OVERVIEW says "BioRand: generates in your lobby at START GAME (about 20 s)." |
| BIORAND | BioRand's category of the same (Off / Ready / Generates in your lobby) |
| CREATE | `hub_game(1)`: our game is open, we stay ("Your game is listed. You stay in the hub until you accept a request.") |
| (open) a state line, CANCEL GAME | "Listed: waiting for requests." / "Open: invite players under PLAYERS."; CANCEL GAME: `hub_game(0)`, unlisted |
| OPEN LOBBY | the lobby at once (`hub_leave_later(HUB_LEAVE_HOST)`: CREATE before M6), to generate BioRand, start alone or share the code |

SETTINGS' GAME SETUP and BIORAND open the same screen. The terminal's CREATE GAME row shows Listed / Open, its panel
the game's state.

**Listing without a room** (protocol): a PUBLISH carries the setup, versions and `used`/`max`/`state`, never a room code
(3.7), and the hub's `on_publish` needs only a live session; the room code goes only into the HANDOFF after an
acceptance (3.8). So a game listed from the hub fits the existing messages: no server change, `HUB_VERSION` stays 1,
co-op protocol 63 and the rendezvous protocol unchanged. `hub_glue.c host_frame` publishes while `hub.game` and Listing
Public (`state` 0, "In lobby": a game waiting to start; `used` 1), on the way through the title and in the lobby until
its room code exists; then the lobby's own listing (`pub_want`) goes on in the same session, so the listing and its
`game_id` stay. An invite from a host with a listed game carries its setup (the hub's `PROPOSAL_IN` flag 1, as M1a
built it).

**Flows** (`hub_glue.c`):
* a join request to our listed game: the prompt (5.8) in the hub. DECLINE / MUTE: we stay, still listed. ACCEPT:
  `give_add(pid)` and `hub_leave_later(HUB_LEAVE_HOST)`: the title (no stop at PRESS START) opens the host's lobby,
  `nm_hub_host` keeps the hub's Game Type and Listing, it hosts, and at its room code `host_frame` hands the room to the
  guest (M4's path, as for an accepted invite); the guest waits in the hub ("Waiting for Ann#AB12's game...") and joins;
* our invite accepted while our game is open: the same, Listing as the game's (not forced Private);
* an invite to us accepted (we join another game) or a handoff for our own request: our game ends (unlisted);
* leaving the hub (RETURN TO TITLE, a join) ends it; a hub restart ends proposals as before (the listing is published
  again with the session).
* hosting fails in the lobby after an acceptance: MULTIPLAYER shows the reason, the game is still open (listed until
  BACK into the hub, where it stays listed, or HOST GAME again; the guest's proposal waits for the room until
  `handoff_timeout`).

**Tests**: `hub_check.sh` (every case's A now stays in the hub until it accepts: checked in order, "our game in the hub
opened (Public)", "our game is listed", the request, the acceptance, "leaving for a game we host"); D: declined, A still
in the hub and listed, then CANCEL GAME (`RECVX_HUB_DO ...:uncreate`) unlists it; V: A's listed game invites B, B's
prompt has the setup, A's lobby opens Public, B joins; Z: the user's bug, A's co-op port is the co-op server's: A stays
on MULTIPLAYER with "Port 47141 is in use", no way back into the hub; every way through the title (to the host's lobby,
to the join, back into the hub) reaches the next screen within 4 s (no PRESS START stop). P uses OPEN LOBBY
(`lobbypub`). Test aids: `create`/`createpub` open the game in the hub, `uncreate`, `lobby`/`lobbypub` (OPEN LOBBY).
A prompt page that opened itself now also closes when its proposal ended elsewhere (a test aid's answer, a timeout).

**Invites that did not land** (a user report on one machine: an invite never showed, the inviter waited): the client
answers every KEEPALIVE of the hub with one at its next tick (3.5: a game posing at every tick, 15 frames a second or
slower or in bursts, never echoed the path validation's probe, so a session whose address changed stayed at the old one
and its PROPOSAL_IN went there; test_hub_client `t_rebind_posing`, frames of 16..100 ms); a proposal to a session whose
queue is full is BUSY at once and a proposer's RESULT is never dropped (test_hub_server `test_full_queue`); the in-hub
prompt is asked for again until it opened once (5.8). hub_check.sh cases N (invites both ways with cancels and
time-outs, B walking, in the terminal, in the locker), X (three invites accepted, the lobby closed each time), Y (both
hosted once first), W (A's Public game played, then an invite); `HUB_LIMITS=` runs them with the hub's default limits.

**Proofs (M6, 7.2)**, with the halls policy (2.4) and the locker's picker (5.14) merged, against main's build (396a632):
`identity_check.sh` (intro, play, door, fx, water, tour, spawn, movie) native and `RECVX_NATIVE3D=0` on i686 and i686
against x86_64: every frame, stream and sample identical. `hub_check.sh` all cases (J D T I R L G P V Z): 98 checks ok
on i686 and as crossplay (A i686, B x86_64). Every `coop_*_check.sh` passes (`coop_crossplay_check` once flagged "pointer
on the wire" in an EV_ESTATE word of a Zombie while four checks and other agents' runs loaded the machine; alone, with
this build and with main's, it passes: the scan's heuristic, not a change of this work). ctest on i686 and x86_64
(`hub_sandbox` 21/21, `hub_locker`, `hub` with `test_models`, `menu_tr`, `lang`) and the network tests in a namespace;
`layout_check.sh` and `screens_check.sh` (MENU=new and legacy): 0 differ. Windows i686 and x64 and the Android arm64 debug
APK build. The UI flow by scripted input (terminal, CREATE GAME, GAME SETUP, CREATE, a request, ACCEPT, the lobby with
the guest in it): `shots/M6/m6_*.png`. No shared game logic changed (everything runs in the hub, with a hub session or
in a lobby from the hub), so no all-scenes sweep.

## 6. The hub room

### 6.1 What it is

**RM_1900: a copy of the retail Antarctic mansion hall RM_5820** (stage 5, room 82, case 0: the hall of the Ashford
residence in the Antarctic base where Alexia's first form is fought; its enemy records are Alexia's first form, id
12, and two scene actors), made at each hub entry from the player's own disc and served as stage 1, room 90 (user,
after M0: the hub uses this retail room; our own recreation of the RPD hall is parked, 6.8), **repaired** to an intact
hall (6.2a): 140 x 120 units of marble floor, the main staircase in the middle up to a landing (y 32), side stairs on
both sides up to the gallery (y 44: the wings and the bridge across the hall), all usable both ways. Two props stand
against the side walls of the ground floor: the **terminal**
(the HUB TERMINAL, 5.6) and the **locker** (the look select). The room's cameras (9 fixed cuts), its lights (where they
are, their colours, which cut shows which) and lasting effects stay; their levels are retouched into a lit, warm lobby
(6.2b); the save room theme plays.

### 6.2 Room id, the copy, sound, music

* **Why a copy under its own number** (and not the retail room 5/82 with hub hooks): the story's RM_5820 is never
  touched (the copy is served only in hub mode, from memory), and nothing the game or the port keys by stage 5 room
  82 sees the hub: saves and co-op (room checks, partner inventories), the cast swaps and voices, the enemy options'
  rooms, BioRand packs (a pack's RM_5820 is not used either: the copy is made from the disc's file), the HD census.
  The audit of stage 1 room 90 (M1c, 7.3) found no special case: the per-room tables (view clip, clip volume,
  background colour) have no entry for room 90 and none for 5/82 outside event cameras, so the copy draws as the
  retail room does; the one 5/82 special case in the C code (`effsub1b.c` effect 136, Alexia's afterimage) belongs to
  the fight. The map is unsafe for 1/90 (5.2: no map in the hub). RM_1900 is free on the disc (stage 1 uses 1000..1140);
  the RPD-hall recreation of M1c (6.8) also used it, the parked tools still do.
* **The copy** (`pc/src/host/hub_room.c`, at hub entry, about 20 ms; `hub_room_set(1)`): the disc's RM_5820 is read and
  expanded (`actor_room_file`: the disc's files, never the mods folder's), copied and changed in place (record and
  script bytes only, no section moves; `hub_room_patch`, ctest `hub_room`):
  * entry script `scd0` replaced: `BgmOn2 3`, `InitModelSet` hiding every enemy and item record, `End` (the room's
    own sets story flags, starts events 11 and 14 and a cutscene: none of it runs);
  * frame script `scd1`: `End`;
  * every trigger but stairs and steps off (the room's examine texts, events and its pickup);
  * the effects any of the room's scripts switch (`EffDispSet`: the fight's blood and debris, 91 of 195 records) are
    hidden at the room's set-up; the ones no script touches (its lasting look) stay;
  * its enemies marked dead at set-up (`stflg 0x1000000`, as a killed enemy on revisit), so neither drawn nor run.
  Then wrapped as an all-literal PRS stream (`pc_prs_pack_literals`) and given to the loader for `RM_1900.RDX` by
  `adx.c` from memory. A disc whose RM_5820 cannot be read or changed: the hub does not open (`hub_room_error`).
* **The repair** (6.2a) runs first, then the changes above.
* **Saved once** (as built, M2, the user's wish): the result is kept beside the imports, `<import dir>/hub/RM_1900.hub`
  (`import_base_dir()`: the ini's `import_dir`, else `<mods>/import`; so with `RECOMPLAUNCHER_DATA` and on Android where the
  imports are), made on the player's machine only. A 300-byte header (`"RVXHUBRM"`, the build `HUB_ROOM_BUILD`, the source's size
  and FNV-1a 64 hash, the content's size and MAC, the hidden effects and the repair flag), then the changed room file as
  expanded. The MAC is BLAKE2b keyed with this install's secret (derived from `hub_identity`'s seed, drawn here when there
  is none yet) over the header and the room: a file someone shares or crafts never checks, so only a room this game made
  reaches the retail loader (build 4). At hub entry the disc's RM_5820 is read as before and the saved copy used only
  when the build and the source match and the MAC checks; an older build, another disc, a short or damaged file: made again and the file
  replaced (`pc_save_file`: a temporary file renamed over it). A folder that cannot be written: made in memory each run.
  `HUB_ROOM_BUILD` (`hub_room.c`) is bumped whenever `hub_room_patch` / `hub_room_repair` change what they make (not
  `import_versions[]`: the hub is not an import source and needs no IMPORT question). Tests: ctest `hub_room` (saved, loaded,
  refused when of another build or source, short, damaged; a folder that cannot be made) and `hub_sandbox_check.sh` (the
  first start saves, the next loads; a data folder that cannot be written). The gain is small (the reading and hashing of
  the source stay: about 35 ms instead of 50 at the first hub entry of a run).
* The copy is served only while the hub is on (`hub_room_set`, M2 calls it at hub entry and with 0 at its exit); a
  user's `mods/RM_1900.RDX` is never shadowed outside hub mode and never used by it. Test aid until M2:
  `RECVX_HUB_ROOM=1` serves it when the game asks (teleport `1:1:90:0`).
* Sound bank: SPQ key **1080** (RM_1080's: the save room's sounds; key 1900 is aliased while the hub is on). Music:
  `BgmOn2` **track 3** (the save room theme) from the replaced entry script. No ambient sound effects of our own.
* Entry positions: the room's own five (0: 70, 110 facing -z). The hub places each player on a spawn point (6.4) after
  the room is in (M2: as `RECVX_WARP` / `cheat_put_player`).

### 6.2a The repair of the hall

RM_5820 shows the hall after the fight (no intact variant exists: RM_9320/9321 have the same room model and masks):
debris on the floor, a broken pillar, the east gallery's floor, rails and side stair broken, the main stairs closed by
a wall. The hall is mirror-symmetric about x = 70, so the copy is repaired from its intact west side (user's choice),
in place, for the disc's exact file only (size 6,516,600 and its FNV-1a hash; another file keeps the hall as it is and
the hub still opens; `hub_room.c hub_room_repair`, the indices are RM_5820's):

* hidden (model -1, evalflags 0x8, so no cut mask shows them again): room-model nodes 22, 67, 75, 76, 78, 79, 92, 95,
  99 (debris, rubble, broken rails);
* drawn again from intact west nodes, mirrored (the node's model repointed, scale -1 on x; the renderers cull by the
  transformed normal, so a mirror draws right, checked in game in the native and the emulated renderer): the east side
  stair (93 <- 4), north balustrade (86 <- 14), handrail (80 <- 18), front rail (83 <- 20), inner rail (84 <- 30), post
  (87 <- 11), balusters (85 <- 19), the arcade wall (81, 82, 88 <- 41, 37, 43);
* the broken pillar (57) is pillar 61 moved to its place, the broken inner bridge rail (16) rail 21 turned 180 degrees;
* nodes with an intact west and a broken east half (66, 98, 97, 96, 90, 89, 23; the floor tiles of node 0 scorched in
  the east; the cracked upper wall of 94) lose the broken strips in place, and the intact half's strips, mirrored, are
  written as new models into the room of hidden node 95 (about 1.8 of its 38.5 KB);
* walls: the wall closing the main stairs (71), a debris slope (20) and the gallery hole's edges (23, 34) off; debris
  walls reused as the east side stair's rails (16, 17, 18), the two gallery posts (21, 58) and the back of the niche
  under the landing (22: x 59.5..80.5, z 15..18; the niche itself open, where the story's cocoon lies and its cut 6
  looks; the hollow under the main stairs behind it closed. Until build 3 wall 22 filled the whole niche, z 0..15: an
  invisible wall the user walked into); the pillar's and the gallery rails' walls (8, 35, 48, 49, 50, 52, 53, 54, 55, 19, 25) made whole;
* triggers: the east side stair's pair (1 up from the landing facing +x, 6 down from the gallery facing -x), the west
  pair's partner fixed (trigger 4's `prm3` 5);
* cut masks: cuts 0 and 2 hide the mirrored east front rail and post where they hide the west ones.

Left as they are: hairline cracks painted into wall textures the west shares (pixel edits), the dark arched doors (as
on the disc: the hub's and the retail room's frames at the same camera are pixel-identical). Cut 3 only shows a pocket
in the south-east corner the player cannot reach (walking there stops at z 19); it is outside the hall bounds.

### 6.2b The look: a lit lobby

RM_5820 is lit for the end of a boss fight: grey ambients (0.4 the room, 0.3 the characters), a dim blue fill light,
fires and sconces flickering at random every frame (light types 4 and 5), a cold blue-grey fog from the camera to 140..310
units, a dark vignette on three cuts. The copy keeps the hall and its lights and lifts the levels (user's wish after M5:
brighter, less fog, still the mansion hall), `hub_room.c hub_room_light`, in every copy of a room with RM_5820's counts
(9 cuts, 27 lights; not only the repaired disc file):

| What | RM_5820 | The hub |
|---|---|---|
| Ambient slot 0 (room, objects, items) | 0.40 / 0.40 / 0.40 | 0.60 / 0.56 / 0.51 |
| Ambient slot 1 (characters: the player and every ghost) | 0.30 / 0.30 / 0.30 | 0.56 / 0.52 / 0.48 |
| Lights 4.. of types 4 / 5 (random flicker +-25 / +-50 %) | flicker | type 1, a slow sine pulse (75..100 %), `aspd` 1 + k % 3 (a half period of 4.3, 2.1 or 1.4 s: not in step) |
| Point lights 4.. | as authored | colour x 1.33, far range x 1.25 |
| Directional fill (lights 8, 12, 17, 19; the first one on is used) | 0.10 / 0.13 / 0.18 and dimmer, blue | 0.30 / 0.27 / 0.22 |
| Fog (the room's for first person, each cut camera's) | `0x272B31` (cuts) / `0x261E1D` (room), far 142..313 | `0x443D36`, the same near start, the far end twice as far |
| Vignette (`fil_no` 2: cuts 0, 3, 7) | alpha 0x2F on cut 0, 0x1F on 3 and 7 | 0x1F on all three |

The ghosts are drawn with the characters' ambient (`hub_ghost.c`; before, `placer_draw` ran while the items' ambient was
still set), so they and the player match and the name tags stand over lit figures. The settings act on the hub as on
any room: Fog Intensity scales the fog (100 % is the look above, which needs no lower setting), Screen Effects hides or
stretches the vignette, Over Shoulder's Lighting and Fog fades between the cuts' values. The light pass is part of the
saved copy: `HUB_ROOM_BUILD` 3 (with the niche of 6.2a; a build 1 or 2 file is made again once: "made by another version (1, now 3)"). Before / after
screenshots (native and emulated renderer, fixed cuts and Over Shoulder, with fake players):
`/work/Projekte/recvx-coop-hub/shots/light/` (outside the repository).

### 6.3 Performance budget

The room is a retail one: 6,151 room-model triangles in 100 nodes (the census' heaviest retail room, RM_2030, has
13,639), 9 fixed cuts, 27 lights, 73 walls, 6.2 MB expanded; plus the two props (two room-model pieces, 2 + 3 textures,
59 KB of the placer's model memory). Over Shoulder sees the whole hall: it is drawn as in the story, and the gate (6.7)
measures it. The ghost budget of 5.4 is unchanged; the draw budget N measured in M2 (6.7): 16 by default, 24 safe on the iGPU.

### 6.4 Hall bounds and spawn points

`pc/src/net/hub_hall.h` (shared by the server and the game; the layout M1a/M1b use: `HubBox`, `HubSpawn`,
`hub_hall_boxes` + `HUB_HALL_NBOX`, `hub_hall_spawns` + `HUB_HALL_NSPAWN`): `HUB_HALL_REV` **4** (1 the parked
recreation, 2 the unrepaired ground floor, 3 without the east arcade's passage: a player walking behind the east
colonnade, z below 10, was put back on a spawn point), the walkable area as 12 boxes: the ground floor in front of,
west and east of the stairs (both with the arcade's passage behind the colonnade, z 0..18, and the niche under the
landing inside the stairs' box), the main stairs (y 0..32), the landing (y 32), both side stairs (y 32..44), the gallery's corners, wings
and bridge (y 44); **32 spawn points** on the open floor in front of the stairs (8 x 4,
12 x 10 units apart, facing the stairs), each clear of the room's walls and the props (`pc/tools/test_hub_room.py`
with the disc) and 8 units or more from the next. The server checks poses against the boxes plus `HUB_HALL_MARGIN`
(8) (3.11); the client draws ghosts only inside them. A change of the walkable area raises `HUB_HALL_REV`.

**The floor against the boxes** (`pc/tools/hub_walk_check.sh`, ctest `hub_walk`, label disc, with a local `recvx-hub` in a
namespace): one game in the hub walks 16 paths (warped to each start, up held for 11 s): both arcade passages end to end
through the niche, into the niche to its back wall, through both colonnades' gaps into the passage, behind the pillars
along both side walls, both lanes between the pillars, across the front of the stairs and the hall, along the
entrance wall up to the desk, the gallery's wings and bridge, up the main stairs. Each must reach its line (where the room's collision stops it, not
before: an invisible wall fails) and never be put back on a spawn point (a walkable spot outside the boxes fails).
Main's build before this fix failed 6 of them (the niche's wall, the east passage).

**A hall revision change and the deployed hubs**: the game and the hub server compile the same `hub_hall.h`, and the
INSTANCE message carries the server's `hall_rev` (3.3). A game whose revision differs refuses the instance at once
(`HUB_E_HALL`: "The hub expects another hall version. Update the game."), so no player ever stands
in a hall whose bounds the server checks differently: an older server never sees, and so never kicks for, a pose in the
new area (it would count it as a bad pose, 3.11, and end the session after 50 a minute). The cost: a game and a hub of
different revisions do not meet at all, so a deployed hub must be updated together with the release that raises
`HUB_HALL_REV` (rebuild `recvx-hub` and the server manager's image, `docs/SERVER.md`), and players of the older
release see that message until they update.

### 6.5 Props and their triggers

The props are made at the room's set-up as the "Extra Item Boxes and Herbs" are (`pc/glue/extras_glue.c`, the extras'
placements and shapes in `pc/src/host/extras.c`: `hub_lines`, shapes with `hub` = 1 + `HUB_PROP_*`): each a collision
box (`sys->mwalp`) and a type 3 examine trigger with direction bits (`sys->metcp`, after the room's records:
`sys->etc_idx` = `rom->etc_n` + its index), only in the hub's room, drawn by the placer's loader from the disc:

| `HUB_PROP_*` | Prop | Model (disc, at runtime) | Where | Used |
|---|---|---|---|---|
| `TERMINAL` (0) | the palace office's desk with its computer, papers and pens, the chair behind it, 20 x 13 x 14 | RM_1090 room-model node 4 with its subtree (`office_desk`) | the north-east corner beside the east door, x 126, z 112, its back to the north wall: a reception | from z ~99 facing +z (its front) |
| `LOCKER` (1) | a row of four grey metal lockers, 20 x 18 x 6.4 | RM_3050 (the training facility's locker room) node 34 (`locker`; the room's single locker, node 59, stands open and empty) | west wall, x 3.3, z 90..110, doors to the hall | from x ~12 facing -x (its front) |

Both clear of the spawn points (the nearest, 108/106 and 24/96..106, stay more than the player's radius off the boxes),
the doors and the walks of 6.4. Pieces of a room with enemies are fine (the room model's texture list is the first,
`placer_glue.c`; records still need a room without them). **Labels** (after M5, the user's wish): "Create Game" above the
desk, "Change Character" above the lockers, drawn as the name tags (`hub_ghost.c prop_labels`: 3 units over the box, in
range 80, smaller and fainter farther away, only in the current fixed camera's cut or over the shoulder; in the language,
gold), before the ghosts' tags, which move up out of their way (and do not count against Name Tags' "Nearby" four). The
name tags' and labels' cut test is `cam.ncut` (it was `sys->cut_no`, which nothing sets: tags showed only for ghosts in
cut 0's area).

Their use calls `hub_prop_used(prop)` in `extras_glue.c` (M1c: logged `hub: the terminal used`; M3 opens the HUB
TERMINAL and the look select there). The placer's model memory grew to 320 KB for them (`placer_glue.c KEEP`).
No game data in the repository: the room, the models and their textures are the player's disc's, read at runtime.

### 6.6 Optional: the original Outbreak File #2 geometry

Unchanged as a later option (and for the parked recreation, 6.8): an IMPORT source "Outbreak File #2: RPD hall"
(`pc/src/import/ob2.c`) writing `outbreak2/hub/hall_ob2.bin`; HUB settings would then offer a hall choice. Not built.

### 6.7 Performance gate (M1c, again in M2 with ghosts)

Measured with `RECVX_PERF_LOG=1`, the `gl:` line stated with every number, 5 minutes per case, Over Shoulder walking
the hall's perimeter and standing at the terminal:

* **Reference**: the retail room with the most strip triangles, **RM_2030** (13,639), with the same camera and duration.
* **Gate**: on the AMD iGPU (radeonsi, `__EGL_VENDOR_LIBRARY_FILENAMES=.../50_mesa.json`) and on the tablet, the hub's
  p50 and p99 frame times at most 10 % above the reference's, and no frame over 33.3 ms in a 5-minute run, with 0 and
  (M2) 16 drawn ghosts of mixed models. The RTX 4090 run is recorded but not a gate.

M1c results (0 ghosts; the repaired hall; i686 RelWithDebInfo, 1280x960 offscreen, Over Shoulder, `--profile` CSV after
the room is in, about 4.5 minutes per case; walk = warps round the hall's perimeter every 5 s, walking on; stand = at
the terminal; `gpu` = the `perf:` lines' GPU ms per executed frame, mean and the worst 10-second window):

| Case | GPU (`gl:` line) | frame interval p50 / p99 / max ms | game thread p50 / p99 ms | render thread p50 / p99 ms | GPU ms mean / worst 10 s |
|---|---|---|---|---|---|
| hub, walk | AMD iGPU: `AMD Ryzen 7 9800X3D 8-Core Processor (radeonsi, raphael_mendocino, ACO, DRM 3.64, 7.3.8-1-cachyos) / 4.6 (Core Profile) Mesa 26.2.4-arch1.1` | 33.37 / 33.41 / 33.60 | 0.54 / 1.09 | 0.22 / 0.56 | 4.88 / 12.07 |
| RM_2030, walk | same | 33.37 / 33.41 / 33.43 | 0.83 / 1.76 | 0.35 / 1.12 | 7.41 / 17.70 |
| hub, stand | same | 33.37 / 33.41 / 33.80 | 0.48 / 0.74 | 0.19 / 0.35 | 1.39 / 2.30 |
| RM_2030, stand | same | 33.37 / 33.41 / 33.45 | 1.06 / 1.50 | 0.45 / 0.81 | 15.87 / 18.47 |
| hub, walk | RTX 4090: `NVIDIA GeForce RTX 4090/PCIe/SSE2 / 3.3.0 NVIDIA 620.85.02` | 33.37 / 33.41 / 33.45 | 0.65 / 1.31 | 0.55 / 1.14 | 8.20 / 10.43 |
| RM_2030, walk | same | 33.37 / 33.41 / 33.43 | 0.80 / 1.72 | 0.64 / 1.81 | 8.21 / 11.47 |
| hub, stand | same | 33.37 / 33.41 / 33.43 | 0.44 / 0.67 | 0.39 / 0.67 | 8.37 / 11.23 |
| RM_2030, stand | same | 33.37 / 33.41 / 33.47 | 1.00 / 1.40 | 0.76 / 1.26 | 8.21 / 11.28 |

Gate passed on the AMD iGPU: every hub figure at or below the reference's, no missed 30 Hz frame (interval at most
33.8 ms) in either room. (Before the repair the iGPU's hub stand had one interval of 35.2 ms, a late vblank, not a
missed frame; the repaired runs have none.) The tablet run belongs to M2/M5 (with ghosts). Raw: `--profile` CSVs and
logs of the runs, not kept in the repository.

**M2 results (the ghosts, the draw budget N)**: i686 (the merge with main 55d4447), 1280x960 offscreen, AMD iGPU
`AMD Ryzen 7 9800X3D 8-Core Processor (radeonsi, raphael_mendocino, ACO, DRM 3.64, 7.3.8-1-cachyos) / 4.6 (Core Profile)
Mesa 26.2.4-arch1.1`, a local `recvx-hub` with 31 fake players in the hall (they walk circles through the spawn points in
a spread of looks: Claire, the player files, Alfred Ashford, an import nobody has), 100 s per row after the room is in,
"Players Drawn" set as given (the drawn count is what was in view; the triangles are `actor_model_tris`' count of the
ghosts drawn). OTS: over the shoulder at a spawn point facing the crowd; fixed: the room's camera there (it sees more of
the hall). **The machine was shared**: other agents ran games and qemu during these runs (load 5..34), which is what the
frames over 35 ms and the p99 game/render times show (the reference room RM_2030 has them too, see the gate rows); the
GPU times are the iGPU's own:

| Case | ghosts drawn (triangles) | interval p50 / p99 ms | game thread p50 ms | render thread p50 / p99 ms | GPU ms mean / worst 10 s |
|---|---|---|---|---|---|
| no ghosts | 0 | 33.37 / 33.41 | 0.09 | 0.20 / 0.40 | 1.19 / 1.21 |
| OTS, N 4 | 4 (5,965) | 33.37 / 33.41 | 0.28 | 0.65 / 1.01 | 14.33 / 17.24 (close-ups) |
| OTS, N 8 | 8 (11,863) | 33.37 / 37.53 | 0.55 | 1.45 / 6.71 | 8.74 / 9.91 |
| OTS, N 16 | 16 (23,184) | 33.37 / 34.55 | 0.54 | 2.87 / 7.09 | 7.11 / 9.11 |
| OTS, N 24 / 32 | 17 in view (24,500) | 33.37 / 34.66 | 0.57 | 3.1 / 8.1 | 7.2 / 9.2 |
| fixed, N 8 | 8 (11,863) | 33.37 / 34.59 | 0.50 | 1.59 / 5.49 | 11.54 / 13.20 |
| fixed, N 16 | 16 (23,909) | 33.37 / 34.91 | 0.55 | 3.36 / 9.26 | 12.08 / 22.04 |
| fixed, N 24 / 32 | 24 in view (39,300) | 33.37 / 34.6 | 0.6 | 4.2..4.9 / 9.8..12.3 | 13.06..14.00 / 21.08..25.96 |

What the ghosts cost: the game thread almost nothing (posing a ghost is a few matrices; the native renderer does the
drawing), the render thread about 0.15..0.2 ms per drawn ghost, the iGPU a few ms for the first ones (their fill: a
nearby ghost is large on the screen) and little more per ghost after that; 24 ghosts at 39,300 triangles stay at about
13..14 ms of GPU per frame (worst 10 s: 21..26 ms), inside the 33.3 ms of a 30 Hz frame. The 40,000-triangle budget
(5.4) ends the list at about 24..28 player-file ghosts, before the iGPU is at its limit. **Measured N: 16** stays the
default ("Players Drawn" 16; its worst GPU 10 s under 23 ms); 24 is safe on this iGPU (32 draws at most the budget's
~24..28); Android keeps 8 until the tablet is measured (M5: the tablet cannot reach a local hub, and there is no offline
ghost mode; not measured in M2).

Gate with 16 ghosts (16 fakes, Players Drawn 16), 300 s each, the same load, against RM_2030 at the same time:

| Case | interval p50 / p99 / max ms, frames > 35 ms | game p50 / p99 ms | render p50 / p99 ms | GPU mean / worst 10 s ms |
|---|---|---|---|---|
| hub, stand (7.5 drawn) | 33.37 / 34.61 / 37.38, 32 | 0.29 / 2.44 | 1.12 / 4.67 | 10.83 / 13.47 |
| RM_2030, stand | 33.37 / 34.31 / 36.77, 34 | 0.06 / 1.39 | 0.59 / 2.47 | 11.94 / 23.00 |
| hub, walk (8.9 drawn, up to 16) | 33.37 / 34.81 / 39.67, 71 | 0.23 / 2.39 | 1.15 / 6.17 | 11.40 / 25.20 |
| RM_2030, walk | 33.37 / 36.85 / 50.11, 363 | 0.09 / 2.89 | 0.49 / 4.55 | 6.65 / 10.99 |

With the same outside load the hub with 16 ghosts misses no more frames than the reference room (fewer when walking);
its p50 is the reference's and its p99 within 10 % of it (34.61 / 34.31, 34.81 / 36.85). The gate's "no frame over
33.3 ms" could not be shown on this shared machine (the reference misses frames the same way); repeat it on an idle
machine with M5's tablet run. (A first round during a heavier load, load ~23, gave the same picture.)

**M5: the gate with 16 ghosts on an idle machine** (load 0.6..1.2 throughout; the build of M5, i686, 1280x960 offscreen,
AMD iGPU `AMD Ryzen 7 9800X3D 8-Core Processor (radeonsi, raphael_mendocino, ACO, DRM 3.64, 7.3.8-1-cachyos) / 4.6 (Core
Profile) Mesa 26.2.4-arch1.1`, 16 fakes, Players Drawn 16, 300 s each, the M2 scripts):

| Case | interval p50 / p99 / max ms, frames > 35 ms | game p50 / p99 ms | render p50 / p99 ms | GPU mean / worst 10 s ms |
|---|---|---|---|---|
| hub, stand (7.2 drawn, up to 9; 10,458 triangles) | 33.37 / 33.41 / 33.56, 0 | 0.13 / 0.26 | 0.64 / 1.28 | 9.15 / 11.22 |
| RM_2030, stand | 33.37 / 33.41 / 33.45, 0 | 0.05 / 0.10 | 0.47 / 0.83 | 10.60 / 26.34 |
| hub, walk (2.1 drawn, up to 12) | 33.37 / 33.41 / 33.59, 0 | 0.13 / 0.28 | 0.73 / 1.83 | 6.64 / 9.94 |
| RM_2030, walk | 33.37 / 33.41 / 33.61, 0 | 0.06 / 0.11 | 0.38 / 1.25 | 6.23 / 11.09 |

**Gate passed on the iGPU**: no late frame at all (every interval within 0.25 ms of the 30 Hz vblank, none over 35 ms),
p50 and p99 equal to the reference's, GPU time below the reference's when standing and within 0.5 ms of it walking. The
tablet's gate with ghosts is still open (5.16).

### 6.8 Parked: our own recreation of the RPD main hall

M1c first built the RPD hall as our own geometry (commits up to `b27c422` on the M1c branch; tools kept in
`pc/tools/hub/`: `build_hub.py` generates the room from numbers, `hub_hall_recreation.h` its bounds, its checks in
`pc/tools/test_hub_room.py`). State when parked: loads textured in game (15 donor textures from the disc resolved at
runtime, the shipped file without disc bytes), ~1,800 triangles in 42 nodes, 10 fixed cuts covering the walk area
(occlusion-checked), retail stair triggers fitted to the climb animation (3 units forward per 2-unit step), lights
with flicker / pulse / blink types, fog, BGM 3; lighting pass and detail not done. Lessons: a cut camera's `flg` bit
0x8 turns the cut's fog on (retail 0x108); materials need head bits 0x25 (fixed in `rdxbuild.py`: 0 hangs the game in
"ALPHA ERROR" once an alpha strip draws). To resume: build the room into the game again (as at `b27c422`: a CMake step
and `hub_room.c`'s donor splice), serve it under its own room number.

## 7. Milestones

### 7.1 Interfaces (fixed by this document, so the milestones run in parallel)

| Interface | Owner | Users | Content |
|---|---|---|---|
| `pc/src/net/hub_proto.h/.c` | M1a (first deliverable, within its first commit) | M1b, fuzz | constants, `HUB_*_LEN`, `HubMsg` parse/build (`hub_parse`, `hub_build`), seal/open, handshake derivations, card make/check, handoff seal/open, ID and `#XXXX`; byte layouts of section 3 exactly |
| `pc/src/net/hub_hall.h` | M1c | M1a, M2 | `HUB_HALL_REV` (4), bounds boxes, 32 spawn points of the hub room (6.4) |
| `pc/src/net/hub_client.h` | M1b | M2, M3, M4 | below |
| `pc/src/host/hub_room.h/.c`, the props in `extras.c` / `extras_glue.c` | M1c | M2, M3 | `hub_room_set(on)` (make and serve RM_1900, 6.2), `hub_room_active()`, `hub_room_here(stg, rom)`, `HUB_ROOM_*`; the props `HUB_PROP_TERMINAL` / `HUB_PROP_LOCKER` and their use in `hub_prop_used(prop)` (6.5); entry positions 0..4 (the room's), spawn points from `hub_hall.h` |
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
| **M1c** room v0 | (changed by the user after M0: a retail room) `hub_room.c` (RM_1900 from the disc's RM_5820, 6.2), the props and their triggers (6.5), `hub_hall.h` (6.4), SPQ 1080, BGM 3, HUB.md 5.2a and 6; the parked recreation (6.8) | ctest `hub_room` (the copy's changes on a synthetic room, disc-free), `test_hub_room.py` (bounds, spawns clear with the disc); in game: every cut with the player, the perimeter and props with collision, both prop triggers, 10 minutes idle, no Alexia / event / enemy / pickup; `identity_check.sh` native and `RECVX_NATIVE3D=0` against main's build (the normal game unchanged); perf gate 6.7 with 0 ghosts |
| **M2** game mode + ghosts | `hub_glue.c` (entry/exit, sandbox rules, hub pause), `hub_ghost.c` (pool, cache, budgets, fallback), name tags, RETURN TO LOBBY plumbing (`hub_return`) | `identity_check.sh` native and `RECVX_NATIVE3D=0`, i686 vs x86_64 (the normal game is unchanged: every hook behind `pc_hub_on()`); the all-scenes sweep (vanilla, cast + imports, extra enemies) on i686 and x86_64; 30 minutes crash-free with 16 fake players (`RECVX_HUB_FAKE=16`) and 32 in the instance on i686, x86_64 and the tablet; the measured draw budget N (frame time vs ghosts drawn on the iGPU and the tablet) written into 6.3; perf gate 6.7 with 16 ghosts |
| **M3** interactables + screens | HUB TERMINAL, locker, ghost menu, prompts, MULTIPLAYER > HUB, Listing row, PAUSE > CO-OP > REQUESTS, translations | `test_menu_tr`; `layout_check.sh` and `screens_check.sh` with the new screens (all languages, Arabic); touch and gamepad on the tablet; legacy menu unchanged (screens check) |
| **M4** join/invite end to end | title pending actions (host lobby with Listing, guest join with handed-off code), publish/unpublish from the lobby and in game, prompts wired, return to the hub after games and lobbies | `pc/tools/hub_check.sh` (two game instances and a local `recvx-hub` + `recvx-server` under `unshare -rn`, `--coop-conn auto`: request accepted -> co-op session up; declined; timeout; invite with Create Game; re-handoff after a server room loss; return to hub after LEAVE); `coop_crossplay_check.sh` variant through the hub (i686 vs x86_64, arm64 qemu); Windows builds only; existing `coop_*_check.sh` unchanged results |
| **M5** polish + ship | own textures, atmosphere pass, server manager deployment of both hubs, docs (COOP, SERVER, USER_GUIDE, ANDROID, MENUS, this file to "as built"), CHANGELOG (Unreleased > Changes), tablet run, release checklist (dependency check) | the full test table; perf gate on the final room; a 1-hour public soak on one hub with metrics. **As built** (5.16, 7.5): textures dropped (the retail hall stays); the keys in the server manager; docs and CHANGELOG; the tablet run without a hub (firewall); the soak waits for the real servers |

### 7.3 Risks

* **Arena and texture heap with 8 cached imports** (OB2 high-detail models 5,400-6,900 vertices, 512x512 textures):
  the budget of 5.4 may fall to 3-4 heavy models; the fallback keeps it safe, M2 measures.
* **The ordering table** with 32 ghosts plus alpha (4,096 entries reserved for actors and effects in the RE4 room):
  measure OT use with ghosts; the alpha budget is tight on purpose.
* **Stage 1 room 90 special cases** in C code that tests `stg_no`/`rom_no` (ROOM_FORMAT.md list): audited in M1c: none
  matches 1/90 and no table indexed by the room goes out of bounds (view clip, clip volume, background colour, teleport
  lists, enemy options, co-op room checks: defaults or misses). Unsafe: the map screen (`map.c MapGetFloorNo` for key
  19000 + floor; a miss gives floor 0xFFFF, which indexes `MapCncGet` out of bounds): blocked in hub mode (5.2). Also:
  `coop_glue.c room_exists` refuses 1/90 (no co-op and no saves in the hub), and `adxwrap.c` hangs on `RM_1900.RDX`
  outside hub mode (nothing goes there but the test teleport without `RECVX_HUB_ROOM`).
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

### 7.5 Deploying and releasing the hub (M5)

**What the server manager does, verified here**: its unit tests (68: config keys, operator commands, status parsing,
the update and restart-when-idle on a fake remote, the alerts, the rollout, the migration, the keys: `--keys`
parsing, the pins' C lines byte for byte, the secret only on stdin, next key / switch / revert / backup / restore on a
fake hub) and `tests/e2e_hub.py` over real SSH with a local sshd (a fake `systemctl`/`journalctl` and a fake GitHub;
the hub binaries of this repository, packaged as `package.sh --hub` does): release check with the hub archive and its
checksum, hub off (not polled) and on, **install** (the key made on the server, the public key read back), 6 fake
players in 2 halls of 2, config push + reload, operator commands, **update** 0.9.0 -> 0.9.1 by restart (key and bans
kept, no alert), **roll back**, then the keys (next key with index 0 still offered, backup 0600 equal to the key file,
switch by reload, an update keeping `key_index`, restore refused while the hub runs, restore onto a new server record
with the old key offered again), the hub's web pages (Export pins shown, no secret on any page): **E2E HUB PASSED**.
Not verified here: a real VPS with systemd and ufw (the fake systemctl stands in), the Portainer deployment of the
manager, a real GitHub release (none has a hub archive yet).

**Deploy** (per host, EU and US): [SERVER.md](SERVER.md#the-co-op-hub-on-the-official-hosts): Edit > Hub on, the
bootstrap lines (ufw, reserved port), Install, Generate next key, Back up hub keys, Export pins of both hosts into
`pc/src/net/hub_proto.c` in the release commit.

**Release checklist** (before "push as X.Y.Z" with the hub):

1. Both hubs installed by the server manager and answering (the Hub page: state ok; `recvx-hub-client HOST hello`
   from outside: a CHALLENGE), UDP 48400 open at the VPS provider too.
2. Their next keys made and both hosts' keys backed up (Keys card).
3. The pins filled from Export pins (EU and US, index 0 and 1) in the release commit; a check before tagging: a
   desktop build reaches both official hubs (a hub whose key differs from its pin is refused with "This is not the hub
   server it claims to be."). Without pins a build refuses both official hubs (3.3), and CI's release job ("The official
   hubs' keys are pinned") fails the tag while `HUB_EU_PK` or `HUB_US_PK` has no non-zero byte; normal builds and tests
   are not affected.
4. CI's server job builds `recvx-hub` (`cmake -S pc/hub`), runs its ctests (`hub`, `hub_fuzz`, `hub_cli`, `hub_load`)
   and packages `recvx-hub-X.Y.Z-linux-x86_64.tar.gz` with `package.sh --server ... --hub build-hub` (in `SHA256SUMS`;
   the server manager checks it like the server's archive).
5. The dependency check of CLAUDE.md (SDL3, ImGui, miniupnpc, libnatpmp, zstd, xxHash, Monocypher (also the hub's
   pin in `pc/hub/CMakeLists.txt`), bcdec, the GitHub Actions) with the usual proofs for any bump.
6. Still open from M5 (5.16): the tablet with ghosts (perf gate, a PC-tablet join through the hub) and a 1-hour soak on
   a real hub with metrics; Android's Players Drawn stays 8 until then.
7. CHANGELOG: the hub lines are in Unreleased > Changes.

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
