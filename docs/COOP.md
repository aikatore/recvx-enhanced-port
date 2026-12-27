# Online co-op

Two players, each with their own copy of the game and a build of the same co-op version (Windows and Linux mix: "Windows
and Linux" in Part 2), play one game together over the internet or a LAN (UDP). Co-op is an optional addon: with it off the game behaves exactly
as without it (every hook is `#ifdef TARGET_PC` and `if (coop_on)`).

Part 1 is for players: how to host, join and play. Part 2 is the reference: architecture,
protocol 43, security and limits. Related: [SERVER.md](SERVER.md) (the optional co-op server),
[USER_GUIDE.md](USER_GUIDE.md) (settings, controls), [ACTORS.md](ACTORS.md) (models and voices),
[ENEMIES.md](ENEMIES.md) (enemy options), [ARCHITECTURE.md](ARCHITECTURE.md),
[BUILDING.md](BUILDING.md).

---

# Part 1: Playing co-op

## Overview

* One player **hosts**, the other **joins**. The host's game runs the session: the room's enemies,
  the story progress, the game rules.
* Both control their own character. Each sees the other with its chosen model and name, hears
  its footsteps, shots and voice.
* What one player does to the world happens for both, once: a lever pulled, a door unlocked,
  zombies rising, a cutscene started by picking something up.
* Each player has an inventory of their own. Items can be traded on the trade screen.
* The default port is UDP **7140**. Only the host has to be reachable (see "Playing over the
  internet"); a co-op server can introduce the two games when neither can open a port.

Ways to start a session:

| Where | How |
|---|---|
| Title menu **MULTIPLAYER** | The lobby screen (below): the usual way. |
| **F3** | The co-op window, at the title and in game (also to join a running game from your own game). |
| Command line | `--coop-host PORT`, `--coop-join HOST:PORT#CODE` or `--coop-join ROOMCODE`, see "Command line". |

## Lobby

MULTIPLAYER opens the new screens described in the next section; with Menu Style Legacy (or `--legacy-menu`), the lobby
below, unchanged. Both use the same session, rules and wire (protocol 64; 61: the host's Enemy Models, `EV_EMODEL`, [ENEMIES.md](ENEMIES.md) "Enemy models"): a host on one can be joined from the other.

### The new MULTIPLAYER screens

**MULTIPLAYER**: **HOST GAME**, **JOIN GAME**, **Co-op Settings** (SETTINGS > CO-OP: name, name tag, connection, co-op
server, hosting), **BACK**.

**HOST GAME** opens the lobby at once: the session is hosted (Connection: Automatic with a co-op server makes a room on
it, Direct or no server listens on Host Port) and the lobby shows the **ROOM CODE** ("via" the server) or, direct, the
**JOIN ADDRESS** and its **CODE**. Your partner can join while you set up. The host's rows:

| Row | |
|---|---|
| **START GAME** | Starts with this setup (Start on a controller does the same). If your partner has not said READY, the first press says so and the second starts. A BioRand setup whose game is not installed generates it first (BioRand's questions and progress over the lobby), then starts. |
| **Edit Game Setup** | GAME SETUP ([MENUS.md](MENUS.md)) in the lobby: OVERVIEW (Game Type, Difficulty, **Start From**: New Game with the Difficulty, or one of your saves, as the old lobby's START; Preset, Your Character), RULES, ENEMIES, CHARACTERS, BIORAND LEGACY (with Game Type BioRand Legacy), **CO-OP RULES** (Loot Sharing, Duplicate Weapons and Ribbons, Skip Cutscenes Together, Game Over Rule, Metal Detector Check, Quick Start, Pause Enemies During Trades, Shared Enemy Control). The lobby stays open: the session never drops while you edit, and your partner sees each change. Its value: the difficulty and how many rules differ ("Normal, 3 changes"). |
| **Room Password** | Through a co-op server: the password your partner types. Changing it opens the room again (a new room code); not while a partner is in the lobby. Not saved. |
| **Your Character** | GAME SETUP > CHARACTERS (your look; the lobby's 3D picker). |
| **COPY ROOM CODE** / **COPY JOIN ADDRESS** | To the clipboard (on a controller also Triangle / Y). With Hide IP Addresses, **Show Addresses** reveals the address here. |
| **REMOVE PARTNER** | With a partner: as before (it can rejoin with the same code). |
| **CLOSE LOBBY** | Closes the session (asks first with a partner in it). Cancel does the same. |

On the right the **GAME SETUP** box sums up what starts: Start From, BioRand, every modifier and the co-op rules that
differ from their defaults. Left the two models side by side, each one's name above it and under the name Host or
Guest, the partner's Ready or Not ready and the ping.

**JOIN GAME** is one page: **Room Code or Address** (a text with a dot, a colon or a `#` is an address and connects
directly; anything else is a room code through the co-op server), **Password**, **Player Name**, **Connection** (SETTINGS
> CO-OP), **Your Character**, **Starting Items** (as the old ITEMS), **Follow Host**, **JOIN**. A join that fails comes
back here with the reason.

**The guest's lobby**: **READY** (Yes / No: the host sees it; it travels in the lobby note the old lobby already sends,
so the wire is unchanged), **Game Setup** (the host's GAME SETUP, read-only: every row with the host's value and "Set by
the host."; your own YOU rows and Extra Mouth Movement stay yours), **Your Character**, **Starting Items**, **LEAVE** (asks first;
Cancel, Esc or a right click do the same).
When the host changes a rule it shows for a few seconds as "Host changed: Extra Enemies: Up to 2" in the summary and in
the read-only setup. A guest whose You Look Like is Random sees its look from the host's seed and its slot (D19) on its
model in the lobby, and the host sees it too.

**BioRand** (Game Type BioRand Legacy; for BioRand see [below](#biorand)): a guest without the host's BioRand game gets **GENERATE THE HOST'S BIORAND GAME** in its lobby (chosen for
it) instead of the old BIORAND screen; confirming it is the consent: the CLI is downloaded if needed, the game generated
with progress and CANCEL, then compared again. Quick Start is greyed with BioRand ("No effect with BioRand.").

**Text fields** (room code, address, password, player name, co-op server, the seeds) open the character grid: a controller
moves on it and types the cell (Triangle deletes, Start is OK, SHIFT switches case, PASTE pastes); the keyboard types
directly (Backspace, Enter, Esc, Ctrl+V); the mouse clicks cells.

In a game, **PAUSE > CO-OP** replaces the F3 window as the controller's way in: **TRADE ITEMS** (the trade key, once the
pause menu has closed and both players are free next to each other; otherwise it says why), **Show Addresses** (with
Hide IP Addresses), **REMOVE PARTNER** (host), **END SESSION** (host) or **LEAVE** (guest; both ask with a second
press), **Co-op Window (F3)**; on the right the partner, the ping and the connection. F3 stays a keyboard shortcut.

### The lobby with Menu Style Legacy

Choose **MULTIPLAYER** in the title menu (the row above EXIT; keyboard, gamepad or mouse). The lobby is
drawn in the game's own style; your model turns in a 3D preview on the left. It goes in steps:

**Step 1: how to connect, and host or join.**

| Row | Meaning |
|---|---|
| **CONNECT** | *Direct*: the partner connects straight to the host's address. *Via server*: a co-op server puts you together by a room code. |
| **HOST A GAME** / **JOIN A GAME** | Go to step 2 for that role. |
| **BACK** | Back to the title menu; this closes the session. |

**Step 2: only what that choice needs.** A heading names the step (e.g. "HOST A GAME - DIRECT").

| Role, connection | Rows |
|---|---|
| Host, Direct | **PORT**, NAME, MODELS, MODEL, **START**, **GAME RULES**, **OPEN THE LOBBY**; once open: **START THE GAME**, **COPY JOIN ADDRESS**, **CLOSE THE LOBBY**, **REMOVE PARTNER** (with a partner) |
| Host, Via server | **SERVER**, **PASSWORD** (optional), **RELAY**, NAME, MODELS, MODEL, START, GAME RULES, OPEN THE LOBBY; once open: **COPY ROOM CODE** ("WAITING FOR ROOM CODE" until it arrives) |
| Join, Direct | **ADDRESS** (`ip:port#CODE`), NAME, MODELS, MODEL, **ITEMS**, **FOLLOW**, **JOIN** / **LEAVE**; once connected: **HOST RULES** |
| Join, Via server | **SERVER**, **CODE** (the room code), **PASSWORD**, **RELAY**, NAME, MODELS, MODEL, ITEMS, FOLLOW, JOIN / LEAVE |

* **NAME**: what your partner sees above your head and in the lobby. Up to 15 characters: letters,
  digits, space and `-_.!?'()+`. Default: `Player`.
* **MODEL** ("Character Model", see "You appear as"): shows your model's name and opens a page with
  the list of all models, in the order and with the names of the other menus. The list scrolls to
  your current model (gold, with an arrow); the 3D preview shows the one under the cursor, and a bar
  at the right shows where you are in the list. Up/down move (past the end to **BACK**), left/right,
  L1/R1 and Page Up/Down a page, Home/End to the first and last; the mouse hovers, the wheel
  scrolls. Confirm or a click takes the model and returns to MODEL; BACK (or cancel, or a right
  click) returns without changing it.
* **MODELS** (Same for Both / Per Character, "Character Models"): with Per Character, MODEL becomes **CLAIRE**
  and **CHRIS** follows; each opens the same page for that character (its heading, CLAIRE'S MODEL or CHRIS'S
  MODEL, names it; the preview shows the model as that character).
* **START** (host): a new game (normal, easy, very easy) or one of your saves
  ("Save nn: character stage-room"; nn is the save's number, or the memory card slot with the
  Memory Card save system: 1..15 on MEMORY CARD slot 1, 16..30 on slot 2, [USER_GUIDE.md](USER_GUIDE.md#saves)).
* **ITEMS** (joiner): what you bring, see "Saved partner inventories".
* **FOLLOW** (joiner): see "Follow host".
* **RELAY**: *Only if needed* (Automatic) or *Always* (Server Relay), see "Connection modes".

**Step 3: GAME RULES** (host): **BIORAND** (On / Off with the seed, only when the host has a BioRand pack,
see "BioRand"), **LOOT** (Shared / Individual),
**GEAR** (For both / Shared; only with shared loot, see "Loot modes"), **TRADING**, **CUTSCENE SKIP** (Together /
Separately, see "Cutscenes"), **INK RIBBONS** (Needed / Not needed, see "Saving without ink
ribbons"), **GAME OVER** (Each player / Both, see "Game over"), **HEADSHOTS** (On / Off: third person's "Headshots &
Piercing", [THIRDPERSON.md](THIRDPERSON.md)), **SHARED ENEMY CONTROL** (On / Off, see "Shared enemy control"; the
host can change it until the game starts, the joiner sees each change), and two entries that open a page
of their own (an arrow after them; RANDOMIZER also shows On or Off):

| Entry | Its page |
|---|---|
| **RANDOMIZER** | The enemy options: **RANDOMIZER**, **VARIETY** (Mild / Wild / Custom; with Custom, **ENEMY RATES** opens the list of every kind with its rate, Off or 1..10, and its share; a joining player sees the host's, read-only), **TYPES PER ROOM** (No Limit / 1..8) and **EVENT ENEMIES** (all shown only with the randomizer on), **SEED**, **RANDOM SEED**, then **EXTRA ENEMIES**, **LAYOUT**, and **CUTSCENE CAST** (it shows On or Off), which opens a page of its own: **RANDOMIZE CAST** (On / Off), **MODELS** (Cutscene Models / All Models / Custom; with Custom, **CHOOSE MODELS** opens the list of models to check, with SELECT ALL and DESELECT ALL; a joining player sees how many the host checked) and **ASSIGN** (Per Character / Per Cutscene; both while on), and **IMPORTED MODELS** (On / Off; while on, shown only to a player who has imported models), and **RANDOMIZE VOICES** (On / Off, always shown: [ACTORS.md](ACTORS.md) "Voice lines"), with **TALKING MOUTHS** (On / Off) under it while it is on; that one is each player's own, for their screen. BACK returns to the RANDOMIZER page. See [ACTORS.md](ACTORS.md) "Cutscene cast". |
| **EXTRA EVENTS** | Rules for single events: **QUICK START** (On / Off, see "Quick start"; hidden and off while BioRand is on), **METAL DETECTOR** (Skipped / Original, see "Metal detector"), **BOXES/HERBS** (On / Off, see "Extra item boxes and herbs"). |

Confirm or a click opens a page; BACK (or cancel, or a right click) returns to GAME RULES on its
entry. The joiner sees the host's GAME OVER, HEADSHOTS and SHARED ENEMY CONTROL rules and both pages read-only (HOST RULES) once
connected; they follow the host's changes as it makes them.

Both players then see each other in the lobby, with model, name and what the other chose. The
host picks **START THE GAME**; the partner enters the host's game in the host's room once the host
has control.

Navigation: up/down rows, left/right values, confirm, cancel = back; the mouse hovers, clicks,
steps values with the wheel and backs out with a right click. Text fields: type (Ctrl+V pastes,
Enter accepts, Escape cancels); with a gamepad, up/down change the letter, left/right move. The help line under the rows says what the selected row is for. Rows
that cannot change during a session (connection, role, port, server, password, relay, address,
loot) are dimmed.

**BACK** (or cancel, or a right click) goes one step back. From step 1 it leaves the lobby and
closes the session: hosting stops, the port and its router mapping are freed, and the partner sees
"The host closed the lobby" (or "<name> left"). Only starting the game keeps the session open. A
lobby opened from F3 during a session starts on step 2 of its role.

A port another program (or another copy of the game) holds is refused: "Port 7140 is in use. Choose
another." (or "Port 7140 is unavailable. Choose another."); change
PORT and open the lobby again.

### Join codes and passwords

* **Join code** (Direct): the host's game makes an 8-character code per run (letters and digits
  without 0/O/1/I, e.g. `K7QM-3XRA`), shown in the lobby's info lines and in F3. **COPY JOIN
  ADDRESS** puts `ip:port#CODE` on the clipboard. The joiner types that whole string; case, `-`
  and spaces in the code do not matter, and a space may replace `#`. Without the right code the
  host does not answer: "The host did not accept the join code" / "Join code missing. Ask the
  host to use Copy Join Address." (a wrong code shows after about 5 s: the joiner waits that long for
  an answer that only the real host can give). After each wrong code the host waits a little longer before it
  answers that address again (up to a minute); the code itself never goes over the network.
* **Room code** (Via server): the server gives the session a code `XXXX-XXXX`; the joiner enters
  it in **CODE**.
* **Password** (Via server, optional): set by the host before opening; the joiner needs the same.
  It is never saved. A password typed for a room that has none is refused ("This room has no
  password. Clear PASSWORD to join.").

## The F3 window

F3 opens the co-op window at the title and in game: the lobby's settings in compact form
(Connection first; Co-op Server, with Custom its Custom Server, and Room Password only when not Direct; **Starting Inventory** adds
*Current Inventory*), the buttons **Host**, **Join**, **Disconnect** and **Remove Partner**
(host), the status (ping, the partner's room), the join or room code with **Copy Join Address** /
**Copy Room Code**, and the F3 trade (see "Trading from the F3 window").

Hosting from F3 at the title and then choosing New Game or Load Game works too: a partner waiting
at the title is pulled into that game.

## Command line

| Flag | Meaning |
|---|---|
| `--coop-host PORT` | Host on this UDP port. |
| `--coop-join HOST:PORT#CODE` | Join a host directly. |
| `--coop-join ROOMCODE` | Join a room through the co-op server. |
| `--coop-server ADDR` | The co-op server (`host` or `host:port`, UDP 7141 implied): sets Co-op Server (an official name EU or US, "" None, else Custom). |
| `--coop-conn auto\|direct\|server` | Connection mode. |
| `--coop-pw PASSWORD` | Room password. |
| `--save-dir DIR` | Saves and `recvx.ini` folder (two instances on one PC). |

## Connection modes

| Mode (`coop_conn`) | What it does |
|---|---|
| **Automatic** (0, default; lobby RELAY *Only if needed*) | With a server set (Co-op Server; the default US, us.cvxenhanced.de): the host opens a room on the server and still takes direct joins; a joiner with a room code tries a direct path first (UDP hole punching, about 2 s), then the server's relay; a direct path found later is taken over without reconnecting, and a direct path that dies mid-session (1.5 s silent) moves to the relay the same way, then back to direct if punching works again ([SERVER.md](SERVER.md) "Connection flow"). A joiner with an address connects directly. Without a server (Co-op Server None, or Custom left empty): exactly Direct. |
| **Direct** (1) | Address and join code only; never contacts a server. |
| **Server Relay** (2; RELAY *Always*) | Always through the relay: predictable, slower. |

Hosting with a server still accepts direct joins (`ip:port#CODE`). An address typed in the
joiner's CODE / ADDRESS row is always joined directly. The first partner to arrive gets the session.

The status line says how you are connected: through a server *Connected directly*, *Connected
directly (local network)* or *Connected via server relay* (the detour adds to the ping); a join by address shows
the address. Every session is *encrypted*, a direct one too (protocol 28).

## Playing over the internet

Only the host must be reachable: the joiner's game sends first, and the host answers wherever that
came from. On the same LAN nothing is needed (join the host's LAN address). Over the internet, in
this order:

1. **Automatic port mapping (UPnP / NAT-PMP).** With **Automatic Port Forwarding** on (the
   default, `coop_upnp`), the host's game asks the router to forward UDP `coop_port` to this PC
   while hosting (2 h lease, renewed while hosting, removed when the session ends and on exit).
   The lobby then shows `ADDRESS ip:port   CODE XXXX-XXXX`: the address **COPY JOIN ADDRESS** gives
   (`PUBLICIP:PORT#CODE` once the router mapped the port, else the local one). F3 shows the
   **Local address** and the join code; its **Copy Join Address** / **Copy Local Address** button
   copies the same. The mapping's result goes only to the log. Without a public address and
   partner, the lobby hints "If your partner cannot connect, set CONNECT to Via server.", F3 "If
   your partner can't connect, use a co-op server (Automatic)." The router must allow UPnP or
   NAT-PMP (some, e.g. FRITZ!Box, need "Permit independent port sharing" per device). A router
   that only allows permanent mappings is not used (a crash would leave the port open for good);
   the log then says to forward by hand. Discovery runs on a background thread and never blocks
   the game; nothing of this runs unless you host.
2. **Manual port forwarding**: in the router, forward **UDP** 7140 (external and internal) to the
   host PC's LAN address (F3's Local address; give the PC a fixed address / DHCP reservation). The partner
   joins `your-public-ip:7140#CODE`.
3. **Firewall** on the host PC, allow incoming UDP 7140:
   * Windows: allow the game when Windows Defender Firewall asks (tick *Private* and *Public* if
     your network is set to public), or in an admin prompt:
     `netsh advfirewall firewall add rule name="RE CVX co-op" dir=in action=allow protocol=UDP localport=7140`
   * Linux firewalld: `sudo firewall-cmd --add-port=7140/udp --permanent && sudo firewall-cmd --reload`;
     ufw: `sudo ufw allow 7140/udp`.
4. **CGNAT / double NAT.** If the log says the router's internet address is not public (100.64-100.127,
   10., 172.16-31., 192.168.), or it differs from what "what is my IP" sites show, the provider (or
   a second router) shares one public address: no port forwarding can make you reachable. Ask the
   provider for a public IPv4 address, use a co-op server, or use a VPN overlay.
5. **VPN overlay**: [Tailscale](https://tailscale.com) or [ZeroTier](https://www.zerotier.com).
   Both players join the same network; the partner joins the host's overlay address (Tailscale
   `100.x.y.z`) with `:7140#CODE`. No router changes; works through CGNAT. Allow the game in the
   firewall as in 3 if it still does not connect.

The joiner's F3 window says when no reply arrives after 5 s: one of the above is missing, the host
has not pressed Host, or the address/port is wrong. "The host already has a partner" means the
place is taken. There is no self-test of the public address (that needs a server outside your
network).

## Playing through a co-op server

When neither player can open a port, a co-op server introduces the two games by a room code and,
only if no direct path is found, relays their traffic. The setting **Co-op Server** chooses it:
**EU** (eu.cvxenhanced.de), **US** (us.cvxenhanced.de, the default), **Custom** or **None (Direct
Only)**, so nothing has to be set up; both players choose the same. One of you (or a friend with a
small Linux server or VPS) can also run `recvx-server` ([SERVER.md](SERVER.md)); both then choose
Custom and enter its address in **Custom Server** (the lobby's **ADDRESS**).
The game contacts the server only while hosting or joining through it, never at startup or at the
title screen, and Direct never does.

The default and older settings files: a first start gets US. A `recvx.ini` from before the choice
(no `coop_server_choice` line) is read from its `coop_server`: eu.cvxenhanced.de (the old default,
written whether chosen or not) becomes US, us.cvxenhanced.de stays US, an empty one is None (the
default in a file from before `coop_server_version`), any other server you entered becomes Custom
with that address. `coop_server` is still written (the server in effect), so an older version uses
the same server ([SERVER.md](SERVER.md) "For players"). With None, Automatic works as Direct.

1. Both: lobby **CONNECT** *Via server*, HOST A GAME or JOIN A GAME, **SERVER** EU, US or Custom
   (then **ADDRESS**: `host` or `host:port`). Without a server, opening or joining is refused
   ("Choose a co-op server first.", with Custom "Enter the co-op server address first."). Or
   SETTINGS > CO-OP, F3, OPTION > ENHANCED SETTINGS > CO-OP.
2. Host: **OPEN THE LOBBY**. The room code appears in the info lines and F3 (`ROOM CODE XXXX-XXXX`);
   copy it with COPY ROOM CODE / Copy Room Code. Optional PASSWORD before opening.
3. Joiner: **CODE** the room code (case and dash do not matter), the PASSWORD if one is set, **JOIN**.

Messages: "Room not found. Check the code.", "Enter the room password in PASSWORD.", "Wrong
password", "The room is full", "Too many attempts. Wait a minute.", "No reply from co-op server
... Check port 7141 and your connection." (the host keeps hosting directly then), "Cannot find
co-op server ..." (name lookup, at most 5 s, never stalls the game), "Host connection is not
encrypted. Ask the host to update the game."

* Through the server everything the games exchange is **encrypted end to end**; each game decides
  this itself and refuses a partner that would not encrypt. A room password also keeps out an
  operator who would tamper with the introduction (details in [SERVER.md](SERVER.md)).
* If the server restarts or forgets the room while you host, the game opens a new room by itself
  and shows the new code ("Server lost your room. Opening a new one..."); a
  direct session goes on, a relayed one ends.
* The server frees a vanished joiner's place after `member_timeout` (default 10 s); see also
  "Rejoin after a crash".
* Game and server must speak the same server protocol (3); the game protocol (31) is end to end.

## Through the co-op hub

The co-op hub ([HUB.md](HUB.md); `recvx-hub`, UDP 48400 on the co-op server's host) only **brokers** a session; the session
itself is the one above, through the co-op server, protocol unchanged. A join request (to a Public game) or an invite is
accepted on the other side's screen, then the hosting game seals its room code and password for the guest's game alone
(X25519 between the two games' handoff keys, bound to both player IDs and the proposal: the hub passes the 120 bytes
on and cannot read or change them) and the guest joins with them as with a typed code. Neither game learns the other's
address before that: the hub has no address field, and the co-op server's introduction comes only after the join.

* **Listing**: a host's lobby with Listing Public (needs a co-op server room, no room password) is listed in the hub's
  PUBLIC GAMES while it has a free place, in the lobby and during the game ("In game"); a full game is unlisted until a
  place is free again; Private, a password, CLOSE LOBBY and the session's end unlist it. Only builds of the same co-op and
  server protocol see it. For this the game keeps a hub session (no presence in a hall) while it hosts a Public game.
* **Requests while hosting**: the lobby's REQUESTS row above START GAME (ACCEPT / DECLINE / MUTE), in a game a note with
  PAUSE > CO-OP > REQUESTS. Invites to a player who already hosts are declined by its game.
* **Re-handoff**: when the co-op server loses the host's room before the guest joined, the host's game opens a new one
  (above) and hands the new code over for the same proposal; the guest joins the newest (a join that failed on the old
  one goes back to the hub, which takes the new code there).
* **One socket**: the hub's datagrams arrive on the co-op socket while a session runs; its receive loop hands them to the
  hub client (`coop_glue.c receive` -> `hubc_input`), which reads the socket itself otherwise. The co-op port the host
  binds is a NAT rebinding of the hub session for the hub.
* **Back into the hub**: a lobby or game that came from the hub (CLOSE LOBBY, LEAVE, a failed join, the game's end,
  RETURN TO LOBBY) returns to the hub instead of the title menu, once the co-op session is off.
* Checks: `pc/tools/hub_check.sh` (ctest `hub_check`, label disc), [HUB.md](HUB.md) 5.15.
* **Privacy** (as for the player in [USER_GUIDE.md](USER_GUIDE.md)): no hub message has an address field, so nobody in
  the hub learns another player's address; after an acceptance the two games meet through the co-op server exactly as
  with a typed code, and from then on the partner sees the address as in any co-op session (Hide IP Addresses as
  before). Mute (local, silent decline), hide (local, not drawn) and the operators' global ban / hide by player ID:
  [HUB.md](HUB.md) 3.10.
* **Which hub is real**: the official hubs' static keys are pinned per key index (`hub_pin_ok`, [HUB.md](HUB.md) 3.3);
  the server manager makes, rotates, exports and backs up the keys ([SERVER.md](SERVER.md#the-co-op-hub-on-the-official-hosts)).

## In the game

### Follow host

The joining player's choice (lobby FOLLOW, F3, F1 / ENHANCED SETTINGS CO-OP "Follow Host", ini `coop_follow`, default on; the host's value has no effect). It can change at any time.

* **On**: you go through every door the host takes.
* **Off**: you stay where you are and may explore other rooms. You are moved to the host only when
  you join or rejoin, when the host's game (re)starts (new game, load, continue), when your own
  game restarts (continue after a game over), at a story character switch, and at the end of a
  **story cutscene** of the host (cinema mode lasting 15 s or more). Shorter scenes move nobody, and
  a world event that would take the partner through a door is not replayed for it (it gets the
  flags only).

The training facility's security camera (Command room, 3/12) is not a door: the host looking through it
is in the bio-experiment room (3/14) only as a camera view, so you are not taken along, and a regroup due
meanwhile waits until the host is back. The camera view itself pulls nobody either, however long it lasts.

When pulled, you land at the door the host came through, not next to the host, in the room as the host has it:
some rooms change with the story (the prison yard once its gate is open), and each version is a room file of its
own (its *case*, picked by the script of the door the host took). A room that lacks the case you were in is
loaded in a case it has (before, the load waited for a file that does not exist: stuck in the load screen).

### The shared world

* World events (a lever, a switch, a door unlocked, zombies rising, a pickup that starts a
  cutscene) run once for both. In the same room both see it; a partner elsewhere finds the room
  changed when it gets there. Collision changes the event makes (a shutter that opens) end the
  same on both sides.
* Each instance runs the room it is in. The player who was in a room first runs its enemies until it leaves
  the room (or opens its menu, or a scene stops its game); the other one sees them as its partner has them.
  Then the enemies go to the player staying, as they are, and run on there. Coming into a room the partner
  is in, you see its enemies where they are from the first frame (nothing at its start positions that then
  jumps). Coming in at the same moment, the host's game runs them. Enemies the room's own scripts act on run
  in the host's game whenever it is in the room. Before, the host's game ran the enemies of a room both
  were in, whoever came first.
* Enemies killed while the joiner ran the room stay dead for both
  (within the visit; once both left, the room is loaded the game's way again, as in single player).
  Extra enemies the joiner killed stay dead for good, as the host's own kills do: before, one the joiner
  killed while the host was in another room was back on the host's next visit.
* Enemies that wait for a player to walk by (zombies that stand still and take no hits until you come
  close) wake for either of you. Before, they woke only when the host
  walked there: for the joiner they stood still and its shots went through them.
* The host reading a text (examining something, a close-up) does not stop the enemies for the joiner: they
  keep going for the joiner meanwhile, leave the reading host alone, and take the joiner's shots at once. Before,
  they stood still for the joiner until the host closed the text.

### Shared enemy control

A host rule, off by default: **Shared Enemy Control** (lobby GAME RULES: SHARED ENEMY CONTROL, F3, ENHANCED
SETTINGS CO-OP; ini `coop_shared_enemies`). The host can change it at the title and in the lobby, also with the
joiner already there, until the game starts; then it is locked until the session ends. The joiner sees the
host's choice. On, each common enemy (zombies, Cerberus, Hunter and Sweeper, Bandersnatch, anatomist) runs in the
game of the player fighting it: that player's hits and the enemy's grabs and bites react at once, without the
round trip to the partner, and the enemy changes hands between attacks. Off, the game of the player who was in the
room first runs its enemies (see "The shared world"), and a zombie's grab of the other player runs in that player's
game (it keeps running the zombie afterwards). It is new and not yet tested much on Windows and over real internet
paths. How it works: "Engaged-player ownership".

### Puzzles

* A puzzle (a switch panel, a code terminal) that either of you solves is solved for both. A partner in the same room finds the room as the solution left it: the solved
  puzzle no longer opens, a door it unlocked is open, a wall it moved has moved. Before, the panel
  or terminal could open again for the partner and then show nothing (no question, no text) and
  keep the player there, and a door unlocked by the other player stayed locked until the room was
  entered again. The solution's cutscene plays for the player who solved it (and for the partner
  when the game runs it as a world event, see above).
* A solution stays when the other player enters the room again: the Antarctic base's self-destruct
  terminal (code entered by one of you) no longer resets, so the linear launcher next door starts
  for both.
* One of you at a time: while you use a puzzle, a terminal or anything else you examined (its
  messages, its screen), your partner cannot open the same one and reads "<name> is using this"
  at the top of the screen. It is free again as soon as you are back in control.
* A lever your partner moved stays moved: the submarine's lever and the airport hangar's bridge switch
  read "<name> already used this" for you until you leave the room (before, pulling it again at once
  sent the submarine back or lowered the bridge for both).
* A card door your partner opened (the Emblem Card and Biohazard Card readers) opens for you too; before,
  it let you through but still looked closed until you entered the room again.
* Joining while the host is inside a puzzle: the joiner waits until the host is back in control
  (the game state is sent only then) and starts with the puzzle solved or not, as the host left it.

### A busy partner

A partner in a cutscene, a menu, the item box or the trade screen stays visible in its last pose
with a label above its head ("cutscene", "menu", "item box", "trading"). Enemies leave it alone
meanwhile, as the paused game does in single player. A busy host pauses its own game; the joiner's
enemies then run on its own game and target only the joiner.

### Cutscenes

A cutscene runs in each player's own game: the triggering player's, and the partner's when it is in
the same room (it replays the world event, see "The shared world"). The skip button (the game's
own, by default **Backspace** / **Back**: SELECT) skips it to its end, where the scene puts the player.

With **Skip Cutscenes Together** (lobby CUTSCENE SKIP *Together*, F3, ENHANCED SETTINGS CO-OP
"Skip Cutscenes Together"; ini `coop_skip_sync`, default on; the host's choice counts)
a cutscene both of you are watching in the same room is skipped only when **both** pressed skip:

* The first to press does not skip yet: "Waiting for <partner> to skip..." at the top of the
  screen. The partner hears a chime and reads "<name> wants to skip. Press <skip button> to skip."
* When the second presses, the host skips its scene and tells the joiner's game, which skips at
  once: both scenes end together, and each script puts its player where the scene leaves it (the
  same place on both screens). Without it, the one who skipped alone was already walking around
  while the other still watched.
* The request ends with the cutscene: a scene that ends by itself clears it.
* A partner who is not in a cutscene in your room (another room, already back in control) does not
  hold anything up: the button skips at once, as in single player. If the partner's scene ends
  while you wait, yours is skipped then.

*Separately* (`coop_skip_sync = 0`): the button skips your own scene at once, as before.

### Game over

What happens when one of you dies is the host's rule **GAME OVER** (lobby GAME RULES, F1 / ENHANCED
SETTINGS CO-OP "Game Over Rule"; ini `coop_gameover`, 0 *Each Player* (default), 1 *Both*). It can
change during a session; the joiner sees it under HOST RULES. The game's Retry (YES on "Retry?")
starts again from its **continue point**: the room scripts set it as you enter a room, saving sets it, and
a new or loaded game starts with one. **For playing the story together, *Both* is the better choice**: the
two of you always stay at the same point.

**Both**: one game over is both players'.

* When either of you dies, the partner gets the game over screen too: at once when it is in control; a
  partner in a menu, a cutscene or a door gets it when it is back in control. Being in another room makes
  no difference.
* Only the host is asked "Retry? Yes / No". The joiner's screen stays on YOU DIED until the host answers,
  and after a Yes until the host's game state comes, which the host sends once it is in control (after a
  cutscene at its continue point). A regroup or "Follow host" never pulls a joiner out of its game over
  screen: the game state takes it there (before, a regroup at the end of that cutscene pulled it and its
  game crashed).
* **Yes**: both start again from the host's continue point, together in that room, each with the items
  it had at that point. What either of you collected since lies there again, used keys are back, and the
  world and both inventories match. A joiner that joined after that point gets the items it joined with.
  A joiner still busy (menu, cutscene) when the host answered skips its own game over screen and is taken
  there once it is back in control.
* **No**: the host goes to the title, the session ends, and the joiner's game goes to the title too. The
  same happens when the session ends while the joiner waits for the answer (the host quit or the
  connection was lost).

**Each player** (default, as before this rule): only the one who died gets the game over screen; the
partner plays on.

* **The joiner dies**: Yes takes it back into the host's game, into the host's room, with the items it
  had when it died and full health (its own continue point plays no part). The world is the host's and
  went on meanwhile, so nothing it took is lost or doubled. No: it goes to the title and the session ends
  (see "Leaving and disconnecting"); the host plays on alone.
* **The host dies**: Yes restarts the host's game from its continue point, with the host's items from
  then, as in single player. The host's game is the shared one, so the world goes back with it: the joiner
  is pulled into the host's room and finds the world as it was at that point, but keeps the items it has
  now. That means:
  * Supplies and weapons the joiner picked up since then lie there again; with shared loot one of you
    can take them a second time.
  * Doors unlocked and story events since then are undone: locked again, and played again.
  * Key items go to both players, and a key used up in a lock leaves both inventories. After the host's
    Retry the host has the keys of its continue point again, so the doors locked again can always be
    opened by the host; the joiner may lack such a key (the host opens the door, or trades the key).
  * No: the host goes to the title, the session ends, and the joiner plays on alone ("The host left the
    game").

### Name tags

The partner's name floats above its head while it is in your room and in view; out of view (behind
the camera or another angle) a marker at the screen edge points at it. Option "Partner Name Tag"
(F3, F1 / ENHANCED SETTINGS CO-OP; ini `coop_nametag`, default on). The tag scales with the window height and follows the head in enhanced (interpolated) mode.

### Ping display

**Show Ping** (F1 / ENHANCED SETTINGS CO-OP; ini `show_ping`, default on): while connected, "ping N ms"
next to the frame-rate counter (alone when the counter is off). F3 and the lobby status line show
it too. The ping is the real network round trip (receive timestamps), not rounded to game frames.

### Hiding IP addresses (streaming)

**Hide IP Addresses** (F1 / ENHANCED SETTINGS CO-OP; ini `hide_ip`, default off) is for streams and
screenshots. With it on, no IP address shows on screen, yours or the partner's:

* The lobby's status and info lines (ADDRESS) and F3 (status, "Local address", the join address
  next to **Copy Join Address**) show each address as
  `xxx.xxx.xxx.xxx`. Ports, the join code and the room code stay visible, e.g.
  `xxx.xxx.xxx.xxx:7140#ABCDEFGH`. A host name typed as the join address is masked the same way.
* The co-op server's name (lobby ADDRESS, F3 Custom Server, and status lines such as "Contacting
  co-op server ...") is never masked: it is a public server, not a player's address. A server
  entered as a bare IPv4 address (a self-hosted one may be a home's) is masked like any address
  there.
* The join address fields (lobby ADDRESS / CODE, F3 Join address / Room code), and the server
  field while it holds a numeric address, show stars, also while you type or paste. In F3, **Show Addresses** reveals them until the window closes; in the
  lobby turn the option off to see them.
* Only the display changes: **COPY JOIN ADDRESS** / **Copy Join Address** put the real address on the
  clipboard, and joining uses what you typed.

`recvx.log` (and the console) still contain the addresses, for troubleshooting: do not show the
console window on stream or post the log publicly. The crash report `recvx-crash.log` masks them
(all but the co-op server's name).

### Sounds

You hear the partner's footsteps, its gun's own shot sound, its effects (muzzle flash, hit sparks,
blood, grenades, an enemy's vomit or acid aimed at it), and its voice (hits, grabs, death) in the
voice of the model it appears as. A partner holding the lighter lights the room around it.

## Loot and items

### Loot modes

The host's choice (lobby LOOT, F3 "Loot Sharing (Host)", F1 CO-OP "Loot Sharing", ini `coop_loot`; set
before the session):

| Mode | Pickups | Item box |
|---|---|---|
| **Shared** (0, default) | One pool: each item lies there once. Whoever takes it has it, the spot is gone for both and the partner gets nothing, so the two of you split the ammo, herbs and other supplies (hand them over on the trade screen). Exceptions: key items and the lighter go to both; weapons and ink ribbons with "Duplicate Weapons and Ribbons" (below). | One box for both. |
| **Individual** (1) | Each player finds and takes their own copy. | Each has their own box. |

Key items and story progress are shared in both modes. A key used up in a lock (the game removes
it) is removed from the partner's inventory too.

**Duplicate Weapons and Ribbons** (shared loot only; lobby GEAR *For both* / *Shared*, F3 and
ENHANCED SETTINGS CO-OP "Duplicate Weapons and Ribbons"; ini `coop_important`, default on; locked during a session): **weapons** (the guns,
launchers, bow gun, the combat knife when it lies somewhere) and **ink ribbons** lie there for each
player, as with individual loot: taking one does not give the partner a copy and does not take the
partner's; it stays lying in the partner's game until the partner takes it. Off (*Shared*), they are
pool items like ammunition: one copy, whoever takes it has it. Each player's own pickups of these
items are kept with that player's items: in its saves, and at the host in its saved partner
inventory (a guest joining again with *Saved with the host* finds the weapons it took gone and the
others still there). Pickups made outside a session are not known as such (see "Known limits").

What goes where:

| Item | Shared, important items *For both* (default) | Shared, important items *Shared* | Individual |
|---|---|---|---|
| Ammunition, herbs, sprays, other supplies and every other non-key item | the taker's alone; gone for both | the taker's alone; gone for both | each their own copy |
| Weapons (with the combat knife), ink ribbons | each their own copy | the taker's alone; gone for both | each their own copy |
| Key items (the game's key item kind: keys, emblems, plates, cards, jewels, ...) | both get it | both get it | both get it |
| The lighter | both | both | both |
| Files, maps | as before: the spot goes for both; maps are story progress | same | each their own; maps shared |
| Items an event hands over | see "Items from events" | | |

A partner with a full inventory leaves its copy of a key item lying in its room (it takes it later
like any pickup). If both of you take the same item at about the same moment, exactly one keeps it: the one whose
pickup reached the other first, and the host when both happened within one round trip. The other
one's copy leaves its inventory again as soon as it is back in control ("Your partner took <item>
first."). Each player's inventory is its own in every mode, so saves, saved partner
inventories, room changes and rejoins keep exactly what each player took.

### Items when joining

You join with your own inventory, never the host's. The joiner's choice (lobby ITEMS, F3 "Starting
Inventory", ini `coop_items`):

| Choice | Value | You get |
|---|---|---|
| *Saved with the host* (default) | -2 | What the host kept for you from your last visit; none: a new inventory, or, when you join again from the game you played in the host's session (the connection was lost, the host's game crashed, you left), the items you have now. In the host's lobby the row says "(available)", "(none)" or "(host: off)". |
| *New inventory* | -1 | The new-game inventory of the session's game mode. |
| A save | 0.. | The items of that save: save number - 1 (native save files), or memory card slot 0..14 (MEMORY CARD slot 1) and 15..29 (slot 2). |
| *Current Inventory* (F3 only) | -3 | Joining from your own running game keeps its items. |

### Shared item box

With shared loot both players use one item box. Both may use a box at the same time; if both take
the same entry, the host decides and the joiner's copy leaves its inventory again ("Your partner
took ... first."). If both put items into the last free places at once, the host's go in and the
joiner's item comes back: into its inventory, or, with that full too, onto the floor where the
joiner stands ("Inventory and item box full. Placed ... at your feet."). It lies there as the partner's event items do, only for
that player, kept with its game (saves too) until taken, and taking it gives back exactly that item
(its rounds, its ammunition kind). No item is lost either way. Saves keep the box as the player's
own game has it.

### Items from events

Some cutscenes end by handing the player an item (Claire's handgun in the courtyard, the Gold
Lugers, the lighter, key items such as the Music Box Plate or the jewels). Which of them the partner
gets too follows the loot mode:

| Item from an event | Shared, important items *For both* (default) | Shared, important items *Shared* | Individual |
|---|---|---|---|
| Key items, the lighter | both | both | both |
| Weapons, ink ribbons | both | the triggering player's alone | both |
| Ammunition, herbs and other supplies | the triggering player's alone | the triggering player's alone | the triggering player's alone |

An item that goes to both: a partner who watched the event in the same room gets it from the event
itself, as the triggering player. A partner who missed it gets the item **on the floor** of that
room, where the other player stood, as a normal pickup ("Take the Handgun? Yes / No") that glints
like other items on the floor. Only that partner sees it. It is kept with the partner's game (saved
with it, kept across disconnects) until taken. Nothing is given twice: a partner who was in the event,
or already holds the item (not for stackable items), gets nothing.

An item that is the triggering player's alone: nothing goes on the partner's floor; with shared
loot a partner who watched the event and got one too gives it back at once ("... belongs to your partner
(shared loot).").

Steve's swap in the training facility (3/10: he takes the sub machine guns, Claire gets the Gold Lugers): the
full scene gives the Lugers whatever the bag holds, but its skip only turns the sub machine guns in the bag into
them, and in co-op the player who walks into it often has none (the partner took them). In co-op the skip gives
the Lugers then too, and it sends them to the partner as the full scene does (`event.c bhPlItemChangeM`; single
player keeps the original game's skip).

### BioRand

There are two ([USER_GUIDE.md](USER_GUIDE.md#biorand)): **BIORAND LEGACY**, a pack of BioRand's own program in `mods/biorand`,
and **BIORAND**, a run of the built-in generator ([further down](#a-native-run-game-type-biorand)).

#### A legacy pack (Game Type BioRand Legacy)

The host chooses Game Type BioRand Legacy, or in the old lobby's GAME RULES the row
**BIORAND** (the lobby's own rule, ini `biorand`; shown only when the host has a pack in `mods/biorand`): the game
the host starts from the lobby is then a BioRand game. A game the host plays already (started with the BIORAND
screen's START, or a loaded BioRand save) counts as it is. On, both play the host's pack:

* The partner needs the same pack: generated with the same seed and options (BioRand's seed string),
  so the same room files. The host sends its pack's seed string and its BioRand CLI's checksum
  (`EV_BRSEED`). A partner without the pack, or with another one, at the title (the lobby or the title menu)
  is asked on the BIORAND screen: "Generate the host's BioRand seed N? ..."
  (the memory note and the free space as GENERATE's). **Yes** generates the host's string as GENERATE does
  ([BIORAND_INGAME.md](BIORAND_INGAME.md) "S5b"): without a BioRand CLI it asks to download it first; when
  its CLI's checksum is not the host's it warns that the pack may differ and offers the newest CLI (No
  generates with its own). It then returns to where it came from and compares the pack again: the same one
  joins, another one leaves as below. The partner's own lobby rule and seed string (recvx.ini) stay.
  **No** (or cancel, or an error) leaves. Meanwhile the session stays (both keep sending their poses), the
  partner loads no game state (one sent meanwhile is kept and loaded once the pack matches: the events behind it
  wait for it; before, it was dropped and the partner never got into a host's game already running), and the host's lobby shows
  "BioRand: asked to generate" or "BioRand: generating..." under the partner's model.
* Without that (in a game, a host that sent no seed string, or after generating) a partner
  without the pack, or with another one, is refused when it joins (or when the host turns BIORAND on) with
  "Generate the host's BioRand seed N, or ask them to turn BioRand off." ("BioRand seed N differs. Match the
  host's options and BioRand version, ..." when its seed number is the host's); the host's status
  says "... left: BioRand games do not match.".
* A partner that cannot generate packs (protocol 63, `PoseExt.caps` without `COOP_CAP_BIORAND_GEN`: Android) and
  lacks the host's pack does not leave while both are at the title: the host's lobby shows "BioRand: needs a pack
  from a PC" under its model, and the host's START GAME (also the old lobby's) refuses with "Ann plays on Android and
  cannot generate BioRand packs. Generate the pack on a PC and import it on the Android device (Import BioRand
  Pack), seed N." (`coop_biorand_need_pc`) instead of starting a game the partner cannot join. The partner's lobby
  chooses its row **COPY THE HOST'S SEED** (the seed string to the clipboard, for PASTE SEED STRING on a PC) and says
  "The host plays BioRand seed N, which Android cannot generate. Make the pack on a PC (COPY THE HOST'S SEED),
  import it here (Import BioRand Pack) and join again." (the old lobby and F3 add it to the status line); it asks for no
  game state meanwhile. With the same pack it
  joins as any partner. A host already in its game: the partner leaves with "Generate the host's BioRand seed N on a
  PC and import it here (Import BioRand Pack), or ask them to turn BioRand off.". An Android host plays BioRand only
  with an imported pack; a desktop partner without it is offered to generate it as above.
* The partner's game follows the host's choice for the session whatever its own setting (its own setting is
  back after the session); HOST RULES shows BIORAND while it is on.
* QUICK START is off and hidden (the pack has its own start inventory). A partner without a game of its own
  starts with the pack's start inventory, as the host's new game did (room 0/0's block, run by the game's own
  item actions on its inventory).
* Randomized pickups count by the item they give, not by their model: important items for both
  (`coop_item_taken`), the partner's event items shown in a room (`grant_slot`, `grant_model`).
* Loading a save from the lobby's START made with another BioRand state asks first (START again loads it).

#### A native run (Game Type BioRand)

Both need the same run folder ([BIORAND_NATIVE.md](BIORAND_NATIVE.md); proofs: [BIORAND_INGAME.md](BIORAND_INGAME.md) "M9"). Android
players can host and join it as any other. The host sends `br` 1, `br_seed` = `COOP_BR_RUN` (bit 31) | its seed and `br_id` = the run id's low 32 bits.

* The partner's game takes the run when its `mods/biorand-runs` has it, in the lobby and for a host already playing.
* Else it stays in the lobby, asks for no game state and says "The host plays BioRand run 1/84da55. Copy the host's run
  code, then PASTE RUN CODE."; the host's lobby shows "Needs the run code" under its model. The host's row **COPY RUN
  CODE** puts one line of text on the clipboard (seed, generator version, options); the partner's row **PASTE RUN CODE**
  generates the same run from it. A code of another seed or another generator version is refused with the reason.
* START GAME generates the host's run if needed, then gives the partner's game two seconds to find it; without it the
  host stays in the lobby, on COPY RUN CODE.
* A partner already in a game of its own leaves with "The host plays another BioRand run (1/84da55).".
* A door unlocked by either is unlocked for both: runtime locks are event flags (`EV_FLAGS`), as the game's own.
* The enemies, cast and voices are the host's (`EV_EOPTS`), as its run has them. The hub's CREATE GAME has no native run
  yet, and the spoiler log (F8) stays closed in co-op.

**The next protocol** (not worth a bump alone; take it with the next change that needs one): `EV_RUNCFG`, the host's run
code or configuration sent to the partner, so it is offered to generate it without the clipboard; a cap bit
`COOP_CAP_BIORAND_NATIVE`; a value of its own in `PoseExt.br` for a native run instead of `br_seed`'s bit 31 (seed
2147483647 is sent without the bit today, or it would read as an unknown legacy pack).

Stack Rifle Ammo is on for both while BioRand is on. Off, the game is the normal one for both, packs or not.

### Quick start

The host's rule **QUICK START** (lobby GAME RULES, EXTRA EVENTS; F1 / ENHANCED SETTINGS CO-OP "Quick
Start"; ini `coop_quick_start`, 0 *Off* (default), 1 *On*) skips two chores at the start of a new game. With it
on, a new co-op game starts for both of you with:

* the **manual** already read: it is not in your bag, and it stays readable under FILE, as after reading it;
* the **combat knife** in your bag, where the manual was;
* the knife's table in the first room empty: its spot counts as taken.

Each player gets their own knife. Who sees the table empty follows the loot mode as for any weapon: with
"Duplicate Weapons and Ribbons" (the default) each player's own spot, otherwise the one spot taken for both.

It applies to new-game inventories only: the host's new game (the lobby's START with a new game, or a new game
while hosting), and a partner joining with a new inventory (ITEMS *New inventory*, or *Saved with the host* when
the host keeps none for it). Loading a save, continuing and joining with saved items change nothing. The joiner
sees the rule under HOST RULES. Default off: the game starts as the original does unless the host asks for it.
Outside a session the rule plays no part.

### Metal detector

The prison's metal detector room (where you have to put metal items in a security box before
walking through) is the host's rule **METAL DETECTOR** (lobby GAME RULES, EXTRA EVENTS; F1 / ENHANCED SETTINGS
CO-OP "Metal Detector"; ini `coop_skip_detector`, 1 *Skipped* (default), 0 *Original*). It
can change during a session; the joiner sees it under HOST RULES.

**Skipped**: both of you walk through with your weapons, the lighter and everything else. The
detector never goes off (no "!" stop, no alarm, the shutters stay open), and the two security
boxes stay shut. Coming back to the north box does not remind you to take your items. Nothing else
in the room changes: its doors and the way on are as after a clean pass, which in the original sets
nothing either.

A security box that still holds items (put there before the rule applied: an earlier game, a save,
playing alone before joining) opens as usual until you have taken everything out; then it stays shut
too. Nothing is moved for you, so nothing can get lost. An alarm that already went off (a save made
with the shutters down) is released at its switch, as in the original.

**Original**: as in single player. Outside a session the rule plays no part.

### Extra item boxes and herbs

**Extra Item Boxes and Herbs** (lobby GAME RULES, EXTRA EVENTS **BOXES/HERBS**; F1 / ENHANCED SETTINGS
GAMEPLAY and BioRand's EXTRA OPTIONS "Extra Item Boxes and Herbs"; ini `extra_objects`, default off): four more item
boxes and eight blue herb planters in some rooms ([DEV_PLACEMENTS.md](DEV_PLACEMENTS.md) "Extra item boxes and
herbs"), useful with the randomizers. In single player it is your own setting; in co-op the host's counts for both
players (the joiner's lobby shows it read-only), and it can change during a session (the objects come or go in the
room you are in).

Both players see and use the same objects. An extra box is a box like every other: with shared loot it is the one
shared box (both may have it open at the same time, as at any box; see "Shared item box"), with individual loot each
player's own. A planter cures only the player who uses it, as often as you like; while one player is at it, the
other is told "<name> is using this", as at a puzzle.

### Saving without ink ribbons

**Free Typewriter Saves** (lobby INK RIBBONS *Not needed*, F3 and
F1 / ENHANCED SETTINGS GAMEPLAY "Free Typewriter Saves"; ini `no_ink_ribbon`, default off): a typewriter
offers to save without an ink ribbon ("Use an ink ribbon? Yes" opens the save screen) and saving
uses none up; ribbons you carry stay. In single player it is your own setting; in co-op the host's
counts for both players.

## Trade screen

Standing next to your partner (same room, within about 3 m, both free: no menu, event, door or
grab), press **Trade (Co-op)**: **T** on the keyboard, **left stick click** on the gamepad
(rebindable; ini `key_trade` / `pad_trade`). The partner hears a chime and reads "<you> wants to
trade - press T / Left stick press" at the top of the screen and in your name tag. When it presses
its key, the trade screen opens for both. A request ends when you press again, walk apart, after
12 s without an answer, or when a grab, menu or event starts. Both asking at once also opens it.

**The screen**: your inventory on the left ("YOU"), the partner's on the right, in the game's look
(item icons, counts, "E" on the equipped weapon). The world behind is dimmed, not paused.

* **Offer**: move the cursor to a cell of your own (an empty one to only take) and confirm (or click
  it). Confirm it again (or CONFIRM) to be **ready**. The offer stays while you move the cursor,
  hover with the mouse or switch windows; only **Cancel** (the key, a right click or the CANCEL
  button) takes it back.
* **Request**: confirm a cell on the partner's side to ask for that item; again withdraws it. The
  partner sees the cell marked (WANTED) and "<you> requests: Handgun Bullets"; a click on that line
  offers it. A request moves nothing by itself.
* **Swap**: when both are ready on the same pair the items swap: "Traded X for Y.", "Gave
  X.", "Received Y.". A stack goes whole and joins a stack of the same kind. The screen stays open.
* **Cancel** steps back one thing at a time (your request, your offer, the partner's request:
  declined) and then leaves. **LEAVE**, walking apart or losing the partner closes it for both,
  nothing changed.

Rules: a **two-slot item** (rocket launcher, rifles, Gold Lugers, sub machine guns) needs two free
cells on the receiving side after its own item left ("No room for Assault Rifle. Free two
inventory spaces."). An **equipped weapon** cannot be traded ("Unequip your Handgun in the
inventory first."). Key items trade like any item. The **lighter** lives in its own slot and is not
offered.

While you are in the screen you stand still and the partner treats you as busy. With **Pause
Enemies During Trades** (lobby TRADING, F3, F1 CO-OP; ini `coop_trade_freeze`,
default on) the room's enemies stand still while both screens are open; effects already flying keep
flying. A trade cannot start while either player is held by an enemy ("Finish menus, scenes or enemy
grabs before trading. Both players must be free.").

Input: as in the inventory (d-pad/stick or keys move, confirm, cancel; the status button / Tab in
third person jumps to the other side). Mouse: hover moves the cursor, a click on one of your cells
offers it, on the partner's requests it.

An item is never lost or doubled: if the connection drops mid-swap, the next session settles it
(see "Trade transactions" in part 2); an unanswered offer returns to your inventory (or item box)
when the session ends.

### Trading from the F3 window

F3's Trade section still works: choose an item (not the equipped weapon or a two-slot item) and a
count (stacks can be split), **Offer**; the partner sees **Accept** / **Decline**. The item is held
while the offer is open and comes back if it is declined or taken back (**Withdraw Offer**).

## Saved partner inventories

The host keeps each partner's items (inventory, item box, pending event items, weapons, health,
status) per player, with its saves:

* Every installation has a random **player id** and a **secret**, made once: the id in `recvx.ini`
  (`coop_player_id`), the secret in `recvx.key` beside it (`coop_player_key`; readable by you alone, moved there
  from an older `recvx.ini` at the first start). Keep both and do not give the key file away. Separate
  save folders are separate players.
* While you play in the host's game, your items are sent to the host as they change (at most once a
  second). When the host saves, the records are written next to the save (removed when there are
  none): `<save dir>/saves/NNN.coop-partners.bin` for save file NNN, or
  `<save dir>/coop-partners-nn.bin` for memory card slot nn (MEMORY CARD slot 2's saves: nn 15..29). A game started from that save has them again; a new game has none.
  Up to 16 players per playthrough (the oldest goes first).
* Joining with *Saved with the host*: "Restored your saved items from the host"; none: "No saved
  items at the host - starting with a new inventory". A new inventory or a save chosen explicitly
  wins over the record and becomes the new record. With shared loot the item box stays the host's.
* Setting **Remember Partner Items** (F1 / ENHANCED SETTINGS CO-OP, F3; ini `coop_remember`,
  default on). Off: "The host keeps no saved items - ...".
* Trust: the records are the host's data on the host's disk; the joiner trusts its host (as it
  must anyway). Someone who knows your player id and the host's join code could claim your saved
  items at that host; taking over a running session needs the secret.

## Rejoin after a crash

If your game crashes or is killed, start it again and join: you get your place and your saved items
back at once ("Player joined again ... the stale session is replaced" on the host), whatever ITEMS
says. Directly, the host recognises you by your player id plus a tag only your secret can make;
through a server the server gives you your old place the same way. A name alone, or an id without
the tag, takes over nothing.

If the host's game crashes, the host starts it again and loads its last save; you join again from
your game (F3 Join, or from the title). You get the items the host saved with that save, as the world
is that save's again. If that save has none of yours (saved before you joined), you keep the items you
have ("No saved items at the host - you keep your current items"); before, you started again with the
new-game inventory of the character (in Chris's part his starting items).

## Remove partner

Host: lobby **REMOVE PARTNER** or F3 **Remove Partner** (while a partner is connected or
not responding). It ends the session with that partner and frees its place; a partner still there
reads "The host removed you. You can join again.". Through a server the room
and its code stay. The same code works again at once.

## Leaving and disconnecting

Every way out ends the session on both sides; hosting or joining again works at once (same port too).

| Way out | This side | The partner |
|---|---|---|
| Leaving the lobby (BACK from step 1, cancel, right click; not START THE GAME) | session stopped | "The host closed the lobby" / "<name> left" |
| LEAVE, CLOSE THE LOBBY, F3 Disconnect | session stopped | as below |
| Quitting, closing the window | goodbye sent at exit | as below |
| Back at the title from a game of this session (game over "No", OPTION's RETURN TO TITLE) | "Returned to title. Co-op session ended." | as below; with GAME OVER *Both*, a joiner at or heading for the shared game over goes to the title too |
| Goodbye from the host | | joiner: "The host closed the lobby" / "The host left the game"; in game it plays on alone |
| Goodbye from the joiner | | host: "<name> left - Hosting on port 7140. Waiting for a partner."; in game it plays on alone |
| Crash, network gone | | after 3 s "... is not responding"; after 15 s joiner: "Lost the connection to the host", host: back to waiting ("The partner timed out") |

Grabs, trades and held items of a partner that leaves are resolved: a zombie the joiner was being
grabbed by is released on the host, an unanswered trade item returns to its owner.

## Enemy options in co-op

The host's enemy options (EXTRA ENEMIES, LAYOUT, RANDOMIZER, VARIETY with its ENEMY RATES, TYPES PER ROOM, EVENT ENEMIES, SEED, and the
CUTSCENE CAST page; F1 / ENHANCED SETTINGS GAMEPLAY, lobby GAME RULES, RANDOMIZER) count for both: both
players see the same cutscene cast, picked from the host's seed (the joiner's own cast settings do not
count while it is joined). Claire and Chris are not cast: each screen shows them with its own player's look for
them (that player's "Character Model", or its BioRand "Randomize Played as" pick for that character), as each
screen's cutscene doubles are its own ([ACTORS.md](ACTORS.md) "Cutscene cast"). The joiner's lobby shows them (read-only) before the game
starts; changes in game take effect at the next room load on both sides. Enemies the host adds
appear in the joiner's game in the same slots. Details: [ENEMIES.md](ENEMIES.md).

## You appear as

"Character Model" (lobby MODEL, F3, F1 / ENHANCED SETTINGS APPEARANCE; ini `coop_char`) chooses your model: the
character you play, the character you play in its cutscene model ("Current Character (Cutscene)": sent to
the partner as that cutscene model, no protocol change), Claire, Chris, Steve, Wesker, Claire's second
costume, or a story-cast, creature or zombie model. Your partner sees you as that model, and so do you (also in single player). The
partner's voice follows its model. Both players need the same build. "Custom Cutscene Model"
(`appear_in_cutscenes`) counts for your own screen: off, your cutscenes (also one replayed from
the partner's event) show the real Claire or Chris. What the partner sees of you follows the character you play:
after a story switch (Claire -> Chris) your model for Chris is sent ("Character Models" Per Character: your
"Chris's Model"; BioRand's "Randomize Played as" with "Per Character": your Chris pick; a co-op guest's look is
always its own choice). Each player chooses for themselves: with Per Character (lobby MODELS, F3, F1 / ENHANCED
SETTINGS; ini `appear_per_char`, `appear_claire`, `appear_chris`) one model for Claire and one for Chris, and
the partner sees the one for the character you play. Claire or Chris shown in a cutscene of the other one's
part is drawn on each screen with that screen's player's look for them ([ACTORS.md](ACTORS.md) "Cutscene
cast"), so nothing more is sent: no protocol change. Models, voices and cutscene behaviour:
[ACTORS.md](ACTORS.md).

## Local co-op on one PC

Two copies of the game side by side, one hosting, one joining over localhost:

1. Start each with its own save folder (its own `recvx.ini`, saves and player id):
   `recvx --save-dir save1 game.iso` and `recvx --save-dir save2 game.iso`.
2. One hosts (MULTIPLAYER or F3, port e.g. 7140; or `--coop-host 7140`), the other joins
   `127.0.0.1:7140#CODE` with the host's join code (or `--coop-join 127.0.0.1:7140#CODE`).
3. Per window, F1 > Controls > **Input Devices** (ini `input_source`): e.g. window 1 *Keyboard and
   Mouse*, window 2 *Gamepad Only*; or both *Gamepad Only* with **Gamepad** (`input_pad`) 1 and 2.
   *Gamepad Only* keeps working while another window has focus; keyboard/mouse plays in the window
   you last clicked. Drag each window to its monitor (F11 fullscreen works per window).

More on input sources: [USER_GUIDE.md](USER_GUIDE.md).

## Settings

CO-OP page of OPTION > ENHANCED SETTINGS and F1 (plus F3 and the lobby). Settings marked "host"
(under HOST RULES) count only on the host; "locked" ones cannot change during a session. F3 has every
host rule of this table but the enemy options (those are in the lobby's RANDOMIZER page), Headshots & Piercing
and the APPEARANCE page's Character Models (Same for Both / Per Character) with the model rows.

| Label | ini key | Values (default) |
|---|---|---|
| Character Model (APPEARANCE page) | `coop_char` | model index (0: Current Character; 4095: Current Character (Cutscene)) |
| Partner Name Tag | `coop_nametag` | 0/1 (1) |
| Show Ping | `show_ping` | 0/1 (1) |
| Hide IP Addresses | `hide_ip` | 0/1 (0); see "Hiding IP addresses" |
| Follow Host (joining player) | `coop_follow` | 0/1 (1) |
| Loot Sharing (host), locked | `coop_loot` | 0 Shared, 1 Individual (0) |
| Duplicate Weapons and Ribbons (host), locked | `coop_important` | 0/1 (1); shared loot only |
| Skip Cutscenes Together (host) | `coop_skip_sync` | 0/1 (1) |
| Game Over Rule (host) | `coop_gameover` | 0 Each Player, 1 Both (0); see "Game over" |
| Metal Detector (host) | `coop_skip_detector` | 0 Original, 1 Skipped (1); see "Metal detector" |
| Quick Start (host) | `coop_quick_start` | 0/1 (0); see "Quick start" |
| Pause Enemies During Trades (host) | `coop_trade_freeze` | 0/1 (1) |
| Shared Enemy Control (host), locked in game | `coop_shared_enemies` | 0/1 (0); see "Shared enemy control" |
| Remember Partner Items (host) | `coop_remember` | 0/1 (1) |
| Connection, locked | `coop_conn` | 0 Automatic, 1 Direct, 2 Server Relay (0) |
| Host Port, locked | `coop_port` | 1..65535 (7140) |
| Automatic Port Forwarding, locked | `coop_upnp` | 0/1 (1) |
| Free Typewriter Saves (GAMEPLAY page; co-op: host) | `no_ink_ribbon` | 0/1 (0) |
| Extra Item Boxes and Herbs (GAMEPLAY page; co-op: host) | `extra_objects` | 0/1 (0); see "Extra item boxes and herbs" |
| Extra Enemies (GAMEPLAY page; co-op: host) | `enemy_extra` | 0..8 (0); see [ENEMIES.md](ENEMIES.md) |
| Randomize Voice Lines (GAMEPLAY page; co-op: host) | `voice_random` | 0/1 (0); see [ACTORS.md](ACTORS.md) "Voice lines" |
| Headshots & Piercing (THIRD PERSON page; co-op: host) | `tps_headshots` | 0/1 (1); see [THIRDPERSON.md](THIRDPERSON.md#headshots-and-piercing) |

Kept in `recvx.ini` without a menu row of their own: `coop_join` (last address or room code),
`coop_server_choice` (eu, us, custom, none; Co-op Server), `coop_server_custom` (Custom Server), `coop_server` (the server in effect, for older versions; with `coop_server_version`, see "Playing through a co-op server"), `coop_name`, `coop_items` (-3.., a save as in the ITEMS table), `coop_start` (0..2
new game normal/easy/very easy, 3 + n save n: native number - 1 or card slot), `coop_player_id` (`coop_player_key`: `recvx.key`). The room password is never saved.

---

# Part 2: Reference

## Architecture

### Code

| File | Role |
|---|---|
| `pc/glue/coop_glue.c` | The session: pose, events, world events, loot, trade, saved inventories, `coop_frame`. Game thread. |
| `pc/glue/coop_look.c` | The partner's stand-in (model, look, sounds, `coop_control_remote`, `coop_draw_remote`); the host's cast, Enemy Models and enemy options to the guest. |
| `pc/glue/coop_own.c` | Who runs each enemy: hand-overs (`own_*`, `own_types`, EV_ESTATE), grabs and holds across the games, hits passed on, the hand-in (`hin_*`), kills (`gone_*`). |
| `pc/glue/coop_snap.c` | Enemy snapshots (`build_snapshots`, `snap_prioritise`) and their playout (`apply_snapshots`); the enemy step hooks (`coop_enemy_begin/end`, puppets). |
| `pc/glue/coop_fx.c` | Effects (EV_FX, FX_CALL, FX_POOL). |
| `pc/glue/coop_int.h` | What the co-op files above share (private to them). |
| `pc/glue/coop_testaids.c` | Test aids of `coop_frame` (headless runs), `ptr_scan` (RECVX_COOP_PTRSCAN). |
| `pc/glue/lobby_glue.c` | Title menu entry and lobby screen (game thread, the title task). |
| `pc/glue/trade_glue.c` | Trade screen drawing and input. |
| `pc/src/net/coop_proto.c/.h` | Wire format and every receive check; no game state (tested by `pc/tests/test_coop.c`). |
| `pc/src/net/net.c/.h` | Non-blocking IPv4 UDP socket, receive timestamps, threaded DNS. |
| `pc/src/net/portmap.c` | UPnP (miniupnpc) / NAT-PMP (libnatpmp) port mapping on a worker thread. |
| `pc/src/net/rendezvous.c`, `rdv_proto.h` | Co-op server client: rooms, hole punching, relay, encryption ([SERVER.md](SERVER.md)). |
| `pc/src/host/coop.h` | `CoopState g_coop` (settings, requests, published status). |
| `pc/src/host/overlay.cpp` | F3 window, name tags, ping. |
| `pc/src/host/lobby_io.c` | Lobby text input, clipboard, save listing and partners files of the active save system (`lobby.h`). |

There is no network thread. `coop_frame()` runs once per game frame at the frame hand-off
(`pc/src/ps2/libgraph.c`, the 30 Hz tick boundary on the game thread): it takes overlay requests,
receives, applies, runs the session logic and sends. Other threads read the state only through
`coop_status_get()` (one `CoopStatus` copied whole under a lock per frame).

Decomp hooks (all `#ifdef TARGET_PC` + `if (coop_on)`): `game.c bhMainSequence` after
`bhControlPlayer` (`coop_control_remote`: our pose, the partner's animation) and after the frame's
drawing (trade screen), `game.c bhAllDrawModel` (`coop_draw_remote`), `eneset.c bhControlEnemy`
around `bhJumpEnemy` (`coop_enemy_begin/end`), `event.c bhControlEvent` (`coop_scd1` in place of
`bhScenarioCheck(scd1)`), `effect.c` / `effsub3.c` (effect mirroring), `sub1.c GetItem`
(`coop_item_granted`), `event.c bhItmCk` (`coop_item_taken`: a pickup, for important items),
`pad.c bhSetPad` (trade input; `coop_skip_pad`: the skip button), `sdfunc.c` (the partner's voice bank),
`ps2_NaTextureFunction.c njReleaseTextureAll` (`coop_textures_released`), `system.c
bhSysCallMonitor` before a character switch releases the player's textures (`coop_player_unload`,
also without co-op), and the title menu in
`adv.c` / `system.c` (the MULTIPLAYER row and the lobby mode), `event.c bhControlEvent` before scd1
(`pc_detector_scd1`) and `event.c bhPlItemCheck` (`pc_detector_skipped`) for the metal detector
(`detector_glue.c`, see below), `system.c bhSysCallMonitor` after a new game's `AllItemInit` (`pc_quick_start`,
see "Quick start" below). Not co-op only: `event.c
bhPlItemCheck` and `ps2_McSaveFile.c mcWriteStartSaveFile` ask `pc_no_ink_ribbon()` (the setting,
in co-op the host's rule) whether a typewriter needs and uses an ink ribbon, and `extras_glue.c` asks
`pc_extra_objects()` (`OPT2_EXTRA_OBJECTS`, the same way) whether the rooms get the extra boxes and planters, and
`tps_glue.c` asks `pc_headshots()` (`OPT2_HEADSHOTS`, the same way) for third person's "Headshots & Piercing"
([THIRDPERSON.md](THIRDPERSON.md#headshots-and-piercing)): the shooter's head damage and piercing, and the head
bursts of the side running the zombie.

### How the game represents the player

The game has one player: `BH_PWORK ply; BH_PWORK* plp = &ply;` with thousands of `plp`
references (player code, enemies, events, camera cuts, doors). Enemies have no target field; they
read `plp`. Per-character state lives in `sys` (`ply_id`, inventory `itm[ply_id*16]`, item boxes in
`itm[64..223]`); pad input only via `sys->pad_*`.

Co-op uses a **context swap** in glue code instead of touching those references: it saves and sets
`plp`, `sys->ply_id`, the player model and motion buffers and `freemem`, then calls the stock
functions for player 2. The partner (`ply2`) has static buffers in the game's address window and is
loaded with the stock loaders (`bhReadPlayerData`, `bhReadWeaponData`) from its own part file, so
its motion numbers always index the set they came from; a different mesh ("Character Model") is
loaded over it.

### Netcode model

Hybrid, not lockstep (libc `rand` in hundreds of enemy calls and menus that pause the simulation
rule lockstep out):

* **Each player is authoritative for its own player**: movement, camera, doors, collision run
  unchanged; the pose goes to the partner every frame.
* **The host owns the session**: the game state a joiner loads, the session options, conflicting flag
  changes, the shared item box, trade commits, and who runs a room's enemies when both come in at once.
* **The player first in a room runs its enemies** until it leaves (protocol 56, "Who runs the enemies");
  in a room of its own each game runs that room's enemies.

### Pose and the partner's model

Every datagram starts with the sender's pose: room, position, angles, motion, frame, blend, weapon,
hp, modes, motion set (own, room, or an enemy's while grabbed), busy state, voice counter, hit/held
flags, aim pitch and floor. The receiver plays the motion on the partner's model with `bhSetMotion` (add 0)
and `bhCalcModel` and draws it with `bhPutModel` when both are in game in the same stage/room and room case, both
players are visible and no door transition or event runs. **Aim pitch**: the fixed cameras' aim up/down
is a motion of its own and arrives with the motion number; third-person free aim keeps the straight
motion and bends spine and chest (`tps_calc_model`, [THIRDPERSON.md](THIRDPERSON.md#free-aim-pose)), so
the sender puts that bend's pitch (`tps_aim_pitch`) into `Pose.pflg`'s spare bits (6 bits, about 2
degrees a step) and the receiver eases towards it (half the way per frame) and bends the partner's model
the same way (`tps_bend` after its `bhCalcModel`, and on its gender-matched copy and "Character Model"
model through `actor_source`): arms, head, both weapons and the muzzle flash follow. **Legs under the aim**: with "Move While
Aiming" ([THIRDPERSON.md](THIRDPERSON.md#moving-while-aiming)) the sender walks with the weapon raised; its pose
carries the weapon motion, and `Pose.legs` / `legs_frm` the walk its legs play under it (which walk, its frame, the
hips' turn). The receiver eases them in and out as the sender does and poses the partner's legs with `tps_legs`
after its `bhCalcModel` (and on the gender-matched copy); the position arrives as always. **The partner's playout**: the
stand-in shows the partner's pose of the frame P its enemies are shown at ("Enemy playout"), not the newest one: every
pose is kept under its frame (`CoopPoseHist`, the last 16), and `coop_pose_at` gives P's, else the one between the poses
before and after it (a lost datagram: position, angles and, in one motion, its frame), else the last one carried on at
the last two's rate for at most 2 frames (a late one), else the last one held. It makes up nothing while the partner is
hit, held or grabbed (`pflg & 6`, another motion set), between two motions or across a jump of 2 m a frame: then the
frames show as they came. Its room, what it is busy with, its look and its sounds and shots stay the newest pose's
(`pose_shown`). Before, each pose was applied as it came: at every lost or late datagram (1.6 % over a real path) the
stand-in held for a frame and then made two frames' way in one, and with +-20 ms of jitter it alternated between 0 and 2
poses a frame. Measured (the host walking, the guest watching, 800 frames, about 336 of them with the host moving; a hold:
the stand-in moved under 25 % of the host's step, a jump: over 175 %): 80 ms +-20 ms, 2 % loss, direct: holds 67 -> 1,
jumps 56 -> 0; the same through a local server's relay: 102 -> 1, 83 -> 0; 150 ms, 5 % loss: 9 -> 1, 12 -> 2. The cost: what the stand-in shows is as old
as the enemies (the playout's margin; 0-1 frames more than the newest pose). Test aid `RECVX_COOP_PARTNER_RAW=1`: the
newest pose, as before. Hair (Claire) and Wesker's piece get
private object work. The partner's lighter gets the arm IK, its own flame and room light slot 3 (a
slot no game code uses), so both can hold one. Footsteps and shots play from flags in the pose; the
partner's weapon's arms sound bank is loaded beside ours (programs `0x40 + n`).

### Enemies: the room's runner and puppets

* **Who runs the enemies** (protocol 56, `coop_glue.c` "Who runs the enemies", `own_*`): the player who was in a room first
  runs its enemies (its game steps their AI and sends their snapshots); the other one shows them as puppets. That stays so
  until the runner leaves the room, opens its menu or plays a scene that stops its enemies (for `PAUSE_LEAVE`, 8 frames:
  `sp_flg` 0x2 off), while the other plays in the room: then it hands every enemy it runs to the player staying (EV_ENEOWN 1,
  "Hand-overs" below), who runs them on as they are. Before (protocols up to 55), the host's game ran the enemies of a room
  both were in, whoever came first: the host coming into a room the guest ran took them over (the hand-in, at first from the
  room's start positions), and the host leaving left the guest's game to run them on from the pose it was shown (its own
  work of them stale: a Black Widow jumped 47 units). Who is first is decided at each room load (`coop_room_loaded`, also
  the same room again): the partner in the room then (in game there, or in its menu, the item box or a scene; not in a door:
  `BUSY_DOOR`) makes us second, else we run them. Both coming in at once: the host decides, it ran the room unless the guest
  was in the room when the host's room loaded, and refuses the claims of a guest that thought otherwise (EV_ENEOWN 2, also
  after both loaded the room again at a Retry; its copies then show the host's). A slot that comes up later (an extra at the room's first frame, a spawned enemy, a slot
  used again) is the room's runner's (`dflt`; a boss or a part of no hand-over type that comes up while both play in the
  room - Alexia 2's babies - is the host's game's, which runs the fight); a linked part (a zombie's upper half and limbs, a Black Widow's legs) always
  goes with its body. The records the room's scripts act on (`enemyopt_glue.c enemy_rec_scripted`) are the host's whenever it
  plays in the room: a guest that runs one hands it to the host when the host comes (its state rules: `hin_ok`, the table
  of "The guest's room"), and gets it back when the host leaves, stops its enemies, or is at its game over screen (the guest then
  keeps it until the host is in sight again: `BUSY_EVENT`). What the partner gave because its game stopped does not go back as ours stops too (both at
  their game over screens: `got_left`), until it plays again. Shared Enemy Control moves the common enemies between the
  two by engagement on top of this ("Engaged-player ownership"). Logged "coop: own: ...".
* **Waiting for the runner's state** (protocol 56): our copy of an enemy the partner runs is not shown (`mdflg` 1, its shadow
  and effects with it), cannot be hit and is not in the way (`flg` 0x60 off) and does not step, from its Init until the runner's
  state of it is here (its first snapshot applied, or a hand-over to us). Both games send the snapshots of the enemies they
  run all the time, also with the partner in another room, so the player coming into a room has the runner's state of its
  enemies at its first frame there (the playout's frames: `snap_room`, the partner's room of the kept snapshots). Before,
  the coming player's own copies stood at the room's start positions (and the guest's ran their own AI) until the
  runner's first snapshot or the hand-in answer, then jumped: 5 to 16 visible frames, up to 205 units at 80 ms. The guest's
  own entry scene no longer runs the host's enemies locally either (only one its event drives: `event_driven`, which is shown
  and runs in its game; the host takes back one its own event drives, once the guest's state of it came or 30 frames after
  its room was ready, not while it is in a door). Protocol 57: the guest's copy of such an enemy that its scene (cinema) takes starts from the
  runner's state (the snapshot of the frame its event takes it, `evd`; an event task that holds an enemy as its work in play -
  Alexia 2's babies - runs it as before) and, when the event lets go, is eased back to the runner's
  (`OUTAGE_EASE`) from where the event left it. Before, it ran from where its record put it, with its own health, and jumped
  at the event's end (a Sweeper in 1/12: 101 units; a Cerberus the scene held: 25), and the host took one back at once when
  its door had lasted more than 30 frames, from its record's place (55 units), or gave and took it back every other frame in
  its door out of the room. The host's copy of one the guest runs stays hidden until the guest's state of it came also while an
  event of the host's drives it (protocol 57; before, it stood a frame where its record put it at the host's entry).
* **The guest's room**: the host that comes into a room the guest runs asks for the guest's claims (EV_ENEOWN 5
  `COOP_ROOM_CLAIM`); its copies are the guest's meanwhile (`prov`), shown as the guest's snapshots say. The guest claims each
  enemy it runs (EV_ENEOWN 3, see "The hand-in" below for what is claimed) and says when it is done (5 `COOP_ROOM_DONE`); the
  host answers each (4: its copy is the same enemy, the guest runs it; 2: not, the host's runs) and runs every one not
  claimed (a boss of a fight, one an event drives, one hidden). Not answered within 150 frames: the host runs them all and
  tells the guest (`COOP_ROOM_HOST`). Both come in at the same moment (each found the room empty): the guest claims unasked, the host
  refuses each and says `COOP_ROOM_HOST` too, so what comes up later (added enemies, at the room's first frame) is the host's as well;
  before, both games ran those, each its own. The host's Continue or loaded save with the guest in the room: the guest answers with its
  claims, then loads the room again with the host's state; sending that state takes everything back (`own_state_sent`); before,
  neither game ran what the guest had claimed, and the guest did not see it, for 10 s.
* **Hand-overs** (protocol 56): EV_ESTATE chunks with the enemy's state (`ene_pack`, packed: `coop_zpack`, "Events") and
  EV_ENEOWN 1 (`stflg_b`: the giver's frame F of the state; `pset` 1: the giver leaves the room; `tid` 0: without its state).
  The receiver takes it only as the same enemy (type and look, the same upper half; not one an event of its own drives, not
  in a door) and puts the state into its copy at once; that copy stays a puppet until the playout shows frame F (`own_frame`:
  `playout.P` >= F), then it runs from there and says so (EV_ENEOWN 6, with its own frame R0). So the player taking it sees
  no gap and no jump: the frames before F come as snapshots, the state is F's. The giver runs it on until that 6 comes (make
  before break): its snapshots go on meanwhile, and a hit it takes then is passed on to the receiver (EV_ENE_HIT), which runs
  it from F, so each hit is applied once. On the 6 the giver shows it as a puppet; its kept frames of the slot from before R0
  go, at every change of hands (`owners_sync`, `keep_from`; before, frames of the old runner could be shown after a
  hand-over: 43 to 74 units there and back with Shared Enemy Control). A giver that leaves stops running it at once (its game
  does not step its enemies any more); its enemies are the room's until its next room loads (`run_room`), so the hand-over
  may take a few frames of its door. One not in a state to go with its state (`hin_ok`: a grab, stairs, mid-attack for most
  types) goes without it after `LEAVE_WAIT` (15) frames of the menu, at once in a door (a boss, or a part without a work we
  send, no type of `own_types`, does not go in a menu or scene at all: it stays the runner's, stopped as in single player;
  before, the partner's game ran it on from its puppet's pose, its Move from the start - Alexia's fight reset; in a door a
  boss goes with its state since protocol 57, below); the receiver lets it go from its
  puppet (`unhold`: a zombie stands, another type of the hand-overs starts its Move, a boss goes on from its puppet's modes), and a hit its copy had not taken yet goes after it. An
  enemy an event of the leaver drives goes too in a door (the event ends there). Refused (EV_ENEOWN 0): the giver runs it on
  (2: the receiver runs it already); no answer in 10 s: the same. The replies are stamped with the enemy's room (a receiver
  in its door is in the next one already). Protocol 57: a boss (Gulp Worm, Alexia 1, Alfred, Monster Steve and his knights:
  `own_types` shared 2, their works from their Inits, their pointers kept) goes with its state when its runner leaves through a
  door, in any state, with the bits of `sys->rm_flg` its steps set for the room's script (`rmf`: the Gulp Worm's and Alexia
  1's 0x1); before, it went without its state and the receiver ran it on from its puppet's modes with its own stale work (the
  Gulp Worm jumped 188 units where it moves 39). Alexia 2 (a work of 992 bytes with 50 heap pointers of her vertices, larger
  than an `EV_ESTATE` enemy) and her parts still go without it, and so does Alfred in a motion of his set that the
  receiver's copy has not loaded (seen in 3/1: motion 4 of his set is empty in the game that did not start the fight; the
  receiver's `ene_unpack` refuses a state whose motion it cannot play); a boss still stays with its runner in its menu or scene (it
  waits there, as in single player). Not taken during a network outage (the giver runs it on meanwhile), and one whose
  frame F the playout passed more than `TAKE_STALE` (15) frames ago (it came after an outage or a long resend) is refused
  while its giver stays in the room: the giver runs it on and gives it again later with its state then. Before, it was taken
  from F after the outage, and the giver's view of it went back to F (11 units after a 5 s outage). A Black Widow goes
  with its state when its runner leaves in any state but its grab ("The hand-in" table, the leave column), also with its legs
  shot off (protocol 57: a record per leg off after its work, `bw_pack`: its object's flags and free matrix, the leg's modes,
  counters, place and work - the flying, landing or lying leg goes on in the receiver's game). As many as three quarters of the event ring hold go per frame; a whole room fits (a zombie with its upper
  half about 14 events).
* **Hits** (`hit_send`, `hit_apply`): our hit on a puppet goes to its runner as EV_ENE_HIT, taken off our copy. Protocol 56:
  a hit reaches the game that runs the enemy, once: applied there when it runs it (not while it runs it on only as the giver
  of a hand-over), kept when the enemy's hand-over to that game is under way (`defer`: applied when it runs it), else passed
  on to the partner (`COOP_HIT_FWD`, at most once: it ran the enemy when the shot was fired, or a grab or hand-over crossed it).
  Before, a hit on an enemy the receiver did not run was dropped: 2 of 120 scripted hits on a LAN, 15 of 120 at 80 ms around
  grabs and hand-overs.
* **The partner gone**: a partner in game in another room, or away from the room (a door, a load) for `AWAY_GRACE` (45)
  frames without having handed its enemies over, leaves them to us (not the host coming into the guest's room: from its
  claim, `COOP_ROOM_CLAIM`, until it plays there, `host_coming`; before, a door's fade of 45 frames gave the guest back what
  its claims had left to the host, the bosses of Alexia 2's room ran in both games and their HP went apart) (`own_takeover`: each runs on from what we showed of it, let
  go); so does the end of its session or a new one. A network outage (no datagram for 3 s) holds them as they were until the
  partner is back or the session ends (15 s): before, the guest ran them on and they jumped back when the host's state came.
  The runner's game plays its enemies on meanwhile (its own player fights them as before); when the partner's datagrams come
  again, a puppet that stood still (an outage of 3 s or more, which resets the playout, or a shorter one, after which the
  same frame had been shown again) is eased from where it stood to the runner's state (`OUTAGE_EASE`: about a frame per 0.6
  units, its pose blended in over 8 frames by the motion's own interpolation, `hokan`), within the room load it was shown
  in; before, it jumped there in one frame (up to 28 units after 2 s, 24 after 5 s, in 0/2 and 0/6, relay and P2P).
* **Targeting** (the runner's game): each enemy goes for one player at a time (`coop_pick_target`, re-decided at
  every step; a linked part goes for its parent's). Before the rule: an enemy linked to a player
  (`lkwkp`: the moth's larva, en27, rides on the player it was laid on and plays that player's motions)
  goes for that player only, from its Init (`larva_laid`: the step that laid it names the player); and
  the enemy whose step set the host's busy flag (`flg & 4`), its parts and its type's leader (moth,
  Black Widow) keep the host until the flag clears (`hold`, below). In order:
  1. **One victim per attack**: a zombie holding, or an enemy whose motions its victim plays, keeps
     the victim. In its grab/bite/throw state (`mode0` 2) it keeps a victim within 3 m. Its hit and
     death states keep nobody.
  2. A **busy** player (being hit or held, dying, or kept away by the loop guard) is never chosen; a
     busy target is left for a free player within 4 m (else the enemy waits its turn).
  3. **Right in front**: a free player within 1.5 m inside the enemy's front quarter stays its
     target (unless the other is at less than half its distance), or becomes it (unless the target
     is at less than two thirds of its distance) - no enemy walks into a player without going for it.
  4. The **nearer** player, by a margin (1.5x squared distance), so near-equal distances do not flip
     it. A player on another floor than the enemy (which attacks only on its own) counts as twice
     as far.

  For the partner, `plp` points at `ply2` for that enemy's step; `ply2` carries the partner's
  position, angles, hp, flags, floor and a hit capsule from its model. For the step `plp` also
  carries the aim height (`at_flg`) of whoever shot the enemy: some enemies take no damage from a
  shot aimed straight (a lying zombie, `en01.c bhEne01_DmgCheck`) and read it from `plp`, so the
  partner's shots bring theirs in `EV_ENE_HIT`, and the stand-in, which has no aim of its own,
  carries the host's.
* **Loop guard** (the runner's game): an enemy that starts its third attack (hit reaction or grab) on the same
  player within 60 frames is in a loop (a grab started again as soon as the failsafe let it go) -
  nothing in the game attacks that fast; a Hunter's swipes come 36 to 40 frames apart - and leaves
  that player alone for 60 frames (logged: `loop guard: enemy N ... started 3 attacks`).
* **Damage to the partner**: what the enemy step did to `ply2` is diffed. An hp loss or a hit
  reaction becomes `EV_PLY_HIT`; everything else is undone. Grabs other than the zombie's arrive as
  a hit with the grab's own damage; the grabber lets go (Cerberus after its first bite, the
  Bandersnatch at once: its hold and link bits, `exp0` 0x18 0x04400000 / 0x200000 / 0x800000, cleared
  and back to its Brain - before, `bhEne09_PlayerLink` dragged the host's own player to its hand). A Cerberus
  (also its pounce, NG01, which holds in mode 6) or an anatomist plays its grab on to its end on the stand-in
  (`conv_grab`: the partner stays its victim; its hold's damage goes as hits), and lets go as its grab's end does
  (`grab_let_go`) when the partner goes: its steps act on whichever player `plp` is (the anatomist's hold takes 30 at
  frames 25 and 60, Cerberus's link `bhEne04_PlayerLink` puts that player in its mouth), and the target rule let go of a
  partner farther than 3 m, which made our own player the victim of the rest of the grab (found by reading en04.c and
  en26.c; not seen in the test runs, where the partner stayed near).
  The dead flag (`flg` 2) an enemy sets on the stand-in (Alexia's embrace, the Tyrant's last
  blow; in single player the game over) is the partner's death: the hit takes all its health (not
  for a grab sent as a hit). A player held in its own game (mode 4/6) takes no `EV_PLY_HIT`, as in
  single player, where a held player is no other enemy's target (under loss the sender may not see
  the hold yet). For
  the round trip until the partner's pose shows the hit (`HIT_BUSY`, 15 frames) the stand-in counts as
  busy (`flg` 4), as the hit player does: a blow lasting several frames hits once.
* **Boss holds** (the runner's game): some holds play a sequence on their victim and end only when its motion has
  run: the Tyrant's blow takes the player over (mode 5, `en19.c bhEne19_PlyMoveMain`), Alexia's
  first form burns it (mode 6, `en12.c bhEne12_NG00`), the Gulp Worm swallows and throws it
  (`en02.c bhEne02_PlayerControl`). On the stand-in, put back after every step, they never ended (the
  Tyrant held his victim for good and harmed nobody again; Alexia stood still). Such a hold of the
  partner runs on a copy of the stand-in (`ghost`, one at a time), its motion advanced as the player's
  own, until the enemy lets go (or dies, or the room is left); the enemy keeps the partner as its
  target meanwhile, and what it does to the copy goes out as hits. Alexia's embrace has no way out (in
  single player the game over follows): after it she takes up the fight again. The Tyrant attacks in
  his move mode, so he keeps a victim playing his motions (and the host is not left in them when he
  would turn to the partner); the partner's death does not end his blows (`en19.c`). Nosferatu's drive
  of a struck or seized player (flung, landing, standing up) moves the victim's body: on the stand-in
  he does not drive it, keeps the partner as his target until it is up again and then lets go; a
  seized partner takes the throw's landing (80) as a hit (`en15.c`).
* **Puppets** (the other player's game): an enemy runs its own AI once for its initialising step; after that, while
  the partner runs it, it takes the partner's snapshots (explicit fields: flags, position,
  angles, modes, motion, frame, blend, hp, hit capsule, whether the root stays put; pointers as indices). Linked
  parts with a model of their own are not animated. A zombie is two works on one model (`en01.c`): its body poses
  all 18 nodes, then its upper half (a linked zombie, `exp0 + 0x40` bit 31) poses nodes 8 on (arms, head) with a
  motion of its own (the reach, the hit reactions; the body's motion + 200) and computes the model. The puppet's
  upper half was never posed: the joiner's zombies showed the body motion's upper tracks (arms hanging while the
  host's reached, arms up or twisted while hit, an upper body standing still in a stagger). Now it plays its motion on
  nodes 8 on as `bhEne01_SetMotion` does. **Root**: a motion that moves the enemy (`bhEne_GetTranslateMtn`) puts the
  root node's x and z back to 0 after it; the puppet's root kept the motion's travel on top of the host's position,
  which has it already (a zombie stepping into a turn or getting up drawn up to half a metre off). The snapshot says
  so (`SNAP_ROOT_STILL`) and the puppet's root (node 8 for a zombie's upper half) is put back the same way. A puppet
  shows the frame the runner's step advanced to, one frame ahead of the runner's picture. Snapshots are not used during door
  transitions of ours. Enemies driven by the joiner's own event run its local AI during it (protocol 56: only those; before,
  the joiner's own scene ran every enemy locally, which then jumped to the host's state when it ended: 50 to 135 units;
  protocol 57: from the runner's state, eased back after it, "Waiting for the runner's state"). A puppet morphs (`mdflg` 2) only with
  the two shapes its own code picks (`obj_a`, `obj_b`); Alexia's tentacles have none on the guest
  and are drawn unmorphed (before, the guest crashed in her second form's fight).
* **Enemy playout** (both sides, for the other side's snapshots; `coop_proto.h` `CoopPlayout`, `CoopSnapHist`):
  each datagram's snapshots are kept per slot under the sender's frame (`Pose.seq`), whenever they come. The
  sender's frames are paced to a fixed 29.97 Hz grid, so its counter is its clock: from every arrival the receiver
  learns the path (the 98th percentile of a frame's last arrival over the last 10 s, plus 3 ms, at most 4 frames
  above the fastest), and at each hand-off it shows the sender's frame P that is due, every slot from that one
  frame, P stepping by one per frame (a dead band keeps the estimate's small moves and clock drift from making the
  cadence uneven). A slot with no snapshot of P (a lost or late datagram, one the sender left out) is shown between
  the snapshots before and after it, or carried on from the last two (position, turn) for at most 4 frames, then
  held; its motion's frame comes from the snapshot's motion anchor (protocol 47: exact while the sender keeps it);
  what the position and turn shown were off by is halved each frame (no snap). Both sides run it for every slot the
  other side runs (`!we_run(i)`), keyed by the sender's frame. A slot that changes hands drops the partner's kept frames
  of it from before the change (`owners_sync`; protocol 56: the codec bases stay, both sides keep them); the side that
  stops running it seeds it with its own last two states as
  the partner's frames now shown, so it is carried on (not held) until the new runner's first snapshot. Before,
  the newest frame at each hand-off was shown, and a datagram of a newer frame emptied the set: with jitter a puppet
  stood still for a frame and jumped two (23-77 % of frames on internet paths), a zombie's upper half showed another
  frame than its body, and a datagram of only events (a grab's state) left the set empty, so for that frame every
  enemy ran the joiner's own AI (which grabbed the joiner itself and refused the host's handover). Before protocol 56
  the joiner's puppets were on only while the host had sent snapshots in one of its last 4 frames (else its own AI ran
  them). The cost: the margin (LAN about 3 ms, 30 ms +-8 about
  19 ms) on top of the path. `RECVX_COOP_STATS` logs it ("coop: playout: ...").
* **Hits on puppets**: the weapon code's output on a puppet is taken at the hand-off, cleared locally and sent as
  `EV_ENE_HIT`; the runner's enemy applies it once in its own damage code (see "Hits" above for hand-overs). A hit arriving
  after the receiver's room changed is dropped.
* **Zombie grabs** are handed to the grabbed player's game (either way since protocol 56: the guest may run the room): the
  runner sends the enemy's state as `EV_ESTATE` chunks plus `EV_GRAB`; the victim's game runs the grab with its real player
  (bites, shake off, death) and sends snapshots of the slot; at its end it runs the zombie on (`EV_UNGRAB` state 2; a record
  the room's scripts act on goes to the host by that rule). Before protocol 56, without Shared Enemy Control, `EV_UNGRAB`
  returned it to the host with its state: a second hand-over right at the player. A grab the victim cannot take (its state does not fit, or the
  position it puts the player at lies behind a wall from where the player stands, or another zombie holds the player already) is refused and
  the zombie released; until the answer comes the giver shows its zombie still where it grabbed (protocol 57: seeded with its
  newest state twice, `owners_sync`; before, it was carried on at its lunge's speed and stepped back 3 to 4 units in a frame at
  the refusal). A grab a zombie starts on the partner's stand-in while its hand-over to the partner is under way (make before
  break: the giver still runs it, `giving`) is not handed over: the partner runs it from the state it got and its own step
  grabs its own player; the giver's copy lets go (protocol 57; before, `EV_GRAB` went too, the partner took the zombie twice
  and both games ran it: jumps of up to 40 units with Shared Enemy Control). The joiner's player takes the grab's modes, motion and position from the
  host's proxy, and of its flags the ones the enemy changed there, plus the planted foot
  (`flg` 0x40000, `bhFixPosition`) the grab's start lets go of: the proxy never has it, and an
  aimed weapon or the knife left ours set, which moved the player off the zombie every frame of
  the grab. The grab's place is where the runner's game saw the victim, a path's time ago: the victim's player stays where
  it is and slides to the grab's place over `GRAB_EASE` (8) frames (`grab_ease`, after the holder's step: on top of where
  its link, `bhEne01_PlayerLink`, puts the player); the zombie is where the giver's game had it (moving it instead made it
  jump in the giver's game). Before, the player was put there at once (2 to 3 units in a frame, 10 when it had stepped
  back from a hit). The host takes a slot back after 300 joiner frames without snapshots; when the victim leaves the room it hands the
  zombie over as any other. A grab started while the joiner's enemy ran its own AI keeps running locally until it
  lets go.
* **Safety nets**: a player in a grab state with no enemy holding it for 15 frames is let go (150
  frames when the holder is a dying zombie still holding it: a crawler's leg grab ends with the
  player stomping it dead and lets go at the end of the stomp); a zombie in its Move (`mode0` 1,
  walking or standing) holds nobody, whatever its hold bit says (a joiner held by one zombie was hit by
  another's vomit, which went on in its game after the host left mid-attack: knocked out of the grab onto
  the holder's motion set, whose frame stood still, while the holder walked off with its hold bit set -
  the player stayed there for good); a zombie let go this way, or by any
  other release, is put back to standing only when alive - a dead one stays dead; after
  a grab, a player more than 2.5 m from its last free position in that room is put back; a watchdog
  logs any living enemy whose state has not changed for 5 s and, in co-op or rooms with added
  enemies, releases a zombie stuck in a grab state.
* **The busy flag** (`hold`, both sides): an enemy's attack or grab sets the player's `flg & 4` (with
  0x10000) and clears it when it ends; meanwhile the inventory, map, examining, doors and pickups wait
  (`bhCheckSubTask`, `bhControlPlayer`), the player still walks. In co-op the enemy that set it could stop
  running against that player first, and the flag stayed until a room change (`bhInitRoomChangePlayer`,
  hence "a teleport fixes it"): the host's retargeting gave the busy player's enemy to the free partner (a
  zombie's grab start, its counter-grab after a knife hit; the larva's throw-off), and the joiner's own
  enemies, running while the host was in a menu or elsewhere, became puppets again mid-attack. Now the
  enemy whose step set the flag (`grab_in` for a handed-over grab) is its holder: the host targets our
  player with it, the joiner keeps running it here (`runs_here`, logged "holds our player: it runs here
  until it lets go"), and a larva linked to the joiner's player too. **Watchdog** (`hold_watch`): the flag
  set while the player is in normal control (or held on its own motions) with no step of the holder's
  family on that player for 30 frames, for 60 frames in a row (not in a door, event, cinema or the trade
  freeze), is cleared as the enemies clear it (a grab on its own motions is let go) and logged: "watchdog:
  our player was left busy ... set by enemy N (id, gone/dead/alive, ...): cleared".
* **Enemies a room script wakes** (`coop_wake_scan`, `wake_partner`): some rooms keep enemies waiting, not
  hittable, until a player steps on a floor record or into a trigger. 0/8 entered by its first door: its zombies
  stand with `CommonCtr 46 0` (not hittable) in their waiting type 8, and scd1 has `Ck rm_flg 3 set; Ck player is
  at floor 6; LoadWork enemy 0; CommonCtr 46 1; SubCtr 143 1 0 0 0; ...; FlrAtariSet 6 off; Set rm_flg 3 clear`
  (hittable, to the chase as type 0; likewise 0/14, 1/2, 1/3, 1/7, 2/3, 3/5, 3/7, 5/52, 5/61, 5/65, 5/67, 6/7). The test reads the
  player of the game that runs the script: a joiner walking there woke only its own puppets, which the host's
  snapshots put back at once, so the zombies stood there for it, unhittable (the weapon code skips an enemy
  without `flg` 0x20, no hit was even sent), until the host walked by; and where the host woke them, the joiner's
  copies kept type 8 (not in the snapshot), which they would have run with had the joiner taken the room over.
  At room entry (both sides) the sweep finds such spots: every scd1 block testing that floor or trigger tests for
  "there", has no else part, and does nothing but load enemy works and control them, show or hide enemy records,
  set room flags (`rm_flg`, `cb_flg`, `sp_flg` 27), turn records off, or start events that do only that. While
  the partner (in our room, in control, not hit or held) stands on one and our player stands on no record of
  that kind, our scd1 runs with the test set as if our player stood there (`cb_flg` 0x200 / 0x100, `flr_idx` /
  `etc_idx`), put back right after it. Both games run the block once, whoever steps there first: the host's
  enemies wake for either player, and the joiner's run on its puppets leaves their type and the room flags as
  the host's (the next snapshot puts the rest back). Logged: "room 0/8 floor 6 wakes enemies", "the partner
  stands on floor 6 of 0/8".
* **The host's examine** (`coop_enemies_run`, `eneset.c bhControlEnemy`): a trigger's message or close-up
  (`hitchk.c`: `st_flg` 0x2000 / 0x80) stops the game's enemies (`sp_flg` 0x2 off until it closes) - in single
  player the world waits for the one player reading. The joiner played on against puppets that stood still,
  its shots taking effect only when the host closed the text. While the partner is a target in the host's
  room (`proxy_ok`; not in a door, a cutscene or the trade freeze), the host's enemies run during its examine,
  and the host's player counts as busy for them (as the loop guard does: `flg` 4 for each step, and the
  target rule leaves it for the partner), so none attacks the reading player.
* **Kills while the joiner ran the room** (`EV_GONE`): when the host comes into the joiner's room, the joiner
  names its dead enemies it does not claim and the host hides its live copies of the same type and version. A record with a
  kill bit is usually hidden already by then: the joiner's `DieCk` set the bit, `EV_FLAGS` brought it, and the
  host's entry script (`EneSetCk`) hid the record; `EV_GONE` covers the records without one, kills of the last
  frames, and extra enemies. Since protocol 54 the hand-in claims the joiner's dead first (its corpse then lies on the
  host too, also an extra: the host makes the joiner's killed extras dead, `coop_extra_corpse`); `EV_GONE` names the
  rest (hidden ones, and what a claim leaves out).
* **The hand-in** (protocol 53, every type since 54; protocol 56 keeps it for the records the room's scripts act on,
  `coop_glue.c` `hin_*`): the host's fresh load of a room the joiner had been in alone made the host's enemies take over at
  the room's start positions (and the extra enemies only the host drew popped in). Since 53 a joiner that loads a room with
  the host elsewhere draws its randomizer result and extras itself and sends them ([ENEMIES.md](ENEMIES.md) "A guest there
  first"); the host that comes in while the joiner is there makes the joiner's. The joiner claims each enemy it runs
  (`EV_ENEOWN` state 3: slot, child, type and look; `stflg_b` 1: it lies there dead), the living and the dead (not hidden
  ones, not one an event drives, not what the host's fresh copy is too: a bat asleep, a baby spider inside its mother, nor
  the Tyrant of a fight, type 1, whose room script talks to it through `rm_flg`). The host, once its copy in that slot is
  there and set up (an extra comes at the room's first frame: it waits up to 150 frames), answers 4 (the joiner's game runs
  it, the host's copy shows its snapshots; a dead one also when its copy is hidden or dead already, so the corpse shows) or 2
  (not the same enemy: the host's runs, the joiner's takes its state; with `stflg_b` 1 the host does not have it, one of the
  F2 spawner from its last visit: the joiner's goes). Protocol 56: the joiner runs the claimed ones on until
  it leaves the room ("Who runs the enemies"); only a record the room's scripts act on goes to the host's game with its whole
  state (a hand-over, EV_ENEOWN 1) once it can go:
  * a Shared Enemy Control type: at once in its Move (walking, standing, lying), after 90 frames in any other mode, never
    during a grab or on stairs (their pointers are the game's that set them);
  * any other type: in the states of the table below (from the type's `en*.c`); in any other it runs on in the joiner's
    game, as a zombie grab does, however long that takes; in the common event mode (`mode0` 5: hidden moths, ants and
    Spotters waiting for their event) after 90 frames.

  The same table says which enemies go with their state when their runner leaves the room (any of them, in a door at once
  without its state). Before protocol 56 the joiner handed every claimed enemy in this way (53: only the Shared Enemy
  Control types), one hand-over each, the enemy standing still in both games until its state had come (20 to 60 frames,
  more with the hand-overs one after another).

  The state is `ene_pack`'s: the enemy's `BH_PWORK` (only the fields `ene_unpack` takes, protocol 56; the rest goes as zeros)
  and its `exp0` work but the ranges of `own_types`'
  `keep` (its pointers: children, `eff[]` entries, the other Hunter; and what belongs to its own game's player: a grab, the
  Tyrant's blow `ply_act`, a baby spider's view of the player's feet, the ceiling trap's crush), the room collision
  pointers of `atr` going as their table and index (`atr_enc`: `rom->walp`, `etcp`, `flrp`, `rutp`, `sys->mwalp`,
  `metcp`, `mflrp`; the same room file and Inits make the same records), the Tyrant's action code (`FW_WORK.prgP`) as its
  `En19ActTbl` row. Up to 0x204 bytes of `exp0` (the Tyrant's); an enemy without a child sends its own size (protocol
  54: 1408 + its `exp0`, a zombie with its upper half 2 x 1924), at most half the event ring per frame (a room of 72 ants
  goes over a few frames). The receiver takes it only within its type's tables (`coop_ene_modes_ok`, and `ene_modes_ok`'s
  checks of the work: a spider's surface, a bat's place on the player, the ants' flipbook frames; the bosses' since protocol
  57: their Mode0 and per-mode2 tables, Alfred's and the knights' NULL Mode0 entries, Alexia 1's head-turn count, Alfred's
  laser points). In 0/2 with `ev_flg`
  104 the host's kill of a handed-in walking zombie sets its `ed_flg` through the room's `DieCk` in both games. Logged: "own:
  the host comes into the room we ran alone: N of our enemies go on as they are, D of them dead", "own: enemy N (id T)
  handed to the partner's game (...)".

  | type | goes with its state | stays the joiner's meanwhile |
  |---|---|---|
  | Black Widow (3) | on the floor or the ceiling (also one that started there, `flg` 0x2000000), idle, walking, turning, chasing (Brain on); dead; with legs shot off too (protocol 57: they go as records, `bw_pack`). Its runner leaving: any state but its grab (`mode0` 2; the grab block, `exp1`, is the leader's in each game), its dive, jump, climb and change of surface go on from where they are (their surfaces go as records) | a dive, jump, attack, grab or change of surface. Before, the leaver's went without its state then and the receiver ran it on from its puppet's pose with its own stale work: jumps of up to 47 units, about 1 leave in 3; before protocol 57 also once a leg was shot off (the receiver's would have been whole) |
  | moth (6) | perched, flying, closing in; dead | its grab (no moth may hold the player: `exp1`), take-off, landing, crawling wingless |
  | bat (7) | hanging awake, chasing, hovering, circling; dead | latched on (`flg` 0x1000), dropping, knocked back, going up to hang; the swarm's leader while its pause runs (`exp1[6]`, `[7]`: only it counts down). Asleep (type 1): not claimed |
  | fish (8), ants B (20) and C (71) | always | - |
  | ant A (10) | in its Move; dead | - |
  | Spotter (11) | patrolling (Move 1, 2, 4..6), not alarmed, no event motion | alarmed, turning, re-attaching after an event; its light (an `eff[]`) stays each game's |
  | Nosferatu (15) | standing, turning, keeping away, chasing (`Move_func` by `mode1` 0..3), holding nobody | holding a player |
  | Tyrant (19) | waiting, walking, turning (`br_mde0` NORMAL, `br_mde1` 0..2, action 0/4/8), no blow on its game's player, no hit frame | attacks, dashes, damage, down, dying. Type 1 (the room script's fight): not claimed |
  | albinoid infant (21), adult (22) | infant: Move, dead, not holding its player; adult: idle, walking, chasing, no discharge and its light off (`exp0` 0x08 & 0x81000; those bits stay the receiver's) | infant's grab; adult's discharge |
  | Giant Black Widow (23) | waiting, walking (also to its nest, MV02), on the ground or the ceiling, no leg shot off, its game's player not caught | climbing, dropping, attacking, damage, its burst |
  | baby spider (24) | out of its mother, on the ground (Move 1..3) | jumping, released mid-air. Inside its mother (`mode0` 6): not claimed |
  | ceiling trap (25) | up (Move 0), type 1, or done | coming down (its moving wall's height is room state) |
  | moth larva (27) | never: it rides on the player of the game that made it (`lkwkp` = that `plp`) | - |
  | bosses (Gulp Worm 2, Alexia 12..14 with tentacles 18 and babies 30, Alfred 16, Monster Steve 17 and the knights 54/55, tentacles 29, Nosferatu's core 53, the crane 56) | never: the host's entry runs the room's entry script, which re-arms the fight (clears `rm_flg`, in 9280/9301/9302/9321 also the fight's shared flags, a `CineSet`); their phases are the script's flags and `rm_flg`, their work a web of children (Alexia 2's 992 bytes). Their runner leaving through a door (protocol 57): the Gulp Worm, Alexia 1, Alfred, Steve and his knights in any state, with their `rm_flg` bits; Alexia 2 and the others without their state. Protocol 57: those four kinds are claimed too (the guest runs the fight on when the host comes back; before, the host's copy took it over with its work from its Init and its entry scene handed that back to the guest: the Gulp Worm stood a frame at its start, its fight's state reset) | they take the host's state as before (Alexia 2 and her parts, the Tyrant of a fight: the host's copy runs them; its babies stood a frame where their records put them) |

* **Room files that differ** (protocol 54): `SPAWN_NOTE_DONE` (now sent for every room load, without the randomizer too)
  carries a hash of the room's records (`enemy_room_hash`: the enemy records - type, look, floor, place, angle - and how many
  walls, triggers, floors and routes; `SpawnNote.variant` and `id << 8 | mdlver`). Where the partner's differs from ours
  for the same room file (a mod in one player's mods folder), both log "room file RM_0020 differs between the players
  (... a mod in one mods folder?): its enemies may not match", and the hand-in takes the same type in another look too
  (each game shows its own look; `ene_unpack` checks its model and motions), instead of the joiner's zombie jumping 136
  units back to the host's start position. Records that differ in type stay apart as before (the snapshots skip a slot
  holding another type). Not yet shown in the lobby or on screen (a translated message). A look with another count of
  linked parts shifts the slots of every later zombie's upper half between the games (protocol 55): the upper half a
  partner names in `EV_GRAB`, `EV_ENEOWN` and `EV_UNGRAB` is taken as the same zombie's here (`child_here`), and a
  snapshot of an upper half (`EneSnap.link`: 1 + its parent's slot) poses that zombie's upper half here. Before, every
  later zombie's hand-in was refused (jumps, other HP) and the upper halves of host-run zombies posed other zombies'.
* **Room loads**: each room load (`enemy_room_finished` -> `coop_room_loaded`), also of the same room again (a Retry,
  a loaded save), ends what the partner's game ran of the old load (its fresh copies are not let go) and decides who runs
  the new one ("Who runs the enemies"). Before, only another room key dropped it, and
  a Retry of the room where the joiner ran a grab of the host's zombie crashed the host (its fresh copy never ran its
  first step).
* **Engaged-player ownership** (protocol 48; 47 had zombies only, 46 was the first prototype): the host's lobby rule
  "Shared Enemy Control" (`g_coop.shared_enemies`, ini `coop_shared_enemies`, off by default, changeable at the title
  and in the lobby, locked once the session's game runs (`coop_session_game`: not at the title, in the lobby or the attract demo; back at the title the session
  ends); `OPT2_OWNERSHIP` in `Pose.opts2`, the guest follows the host's bit; test aid `RECVX_COOP_OWNERSHIP=0/1` on
  the host forces it off / on). Protocol 56: the rule sits on top of "Who runs the enemies": off, the room's runner runs
  them (and a zombie's grab of the other player runs in that player's game, which keeps the zombie); on, a common enemy
  runs in the game of the player it is engaged with, and the other game shows it as a puppet of that game's snapshots, so
  that player's shots react on its next frame and its grabs and bites are local. The rule moves an enemy only between
  attacks, by the same make-before-break hand-over; leaving the room hands everything over by the base rule. `owned[i]`
  keeps its meaning (the guest runs slot i); either game runs the target rule with the partner's stand-in, sends
  `EV_PLY_HIT`, and hands a zombie grab of the stand-in to the victim's game (`EV_GRAB` either way; `EV_UNGRAB` state
  2: the grab is over, the runner keeps the zombie). Other types' grabs and bites of the stand-in go as hits, as the
  host's always did.
  * **Which types** (`own_types` in `coop_glue.c`: each type's `exp0` size and its pointer words, which stay the
    receiver's own; the `type` field goes along; the conditions are `own_movable`'s, from the type's `en*.c` code; "no" is this rule's: since protocol 54 the hand-in takes those types too, in the states of its table):

    | type | changes hands | when (in its Move, between attacks) |
    |---|---|---|
    | zombie (1) | yes, with its upper half | not the waiting type 8, not on stairs (MV08, `flg2` 1, its stair mark `exp0` 0x40 0x400000: the mark and the stair record at 0x74 stay in the game that set them); its parts (31..38) follow their body |
    | Cerberus (4) | yes | idle, wandering, chasing or searching with its Brain on (`mode1` 1), awake (type 0), on the ground and not on stairs, airborne, biting or linked to a player (`exp0` 0x10) |
    | Hunter, Sweeper (5) | yes | walking or running, its Brain on, type 0/1, no attack, chained damage or beheading under way, not in a jump; its helper (31) stays where it is |
    | Bandersnatch (9) | yes | idle or walking, its Brain on, types 0..8 (9 drops in, 10 sleeps), its arm in, no climb, jump or grab (`exp0` 0x18); the receiver puts the arm back to its rest lengths |
    | anatomist (26) | yes | idle, walking or chasing, no grab or player link (`exp0` 0x40) |
    | Black Widow (3) | no | its climb lives in `exp0` pointers to the wall or ceiling it is on (0x60/0x64: the receiver cannot take them over), its legs fly off with their own state, one leader per game plays every spider's grab from a block all spiders share (`exp1`: grab, drop and wall bits, the grab pause); `exp0` 0xF0 |
    | moth (6) | no | one hit kills it (one room, 6030); its leader and the shared `exp1` play its grab, its eggs belong to the player they are laid on |
    | bat (7) | no | one hit kills it; the swarm's grab state is one block all bats share (`exp1`); a woken roost sets `rm_flg` |
    | Spotter (11) | no | cannot be hurt; its light (an `eff[]` entry) raises the room's alarm (`rm_flg`) |
    | albinoid infant (21), adult (22) | no | the infants write each other's `exp0` (the shock pause, the next death); the adult's light is a room light it animates by its slot, its spark an `eff[]` entry (one room, 7100) |
    | ants (10, 20, 71), fish (8), ceiling trap (25) | no | one hit, or they cannot be hurt; the trap moves a room wall |
    | bosses and their parts (Gulp Worm, Alexia, Nosferatu, Alfred, Steve, Tyrant, Giant Black Widow, babies, tentacles, knights) | no | their rooms' scripts drive them |
  * **Who**: the only player that shot it in the last 5 s (150 frames), unless it is within 1.5 m of the other player it
    goes for; else its target. Only the runner hands it over, after 8 frames of that preference and at most once per
    45 frames, in the state above: alive, hittable, not driven by an event, not a record the room's scripts act on (next
    item), not the holder of the runner's busy flag.
  * **Scripts and events**: an enemy a room script acts on is never the guest's to run while the host plays in the room
    (protocol 56: the guest runs it while the host is elsewhere and hands it in when the host comes, "The hand-in"). At each room load the room's
    script is scanned (`enemyopt_glue.c enemy_rec_scripted`, the scan the enemy randomizer uses: `REC_EVENT` and
    `REC_HP`): a record that any `LoadWork`, motion pause, link, positioning, zombie/face/render/look op, `EneSeOn`, or
    an HP test or set names - in `scd0`, `scd1` or any event - stays with the host for the whole visit, whether or
    not the script runs that part now. A script runs on the host's copy; before (protocol 47) its step on a guest-run
    zombie was undone by the guest's next snapshot (e.g. 0/7's `scd1` places record 3 every frame and records 1 and 2
    while `rm_flg` 4 is set; 1/02's events wake records 2 and 3 by `LoadWork; SubCtr 143`), and only a running event
    task (`bhEtask`) made the host take the zombie back. That take-back stays as a second net. A script record's grab
    of the joiner still goes to the joiner's game (`EV_GRAB`, as before ownership), but at its end it goes back to the
    host with its state (`EV_UNGRAB` state 1) instead of running on there. Records only shown by the script (`InitModelSet`: the 1/02
    ambush) and the kill-count checks (`DieCk`, `DieEventCk`, `EneSetCk`) do not count: the runner's death sets the
    dead flag in both games (the snapshot's `flg` 2), and both scripts count it. "Randomize Event Enemies" keeps those
    records their type (another look), so they stay with the host too. Extra and added enemies are never script
    records (a record is always in the slot of its number).
  * **How**: a hand-over ("Hand-overs" above, protocol 56: make before break, taken at the state's frame; before, the giver
    stopped at once and carried its copy on for 4 frames, then held it until the new runner's first snapshot: 133 to 167
    ms frozen without jitter, up to 8.4 s with datagrams reordered, as the state's 50 events waited in order). The receiver
    takes it whole (same type and model in the slot, the same upper half, the state plausible, no event of its own on it,
    not in a door, its type and modes within the tables its code calls through, `coop_ene_modes_ok`) or refuses it
    (`EV_ENEOWN` state 0: it runs on in the giver's game; state 2 when the receiver runs it already). Refused, the giver
    tries again only after 45 frames.
  * **Leaving**: what a player runs goes to the other with its state when it leaves the room, opens a menu or plays a
    scene of its own ("Who runs the enemies": every type, not only these).
  * **What differs from single player**: a Cerberus that lunges alerts only the dogs its own game runs (the pack's
    signal is a static of `en04.c`); a Hunter reads the other Hunter's work from its own copy (stale while that one
    is a puppet); a Bandersnatch's arm pushes enemies of the other game only until their next snapshot; the
    anatomist's burning shows in the game that set it. During a grab or bite of the partner's stand-in the mashing of
    the victim's pad is not read (`bhEne_LeverCheck` reads the local pad), as with the host's enemies before. A step on the
    partner's stand-in of any of these types runs with the partner's character (`sys->ply_id`: the victim's motions and
    place in a grab, the Hunter's beheading threshold), as only the zombie's did.
* **Extra enemies' dead flags** (a bit per room and extra in save-region words, `sys->itm[302..319]` and
  `[360..382]`, [ENEMIES.md](ENEMIES.md) "Extra enemies"; protocol 50, before `ed_flg` 512 + a record's kill bit):
  `EV_SPAWN` carries an extra's flag (`SpawnNote.dead` = 1024 + its bit), and the joiner sets it when that enemy
  dies in its game, as the host does; `EV_FLAGS` takes it to the host (their words follow the 120 flag words, 120..160,
  without the flag block's gate and latch rules). They are world state in item words, so the joiner's start and rejoin
  keep the host's over its own items (`own_restore`) and the host keeps its own in a game state with a joiner's saved
  items (`own_put`). Before, only the host set it: an extra the joiner killed while the host was elsewhere came back
  on the host's next visit. The host also puts each extra into the same slot on every visit (the first free
  slot of the room plus its place in the room's list), the dead ones' slots left free: before, the next
  extra took a dead one's slot, so a joiner that had stayed in the room saw its dead extra alive again as
  the host's other one, and its own copy of that one ran on without a host enemy behind it.

### World events and records

The room's per-frame script `scd1` has blocks gated by a world flag (`ev_flg`, `ky_flg`, `ed_flg`,
`mp_flg`) that the block flips (by `Set`, or by an event it starts). Their other conditions (on a
floor or trigger, "Yes" chosen, an item used) hold only where the player did it.

* At room entry the script is swept for such blocks. Each instance runs `scd1` itself, recording
  every instruction; a block that fired (gate had its "before" value and a flip ran) sends its
  executed actions as `EV_TRIG` (offsets into the room script, gate, script signature).
* The partner, in the same room and script, replays them after its own `scd1` of the next frame,
  only while its gate still has the "before" value. So each instance runs each block once, with no
  arbiter and no round trip. The receiving stream waits for the replay so later flags cannot arrive
  first.
* A replay runs only as one of the receiver's own world blocks: same region, gate flag and value;
  every action an instruction start inside the block's then-part, in order. Actions that act on the
  triggering player's own game do not run (door calls, retry points, weapon/hand changes, player
  control). A block whose actions lead to a door event is not replayed (flags only), and the side that ran it
  sends no records for it (below): the room as its scene left it is that player's alone.
* **World records** (`EV_ATR`): the triggering side keeps a window open until the events the block
  started have ended, then sends every room record that changed (walls, triggers, floors, object
  placement in slots 4..31). The receiver takes the on/off flag and placement; type, attr and
  parameters only as one of its own script's `WalAtariSet2` / `EtcAtariSet2` / `FlrAtariSet2` writes
  them for that record; never id or floor. Records are synced only after a shared world event. While
  our replay of the partner's events still runs, its object placements wait until they have ended: put
  at once, the rest of a relative motion took them past (4/1's bridge, moved in steps, rose 5 m too high).
* A partner in another room gets the flags only; `scd0` builds the room from them when it enters.
* **The room we are still loading** (`room_ready`, `room_wait`): a room change clears the room data
  (`bhInitRoom`) frames before the new file is set up (`bhSetRoom`; the PS2 also waits there up to 255
  frames while the pad vibrates), and the door has named the next room before that. A partner faster
  through the door (following us, or with the switch to Chris left out of a BioRand game: both go on
  from the heliport 6/10 to 7/24) fires that room's entry block meanwhile; its `EV_TRIG` read the cleared
  script (a crash in `scd_sig`), or, still before the clearing, the last room's (its block taken for
  another room's: flags only). Now the partner's `EV_TRIG` and `EV_ATR` for the room we are entering
  wait (the stream with them) until it is set up and shown (`bhFinishRoom`'s room numbers, no door
  under way), then count as in that room (30 s at most, then flags only); a pickup's record waits for
  the room's own build from the flags.
* **A loop of the room is no world event** (`analyze`, `latch`): a block whose own event, started at the
  top of its then-part, sets the gate back at its top level is a latch of the room's own ambient motion,
  not a change of the world. 4/1 case 1 (the airport hangar) starts the motion of objects 5 and 14 by
  `ev_flg` 249 clear -> set, and the motion's event clears it again 7 s later. As a world event each game
  sent it every round: a world event window was always open, so the room was never rebuilt from the
  partner's flags, and each round's records went to the partner, objects the partner's own world event
  was moving included - the bridge (object 4, `ev_flg` 35) raised by one player was put back where the
  other's replay had it a moment before (still down), and stayed down there although its walls let the
  players cross. Such blocks are left out of the world events, and while we are in the room the partner's
  changes of their gates are not applied (each game runs its own loop; the trace's flag hash leaves them
  out). In the retail rooms this is 4/1 case 1. A census found 4/4's and 8/4's entry scenes (`ev_flg` 36)
  alike, but the sweep does not read their events that far and they stay world events as before; the lifts
  3/22 and 7/01 set their gates back only in nested branches and stay world events.
* **A scene of our own is not cut short** (`gate_hold`, `coop_scd1`): many world events take two steps
  of the script. One enters a scene (cinema mode) and sets a room flag; a later block, gated by the same
  world flag, ends it (its events, or a "No" branch). The turntable (7/11): the key's event asks "Move the
  turntable?" and the block that moves it tests `ev_flg` 350 clear; the guillotine gate (0/8) and the
  lift corridor (7/8): the item used in the item screen enters the scene, the block that acts once the
  screen has closed tests the gate. When the partner's change of that flag arrived in between (it moved
  the turntable while our question was open, or its game ran the lift's block on our flag and our replay
  of it cleared the flag), the closing block never ran and the player stayed in the scene (frozen). While
  our player is in cinema mode, the partner's changes to this room's world event gates are held and
  applied when the scene ends or the room changes (a change of our own to a held bit is newer and wins),
  and the replay of its blocks waits too (the stream with it, 10 s at most). Each game then ends its own
  scene as in single player (a "Yes" to the turntable's question takes that player down too).
* **The room as the partner's flags have it** (`rebuild`, `rb_mark`): a puzzle is often solved by steps
  that are not a world event block: the answer lives in room flags and its event sets the world flag
  (the Gold Luger room's switch panel, 1/05: "decide" sets `rm_flg` 8, the block on it starts event 31,
  which sets `ev_flg` 15), or a terminal sets it (`sp_evt.c` op 0xF0: the main hall's NTC0394 sets
  `ev_flg` 4, then a room-flag block's event turns trigger 12 into the door). A partner in the room got
  the flags only and kept the room as it was: the panel's trigger still opened the panel, whose answer
  blocks test `ev_flg` 15 clear, so the player stayed in it with a question nothing answers (no text);
  the door stayed locked. Now the world flags (`ev_flg`, `ky_flg`, `mp_flg`) the partner changes while we are in
  the room are noted, and once we are out of cinema mode and no world event window is open, the room's
  entry script `scd0` is walked as the interpreter takes it: its blocks' tests (`Ck`, `CmpB`, `CmpW`; a
  block with another test is left alone) choose the parts, and in the blocks that test a noted flag its
  record writes (`WalAtariSet`, `EtcAtariSet`, `FlrAtariSet` and their `...2` forms) run again, as
  entering would run them, and so do the placements of the room's objects (an object's `LoadWork`, then
  `CommonCtr` 7, 8, 9, 11, 12, 13, 47: position, angles, a part's position and angles) and the effects it
  shows or hides (`EffDispSet`). The walk has a task of its own (`rb_task`), so its `LoadWork` never
  retargets a running event. Before, a card door (the Emblem Card's shutters 7/20 7/21 3/16 3/17, the
  Biohazard Card's 3/15: the card's scene runs as the user's own two steps, not as a world event) let the
  partner through but still looked closed until the room was entered again. Nothing else of the entry script runs (models shown or hidden, enemies, items, sounds,
  lights, room flags). The partner does not see the solving player's cutscene (as before: it was not a
  world event); the door or bridge jumps to where the cutscene leaves it.
  The map flags (`mp_flg`, which rooms were visited) count too, for the palace's passage to the residence
  (1/10): its trigger 1 at the foot of the stairs is the door to 2/0 only once 2/0 was visited (`mp_flg` 70);
  before, it starts the scene of Alfred's laugh, which takes that player down to 2/0 (a door event: the
  partner gets the flags only). The partner in 1/10 kept the scene's trigger, which no longer answered:
  stuck at the foot of the stairs until it entered 1/10 again. The scene also left trigger 1 and the door
  0 marked as stairs in use (`attr` 0x400000) in the watcher's room; those records are no longer sent. Of
  the other entry scripts, 0/01 0/11 2/03 3/01 set door records by `mp_flg` (the door's first-visit bits).
  `pc/tools/coop_passage_check.sh` checks 1/10 with either player watching.
* **An entry script that would undo a solution** (`coop_scd0`, `keep_solved`, `event.c bhInitEvent`): 9/31's
  entry script clears `ev_flg` 5 on every entry. The self-destruct terminal's code (VERONICA, `sp_evt.c`)
  sets it, and 9/30 starts the launch when entered with it set; a single player walks from the terminal
  straight to 9/30. In co-op a partner entering 9/31 after the code (or a game loaded there) cleared it
  for both, and with the card used up 9/30 never launched. The flag block is noted before the entry
  script runs; a listed flag (`keep_solved`: 9/31, `ev_flg` 5) that was set and the script cleared is set
  again at once, so the clear never reaches the partner. Of the other entry-script clears of flags other
  rooms test (a census of all rooms), none undoes a solution: they re-arm transient state the room
  sets again (lift floors 7/06 3/21 3/09 4/04 8/04, the piano's music 1/00..1/08, ambient voices
  1/00 1/09 2/01, 6/05's entry cutscene, 9/28's fight, cutscene rooms).
* **One player at a trigger** (`coop_examine`, `Pose.use`): `hitchk.c bhCheckExmAtari` asks before it takes
  a type 3 trigger (examine: a message, a close-up, the scripts' "at trigger" test). Our pose carries the
  trigger we examined + 1 while the game holds our player (`st_flg` 4: a message, a close-up, cinema) or we
  are out of the game screen (a terminal), until 10 frames after we are free; the partner in the same room
  and case does not take that trigger meanwhile ("<name> is using this", top of the screen, 3 s). `st_flg` 4
  is also set every frame our busy flag (`flg & 4`) is: a busy flag left behind kept the trigger "in use"
  for the partner too; the busy flag watchdog (`hold_watch`, "Enemies") frees both.
* **A lever the partner moved** (`used_mark`, `coop_examine`): the trigger the partner examined last in our
  room (its `Pose.use`) is locked for us for the rest of our visit of the room (until a room load) when,
  within 20 s, the partner changes a world flag (its `EV_FLAGS`, or its block replayed here) that our room
  script tests in that trigger's own block ("<name> already used this", top of the screen, 3 s). The
  submarine's lever (1/14, 4/5) takes the player who pulls it through a door into the moved submarine,
  where the toggle of `ev_flg` 19 follows; the partner in the submarine got the flag and the lever's
  motion, but could pull it again at once, which moved the submarine back for both (and took that player
  alone to the other dock). The airport hangar's bridge switch (4/1, `ev_flg` 35) toggles the same way. A
  trigger whose flag closes it anyway (a solved puzzle, a one-way switch) is not changed by this.
* **A replayed event opens no terminal** (`coop_replayed_event`, `event.c bhEvtComSet`): a world event's
  events run on the partner too, so the office computer's power-on (1/09, gate `ev_flg` 164: movie, then
  `EvtComSet 7`) put the partner into the password screen. An event of the partner's block replayed here
  (its task level in the replay window) skips the terminal; the rest of the event runs.
* **A scene that takes the player down stairs** (`player.c bhKaidanPlayerMotion`, the scripts'
  `PlayerKaidanMotion`): the palace main hall's first descent (1/02, gate `ev_flg` 144) and the vehicle bay
  (6/06, `ev_flg` 294) put the player on a staircase. A climber marks the staircase and its other end in use
  (`attr` 0x400000) until its climb ends. A single player is never on other stairs when this happens; the
  partner replaying the scene can be: it was taken off its stairs, and their mark stayed until the room
  was entered again (those stairs took neither player). A player already on stairs now leaves them as its
  climb's end would.

### Flags, pickups, game state

* **Flags** (`EV_FLAGS`): the 120-word block `ev_flg it_flg ic_flg ed_flg ky_flg mp_flg` is diffed
  each in-game frame; changed words go out as set and cleared bits. Host authority: the host drops
  a joiner's bits in words it changed itself since the joiner's base. Individual loot leaves the item
  words (`it_flg`, `ic_flg`) out. Not synced: `rm_flg st_flg sp_flg`, and world flags that hold one
  player's state (`own_bits`, also left out of the logged hash): the security camera's `ev_flg` 218 (looking
  through it) and 65, 66, 72 (what it zoomed in on). The camera (3/12 trigger 5) takes the player into the
  bio-experiment room (3/14), hidden, with 218 set; back in 3/12 a block on 218 ends the view and clears it.
  Shared, the partner's 3/12 ran that block at once and cleared 218 for both: the player looking stood in
  3/14 in person, past its code door, and a following partner with it. The follow (`follow`) skips the
  host's change from 3/12 to 3/14 (nothing else leads there directly), and `regroup_check` counts no cinema
  during which 218 was set.
* **Pickups** (`EV_PICKUP`): an item flag set and the examined spot's object hidden within 30 frames
  is a pickup; the partner hides the object in the same room (the flag came with `EV_FLAGS`). The
  event's `item` is what the partner gets too (0: nothing): with shared loot only the kinds of
  `for_both` (`coop_glue.c`: key items, `itemdata[].type & 0x40`; the lighter, item 55; with
  `OPT_IMPORTANT` the important kinds, which are not sent at all, below), which the partner adds with
  `GetItem` (stacking, capacity check; no room: the flag is cleared again there and the item stays
  lying). Every other pickup is the taker's alone (one pool). Individual loot: key items only.
  `EV_LOST` removes a key the partner used up in a lock.
* **Both took one pool item** (shared loot): exactly one keeps it.
  * The partner's flag came while our "Will you take it?" was open: the game adds the item and
    finds the flag set, so it sets none and hides nothing. `bhItmCk` reports that
    (`coop_item_late`, decomp hook) and ours goes back: the partner was first.
  * Both games set the flag within a round trip: the host's pickup stands. Host: the `it_flg` bits
    of a joiner's `EV_FLAGS` that `mask_host_changes` dropped (the host took that spot since the
    joiner's base), or that the host had set but not sent yet (it was still in the status screen),
    are `raced`; the joiner's `EV_PICKUP` of such a spot gives the host nothing and goes back as
    `EV_PICKUP` with `undo` 1 and the spot's bit, and the joiner gives back the item it remembers
    for that spot (`mine`). Joiner: the host's flag for a spot it had set but not sent yet means
    the same at once.
  * Giving back (`give_back`) waits until that player is in control (not in a menu or the status
    screen) and takes out the amount a pickup of that item adds (`getbulletmax`); "the partner took
    <item> first". Key items are not given back (both get them anyway); the partner's `EV_PICKUP`
    of a spot whose key (or other for-both item) this game added too - late, or with its flag not
    sent yet (`late_both`) - gives none, so both taking a key at once leaves each one copy.
* **Duplicate Weapons and Ribbons** (shared loot, `OPT_IMPORTANT`): the kinds in `important_kinds[]`
  (`coop_glue.c`: weapons, `itemdata[].type & 0x1`; ink ribbons, item 31). `bhItmCk` reports each pickup
  (`coop_item_taken`: its `it_flg` bit and trigger); one of those kinds marks the bit in
  `sys->itm[256..271]` ("important spots", save-region words no game code uses: the item boxes end at
  255). Those bits of `it_flg` / `ic_flg` are left out of `EV_FLAGS` both ways (sending and applying),
  and the pickup sends no `EV_PICKUP`: each game keeps its own. `sys->itm[272..287]` mirrors the
  player's own bits there every frame, so they travel with its items: saves, the host's game state,
  `EV_OWN` and the saved partner records. A guest loading the host's game state (`own_restore`)
  takes the union of both games' important spots and its own bits for them (`imp_restore`); the
  host puts its spots into a record it sends (`blob_record`). A new inventory starts with none taken.
* **Game state** (`EV_BLOB`): the host's save region (`sys->version..save_end`, 0x834 bytes) in
  64-byte chunks, when a joiner appears, when the host's game (re)starts, at a story character
  switch, and when the joiner asks. It goes while the host is in control (not in a menu, a cutscene or
  a door), and also from a new game's or a load's start until the host's first control (`blob_now`:
  the room's entry scenes, which the joiner's own load of the room runs again; not while one of the
  host's world event blocks runs, nor after its game over's CONTINUE). Before, 0/0's opening (the
  prologue, "If I were equipped with a lighter...", the status screen it opens, the lighter's scene)
  held a joiner of a new game for minutes, and for good while the host left the message open; with
  BioRand the joiner then gets the pack's start inventory once (`pc_biorand_start_kit`, `ev_flg` 1 is
  set by then). The joiner loads it through `bhPopGameData` (the continue path),
  then puts its own items, box (individual loot), health, weapon and status back (`own_restore`).
* **Regroups**: the host counts story cutscenes (15 s or longer) and character switches in the pose;
  a new count pulls the joiner (`bhSetDoorDemo` to the host's entry point).
* **Event items** (`EV_GRANT`): `GetItem` reports an add made by an event without asking; an item
  for the partner too (`grant_for_partner`: individual loot weapons, the lighter and key items;
  shared loot `for_both`) goes with count, room and position to the partner (the receiver checks
  the same rule), which keeps it pending in unused save-region words
  (`sys->itm` 320..359, 8 entries) and shows it on the floor of that room with a pickup trigger. A
  room without a record of the item gets the item's display model for the visit.
* **Item box** (`EV_BOX`, `EV_BOXFIX`): with shared loot, what was taken out and put in when the box
  screen closes; the host decides conflicts and sends back what the joiner could not have. An item
  the joiner took that the host had not (taken there first) leaves the joiner's inventory again
  (`inv_drop`). One it put in that the host's box had no room for (`box_back`) leaves the joiner's copy
  of the box and goes into its inventory, else into a free pending entry of the event items
  (`grant_return`: `GRANT_RET` and the word's top byte in the high half of the entry's x word) at its
  feet; the pickup restores the inventory as it was and adds that word (`pc_inv_add`), not what a
  pickup of the item gives, and the "already have one" rule of event items does not apply. Shown with
  the room's record of the item if hidden, else its display model (also beside a visible pickup of
  the same item). With all 8 entries in use it stays in the joiner's copy of the box. A host's put the
  joiner's copy has no room for stays the host's (its box is the one both use).

### Effects and voices

* **Effects** (`EV_FX`): `eff[]` is compared before and after each host enemy step, our player's
  step and our projectile's step; new entries go out once (number, type, flags, position, link,
  scale, angles, references as enemy slot / sender / receiver). Particle bursts and sparks go as the
  call. Mirrored projectiles show only; the owner's game does the damage. Enemy attack effects hurt
  the receiver's player where they land. Budget: at most 8 per frame and none while 48 events wait
  for acknowledgement; more wait (up to 256, oldest first) and go in the next frames, dropped only after 45 frames,
  in another room or with 256 waiting. Before, those over the budget were dropped: Alexia 1's flame attack starts 24
  burning blood puddles in 3 frames, 16 fires on her arm at once and 3 flames a frame, so the partner saw a third of the
  puddles (and their fires on the floor) and 8 of the 16 arm fires (measured: 40..105 effects dropped per fight). The Bandersnatch's stretched arm goes
  as `FX_ARM`. A shot of ours that hits a zombie's head, arm or leg in third person goes as `FX_REACT`
  (protocol 40: the slot, the region 1..5 and the shot's unit direction), and the receiver's zombie
  flinches the same way if its own "Locational Hit Reactions" is on and it plays in third person
  ([THIRDPERSON.md](THIRDPERSON.md#locational-hit-reactions)); outside the per-frame budget of received effects, like `FX_ARM`.
* **Which effects** (protocol 28, `coop_proto.c` `fx_rules`): only those a sender's window can start
  (a survey of every creation site in the decomp): 2 5 10 11 13 15 16 23 24 108 130 (blood, splashes,
  bolts, blasts, explosions, ripples, grenades), 250..298 (mince, fire, sand, acid, blood, the moth's
  powder, fluid), 303..306 and 350..399 (vomit, fire, sparks, blood emitters, poison). Each entry is
  fresh (modes 0: its own init runs on the receiver) and carries what its creators set: per effect the
  `type` and `mdlver` its tables have, its counters and delays, its flags, a link exactly when its step
  reads one (flg 0x80 with the work and node), its owner's texture (`stflg` 0x20, `tex_id` in that
  list) or model, `exp0` only where it belongs to a work. Left out on purpose: effects whose state
  cannot go as fields (OR_WORK effects, raw pointers in counters, a drawing function or extra slot set
  by the creator) and those only room scripts or other effects make. Anything else is refused.
* **Alexia 1's burning blood and blood pools** (protocol 57): the window covers the steps of every enemy its game runs (the
  guest's too, since protocol 56). Alexia 1's blood and flame puddles (effect 265, `en12.c` Blood, FlameLiquid: they ignite and
  burn the player standing in them) point at her fire manager (`exp1` = her `exp0` 0x20, an `eff[]` entry her Init makes in
  each game): `EV_FX` names it as that word of its owner's work (`x1`, rule `FXF_EXP1`), with the floor's normal (`ao`,
  `FXF_AO`), and the receiver's copy of her takes its own; before, it went as "pointers", so only the game that ran her saw
  her blood (in every order: the runner's game only). Her embrace's fire on the partner (252 on the copy of its stand-in,
  `ghost`) follows the receiver's player (before, "follows something unknown"). A blood pool (effect 300, `bhSetBloodPoolLnk`:
  two entries, the second its vertex work; zombies, Cerberus, Bandersnatch dying) goes as its call (`FX_POOL`: what it
  follows, its place with the table's offset, its angle, the table's values, its palette bank; `coop_fx_pool`); before, it was
  left out (its work is an extra entry) and showed only in the runner's game.
* **A partner that comes later** (into the room, or back from its menus, a door, a scene: while it does not watch, nothing
  goes out): the long effects it missed go out when it watches again (`fx_resync`), those it does not have yet: the windows
  record them also while the partner is elsewhere (per `eff[]` entry its `EV_FX`, and whether it went). Alexia 1's burning
  blood with the countdown it has left, her arm's fires with their delay and life left, a blood pool as its call, a fire on
  the floor (263, made by the blood's own step) as burning blood that ignites at once (its copy burns a fresh life: the
  fire's init draws one). Before, a guest who came into the fight 10 s after the host saw none of the 88..150 fires
  burning there (measured, relay 30 ms: 0 against 88 at its arrival, 83 against 168 200 frames later; now 88 / 88 and 165 / 178).
  Nothing new on the wire (these are ordinary entries).
* **Alexia 1's arm fires on the receiver**: her flame attack's 16 fires (274) follow her arm; her step fades them when the
  attack's motion comes round to frame 0 (`bhEne12_SetFireBintaEffect` 1, the 16 her work holds). The receiver's copies are
  not in her puppet's work and its step does not run: they burned their whole 300 frames, 9 s after the runner's had gone
  out, and in a long fight filled `eff[]` (the partner's next effects found no free entry: "eff[] full"). The puppet's
  step now fades the last 16 it got when its frame comes round in the attack or as the attack ends into her walk (an
  attack cut short by a hit leaves them burning, as on the runner).
* **Calls** (protocol 58, `FX_CALL`): effect starters that keep a node's matrix (OR_WORK effects, whose state overlays the
  entry's fields) or take a work go as their call, with the node as enemy slot and index (decomp hooks at their start,
  `coop_fx_call`; the receiver calls them with its enemy's node): the Tyrant's blood where he is hit and on the player he
  hits (`rySetEffBlood`, `rySetEffBlood2`: 309, 311), his claw planes (`bhEne19_SetClawPlane`: 307) and camera shakes (310),
  Monster Steve's dust and sparks (`bhEff_SetPtcl`, `SetPtcl2`, `SetPtcl2V`: 365, 366). Before, all of these showed in the
  runner's game only. Blood stains (301, `bhEne_SetBloodstain`: the Gulp Worm, the Black Widows, the moth, Alexia 2's
  room) go as generic entries (before, left out as if they went as a call).
* **The Tyrant's puppet** (protocol 58, local): the Tyrant's first step after his Init starts his camera effect (310), the
  driver of the blood he drips (349: it starts 303 while he walks) and, for his clawed type, his long claws (312, drawn as
  effects on his arm). A puppet's step does not run: on the partner's screen he dripped no blood (303: 0 against 2041
  samples) and had no claws. The puppet's step starts them now (`pc_en19_first`, the same code).
* Still each game's own: effects an event or room table starts (each game runs its own), shell casings (0: the shooter's
  model and matrix), effects other effects' steps start (they start them in each game from their copies).
* **Voices**: `Pose.voice_n` counts the sender's player voices, `Pose.voice` is the last one; the
  receiver plays each new count at the partner's position in the voice of the partner's model.
  Voice calls during a host enemy's step on the stand-in play nothing (the partner's game sends them).

### Added enemies and options

* `EV_SPAWN` (host): every enemy that exists on the host but not in the room file (F2 spawner,
  extra enemies) with slot, source room file and record, type, model version, variant, position,
  and the enemy variant's id (custom enemies, [ENEMIES.md](ENEMIES.md) "Enemy variants"; in what
  was padding, so the protocol is unchanged; an older joiner makes its base type).
  The joiner realizes it into the same slot; one that arrives while the joiner's room does not run
  waits (up to 900 frames). It also carries the randomizer records the host had to keep.
* `EV_EOPTS` (host): the enemy options (extra, placements, randomizer, seed, variety, event
  enemies, and the cutscene cast's on/off, models, assignment and imported models: protocol 29; its "Custom" list:
  `EV_CASTOFF`, protocol 31; its "Enemy Models" and that list: protocol 43), at
  every new session, before each game state and on every change. Placements and
  randomizer are computed from the room file (records, script, collision) and the seed only, so
  both make the same records in the same slots, event records included.
* Every active enemy slot goes every frame (protocol 45: no count cap); past `COOP_SNAP_BUDGET` bytes the rest wait by priority.
* **The cutscene cast** ([ACTORS.md](ACTORS.md) "Cutscene cast") is computed on each side from the
  host's options, the room file and the seed only, so both draw the same models in the same scenes;
  nothing per record is sent (it is only drawn: the records, their slots and snapshots are untouched). A side that runs
  out of display slots or texture memory shows that record as itself, only on its own screen.
* **Imported models** in the cast: each side sends the identity of its imported models list in
  `PoseExt.imp_id` (`cast_import_id`: a hash of the names and groups in list order, and of which ones a hidden
  source's are, [IMPORT_OUTBREAK.md](IMPORT_OUTBREAK.md) "Show in Model Lists"; 0 none). With the
  host's IMPORTED MODELS on, each side uses them only while the partner's `imp_id` equals its own (the
  same models in the same order, so the same picks); otherwise both pick from the built-in models
  alone, and nobody sees a model the other lacks. A game without a partner yet (the host before the
  joiner arrives) has no partner list: no imported models in its cast until then.

### Trade transactions

* The F3 trade (`EV_TRADE`): the offerer moves the item into **escrow**; the receiver answers
  "taken" or "refused" and keeps the answer in a ledger that outlives sessions; after a reconnect
  the offerer asks again (`TD_QUERY`).
* The trade screen (`EV_TSCREEN`): both sides send their state (grid, cursor cell, offered word,
  ready, requests). The host commits only when both are ready and the joiner's last state shows the
  host's current offer: it moves its item to escrow and sends `TS_SWAP`. The joiner checks it is
  still ready on exactly that pair, tries the swap on a copy of its inventory, applies it whole or
  not at all, and answers `TS_DONE` (kept in its ledger). The host adds the joiner's item and drops
  the escrow, or gives the escrow back. After a reconnect the host asks `TS_QUERY`; an unanswered
  swap is recorded as refused so a late copy cannot apply.
* When a session ends, held escrow goes back into the inventory (else the item box); a later
  "taken" answer removes that copy again.
* Every item that moves in or out (trades, escrow, item box fixes) goes through `pc_rules.h` `pc_inv_add` /
  `pc_inv_take` (ctest `rules`): all or nothing, and a word with count 0 (the Combat Knife as picked up, an empty
  gun, Claire's Gold Lugers) takes a cell like any other.

### Saved inventories and rejoin

* `EV_OWN` (joiner -> host): the joiner's own items (`COOP_OWN_SIZE` 1564 bytes: item words, status
  flags, weapons, health) as changed 64-byte chunks, at most once a second, the last chunk of a
  change marked. The host keeps up to 16 records per player id and writes them to
  `saves/NNN.coop-partners.bin` / `coop-partners-nn.bin` with its save (`save_glue.c` / `mc.c` ->
  `coop_save_written`). The host's copy the chunks go into (`own_in`) is cleared only for a new partner session (which
  sends all its chunks first), not when the partner times out: a stalled guest (its game held 15 s, a link down one way)
  comes back in the same session and sends only what changes. Up to 0.8.4, the time-out cleared the copy and the next
  change made a record of that chunk and zeros: the guest joined again, or the host's save was loaded, with an empty
  inventory, item box and status ("Restored your saved items" with nothing).
* The host answers in its `PoseExt.rec` whether it has a record (for the lobby's ITEMS row) and puts
  the record into the first `EV_BLOB` it sends that joiner (chunks with `pad` 1).
* **Rejoin**: `PoseExt.pid` and `PoseExt.tag` (`rdv_rejoin_tag`: BLAKE2b keyed with the secret over
  the session's code). A datagram from a new address that passes every check and carries the current
  partner's id **and** tag replaces the stale session at once. Session ids are random (`rdv_random`).
  The host remembers a partner that went without a goodbye and gives its rejoin the record.
* A guest whose session ended while it played in the host's game (`own_cont`, until its title) and that joins
  again with *Saved with the host* takes its current items as the fallback (`ITEMS_CURRENT`'s snapshots): the
  host's record wins when the host has one, else they stay (not the new-game inventory).

### Game over

* **Both** (`OPT_GAMEOVER_BOTH`): each game sends `PF_GAME_OVER` while its game over task
  (`gameover.c`, task 14: `tk_flg` 0x4000 set, `ts_flg` 0x4000 clear) runs. A new `PF_GAME_OVER` of the
  partner (an edge, not the level: a joiner still in its game over while the host's continued game runs
  starts nothing there) starts ours the way the scripts' `bhGameOverSet` does (`ts_flg &= ~0x4000`,
  `gov_md0` = `gov_md1` = 0), once our player is in control (`local_visible`, alive, the joiner with no
  game state on its way). The joiner's game over is held before its question (`gov_ct` kept below the
  50 at which `bhMainGameOver` asks).
* The host keeps the joiner's items at its continue point: `room.c bhPushGameData` (decomp hook) calls
  `coop_retry_point`, which copies the joiner's latest complete `EV_OWN`; a joiner that joins later
  counts with its first one. The push of the host's own Retry restart is the same point and keeps them.
  The game state the host's Retry sends goes with those items in place of the joiner's (`EV_BLOB` `pad`
  2), and the joiner loads it straight from its game over (`ts_flg |= 0x4000` first, as the game's own
  continue). `EV_OWN` carries in `tid` the last game state the joiner got, so items it sent before that
  continue reached it are not taken as its current ones.
* No: the host's session ends at the title as usual; a joiner whose session ends while it waits in (or
  for) the shared game over calls `bhReturnTitle`.
* **Each player**: the joiner's own Retry restores its own continue point first; until the host's game
  state is loaded it keeps the items it died with (`own_hold`: no `own` snapshot of the restarted game),
  which `own_restore` puts back. Before, a host busy in a menu or a cutscene sent its state late and the
  joiner kept its continue point's items instead (the world kept the host's flags, so the items taken since
  were gone).

### Metal detector

Room 0/9's script (event 0, started on entering floor zone 3, the north side with security box
`sys->itm[192..223]` at trigger 11, or floor 4, the south-west side with box `[224..255]` at trigger 12)
clears `rm_flg` bit 2 and sets it for each metal item `PlItemCheck` finds in the bag; carried that way,
entering zone 3 or 4 plays the "!" stop, and a gate zone (floor 5, 6) sounds the alarm: `ev_flg` bit 53
(shared progress), the shutters down, `ky_flg` bit 15 cleared, until the release switch (triggers 6, 7).
A clean pass sets no flag: the room's entry script opens the shutters and sets `ky_flg` bit 15 while
bit 53 is clear. Triggers 11 and 12 (type 3) start events 18 / 19, which open the box screen on
`cb_flg` 0x80000 / 0x100000 (`sub1.c` `ItemBoxInit`). Coming from zone 4 to zone 3 (`rm_flg` bit 10) plays
the reminder "Take the metal items you placed into the security box with you" (events 30, 32).

`OPT_SKIP_DETECTOR` (the host's `coop_skip_detector`; `coop_skip_detector()` is the session's value), in
`detector_glue.c`, only in 0/9 and only while `coop_on`:

* `bhPlItemCheck` finds nothing: every `PlItemCheck` of that room is event 0's, so `rm_flg` bit 2 stays
  clear and the stop, the alarm and its flags never happen, on both sides alike.
* Before scd1 each frame: a security box with no item in it has its trigger off (`flg` bit 0, as the
  script's `EtcAtariSet` does; the script never turns these two off, so on again is the room's own
  state); one with items keeps it until it is empty. With box 192 empty, `rm_flg` bit 10 is cleared in
  zone 3 before scd1 tests it (no reminder). The rule off in a session puts both triggers back on.

No item is ever moved: what a box holds stays reachable through its own screen.

### Quick start

`OPT_QUICK_START` (the host's `coop_quick_start`; `coop_quick_start()` is the session's value), `coop_glue.c`
`quick_start`. A new game's items come from `AllItemInit`: Claire's bag holds the manual (item 145, word
`0x910001`) and `sys->itm[383]` already lists FILE entry 0, the manual. Reading it (`fileview.c`) takes the
item out and sets `ic_flg[15]` bit 31. The combat knife on the table of 0/0 is item record 0 (item 8) with item
trigger 7 and `it_flg` bit 120: the room's scd1 `ItmCk` picks it up, its scd0 `ItmSetCk` leaves the spot empty
once the bit is set. `quick_start` puts the knife (`0x80000`: count 0, as `GetItem` gives it) in the manual's bag
slot, sets `ic_flg[15]` bit 31 and `it_flg` bit 120 and clears `ic_flg` bit 120, as `bhItmCk` does; with
`OPT_IMPORTANT` (shared loot) it marks bit 120 as an important spot (`IMP_SPOTS`) taken by us (`IMP_TAKEN`), as
`coop_item_taken` would. A bag without the manual is no new game's and is left alone.

* Host: `system.c bhSysCallMonitor` calls `pc_quick_start` right after `AllItemInit(0)`, the new-game step a
  loaded game skips (`ss_flg` 0x200); in a session as host with the rule on.
* Guest: `own_restore`, where a joiner without own items gets the new-game items (`AllItemInit`), before
  `imp_restore`: its knife spot stays taken by it, and `last` is taken after it, so nothing of it goes out as a flag
  change. Saved or kept items are not touched.

`ic_flg[15]` bit 31 is one player's state in the item flags that shared loot and a join's state give both: after
one player read the manual, the other's stayed in the bag when read from FILE, and the original's manual glitch
(the equipped slot left pointing at the item after the weapon) could not be done. `FileExit01` (TARGET_PC) also
takes our manual out when it is still in our bag (`pc_manual_in_bag`); in a single-player game the bit is never
set while the manual is in the bag, so nothing changes there.

### Ping and name tag timing

Each datagram's arrival time comes from the network: Linux `SO_TIMESTAMPNS`; Windows a small thread
waiting on `FD_READ` notes when data arrived. The pose's `t_ms` is stamped at send, `echo_age` is
send time minus the echoed datagram's arrival. Sample = arrival - our clock - the partner's hold,
smoothed (EWMA 0.1). The name tag's point goes with the recorded frame (`stream_point`) and is
interpolated with the in-between frames; it snaps on camera cuts and in vanilla mode.

## Protocol 42

`COOP_VERSION` is **64**; both players need builds with the same version (a mismatch is reported,
e.g. "The host uses co-op compatibility version 38; yours is 40. Use matching game builds."). The co-op server does not
look at the game protocol. Version history in short: 11 join code, 1200-byte datagrams, checked
events, `EV_ATR`; 12 `EV_FX`; 13 `EV_GRANT`; 14 `EV_TSCREEN`; 15 `EV_GONE`; 16 player id and rejoin
tag, `EV_OWN`; 17 trade requests; 18 voices; 19 the game rules `OPT_IMPORTANT`, `OPT_NO_RIBBON`,
`OPT_SKIP_SYNC`, the cutscene flags `PF_CINE` / `PF_SKIP` and `EV_SKIP` (synchronized cutscene skip),
shared loot as one pool (`EV_PICKUP` gives the partner only items for both; `undo`), the shooter's
aim height in `EV_ENE_HIT`, unknown flag and option bits refused; 20 `EV_EOPTS` carries the
randomizer's variety and event-enemy setting (the randomizer's choices changed, so builds of 19 would
make other enemies from the same seed); 21 `COOP_HIT_PRECISE` in `EV_ENE_HIT` (third person
"Precise Shots", [THIRDPERSON.md](THIRDPERSON.md#precise-hits)); 22 the game rules `OPT_GAMEOVER_BOTH`
and `OPT_SKIP_DETECTOR`, `PF_GAME_OVER`, `EV_BLOB` `pad` 2 and the `EV_OWN` `tid` (see "Game over",
"Metal detector"); 23 the game rule `OPT_QUICK_START` (see "Quick start"; it takes the last free bit of
`Pose.opts`, so a further rule needs a field of its own); 24 enemy slots 0..254 (`COOP_ENE_SLOTS`, the PC's
255 slots) in every slot field, and `EV_FX` marks its `FX_*` references in `refs` (the bytes 253..255 are slots now); 25 `Pose.use`, the trigger the sender is using (one player at a puzzle at a time, see "Puzzles"; the pose grew to 112 bytes); 26 `EneSnap.id`, the enemy type in the slot: a snapshot applies only to a slot holding the same type (`hokan_count` is 16 bits now; the snapshot stays 100 bytes); 27 `PoseExt.br`, `br_seed`, `br_id` (BioRand: the host's choice and each side's pack; `Pose.opts` has no free bit, so a field of its own; the extension grew to 104 bytes); 28 direct sessions are encrypted after a handshake bound to the whole join code (`PKT_HELLO`, `PKT_HELLO_ACK`, see "Security"), so `Pose.auth`, the 32-bit join-code proof, is gone (`rsv`, zero), the goodbye's `COOP_REJ_STATE`, and a generic `EV_FX` only for the effects co-op sends, each field checked (see "Effects and voices"); 29 the cutscene cast: `EV_EOPTS` carries `cast`, `cast_all`, `cast_assign`, `cast_imports` (the event stays 88 bytes) and `PoseExt.imp_id`, the sender's imported models (the extension grew to 108 bytes); 30 `EV_BRSEED`, the host's BioRand seed string and CLI checksum (a guest can generate the host's pack, see "BioRand"; the pose and extension are unchanged); 31 `EV_CASTOFF`, the host's cutscene cast "Custom" list, and `EV_EOPTS` `cast_all` 2 (Custom); 32 the cutscene cast's pools without the player files that have a talking twin (Claire's, Chris's, Steve's, Wesker's: their cutscene models stand for them, [ACTORS.md](ACTORS.md) "Talking twins"), so the same seed picks other models and the `EV_CASTOFF` bits name other entries (the event is unchanged); 33 `Pose.opts2`, more game rules
in the first of the pose's spare bytes (`OPT2_EXTRA_OBJECTS` 1, see "Extra item boxes and herbs"; unknown bits refused; the pose stays 112
bytes); 34 the cutscene cast gives Claire and Chris no pick (each screen shows them with its own player's look, [ACTORS.md](ACTORS.md) "Cutscene cast"), so the same seed picks other models for the other characters (nothing on the wire changed); 35 the cutscene cast also draws the creatures only cutscenes show (Nosferatu breaking out, 6040; [ACTORS.md](ACTORS.md) "Creatures"): a build before it would show them as themselves (nothing on the wire changed); 36 `EneSnap.root` in the snapshot's zero byte (`SNAP_ROOT_STILL` 1: the enemy's motion moves its position and its root node stays put, see "Puppets"; other bits refused; the snapshot stays 100 bytes), and the joiner poses a zombie's upper half. 37 `Pose.legs` and `legs_frm` in the two spare bytes (third person "Move While Aiming": the legs walking under the aim, see "Pose"). 38 `EV_EOPTS` `voices`, "Randomize Voice Lines" ([ACTORS.md](ACTORS.md) "Voice lines"; the event stays 88 bytes). 39 `EV_EOPTS` fills the union's 80 bytes with `types` (the randomizer's Types per Room) and `rate[32]` (its Custom rates), `variety` 2 (Custom) and `extra` up to 8 (the event stays 88 bytes; [ENEMIES.md](ENEMIES.md) "Randomizer"). 40 `EV_FX` of `FX_REACT` (third person "Locational Hit Reactions": the region where the sender's shot hit a zombie and the shot's direction, see "Effects and voices"; the event is unchanged in size). 41 `OPT2_HEADSHOTS` 2 in `Pose.opts2`, the host's "Headshots & Piercing" (the rifles' head damage, head bursts on killing head hits, the sniper rifle's piercing; [THIRDPERSON.md](THIRDPERSON.md#headshots-and-piercing)); the pose is unchanged in size. 42 the randomizer makes the Hunter and the Sweeper two kinds in Wild and Mild too (as in Custom; [ENEMIES.md](ENEMIES.md) "Randomizer"), so the same seed places other enemies (nothing on the wire changed); 43 `EV_EOPTS` carries the cutscene cast's
"Enemy Models" (`cast_enemy` 0..3) and its own "Custom" list (`cast_enemy_off`, 4 bytes: a bit per entry of the enemies'
list, set: not checked; [ACTORS.md](ACTORS.md) "Enemy Models"), so `EnemyOpts` is 88 bytes and `Event` 96; 47 (44-46 were the separate phase prototypes) snapshot records, quantized and delta-coded against the frame the peer acknowledged (`Pose.snap_ack` in the old `rsv`), with the motion's anchor and speed and a zombie's neck, and no count cap ("Snapshot records"), and `OPT2_OWNERSHIP`,
`EV_ENEOWN`, `EV_PLY_HIT` / `EV_GRAB` / `EV_UNGRAB` either way, `EV_UNGRAB` state 2 ("Engaged-player ownership"); 48 `EV_ENEOWN` and `EV_ESTATE` for the Cerberus, the Hunter/Sweeper,
the Bandersnatch and the anatomist too (each type's `exp0` with its pointer words kept, the `type` field taken), never for a
record the room's scripts act on (a 47 peer would copy a zombie's `exp0` into theirs); within 48, `OPT2_OWNERSHIP` became the lobby rule "Shared Enemy Control", off by default (before, on unless `RECVX_COOP_OWNERSHIP=0`; nothing on the wire changed). 49: the randomizer's Types per Room is a target in Wild and Custom, and extra enemies may take kinds the room lacks under it (other enemies from the same seed; nothing on the wire changed). 50: extra enemies anywhere in a room, up to "Extra Enemies" whatever its records, each with a dead flag of its own (`SpawnNote.dead` 1024 + the bit, `EV_FLAGS` words 120..160), and the randomizer's records read from this visit's code (other enemies from the same seed). 51: extra enemies only where the player can walk (inside the camera zones, by the player's own walls, from the entry positions) and a random 0.."Extra Enemies" per room (other enemies from the same seed; nothing on the wire changed). 52: the guest makes the host's randomizer result of each room load instead of drawing its own (`EV_SPAWN` with `SpawnNote.pad` `SPAWN_NOTE_DONE`: the room file and how many notes follow, then `SPAWN_NOTE_RAND` per record changed; `SPAWN_NOTE_KEPT` is gone): the two sides classified the records from their own story flags. 53: a joiner that loads a room with the host elsewhere draws its randomizer result and extra enemies itself and sends them (`EV_SPAWN` from the joiner, `SPAWN_NOTE_XDONE`), the host that comes in while it is there makes the joiner's, and the joiner hands its enemies in with their state (`EV_ENEOWN` states 3 and 4, then `EV_UNGRAB`; "The hand-in"). 54: every type outside the boss fights is handed in, the dead ones too (`EV_ENEOWN` state 3 `stflg_b` 1), with up to 0x204 bytes of `exp0` (an enemy without a child its own size, `ATR_WORK` pointers as table and index); the extras the joiner killed are made dead on the host; `SPAWN_NOTE_DONE` carries the room's records' hash ("Room files that differ"). 55: `EneSnap.link` (1 + a linked part's parent slot, in the `SQ_ID` field's bits 16..23): a zombie's upper half is matched by its zombie, not by its slot ("Room files that differ"). 56: the player first in a room runs its enemies until it leaves ("Who runs the enemies"): `EV_ENEOWN` 1 a make-before-break hand-over (`pset` 1: the giver leaves; `tid` 0: without its state; `stflg_b`: its frame), 5 the room's runner (`COOP_ROOM_*`), 6 "it runs here now"; `COOP_HIT_FWD` (a hit passed on to the runner); `Pose.busy` `BUSY_PAUSED` 5 and `BUSY_DOOR` 6; snapshots also with the partner in another room; events that come ahead of a gap are kept; `EV_ESTATE` packed (`coop_zpack`). 57: bosses go with their state when their runner leaves through a door (`own_types` shared 2, their `rm_flg` bits after their work), a Black Widow with its legs off (leg records after its work), `EV_FX` `x1` / `ao` (an effect's `exp1` as a word of its owner's work: Alexia 1's burning blood) and `FX_POOL` (a blood pool as its call). 58: `EV_FX` `FX_CALL` (`fxc`: an effect starter's call with an enemy's or a player's node - the Tyrant's blood, claw planes and camera shakes, Steve's dust and sparks) and effect 301 (blood stains) as a generic entry. 59: `OPT2_SHOVE` 8 in `Pose.opts2` (the host's "Break Free Pushes Enemies" in effect, its Auto resolved) and `EV_ENE_HIT` `COOP_HIT_SHOVE` / `COOP_HIT_MARK` (a push for the enemy's runner from where the sender broke free; [ENEMIES.md](ENEMIES.md#breaking-free)). 60: `Pose.chr` 2 with `costume` 1 is the Dreamcast Steve (part file 16: the receiver's import, else the PS2's Steve; [IMPORT_DREAMCAST.md](IMPORT_DREAMCAST.md)); a build before it found no model there. 61: `EV_EMODEL` (the host's "Enemy Models"). 62: no address of the sender's process on the wire, so Windows and Linux builds play together ("Windows and Linux": `EV_ESTATE` sends what the receiver keeps of an enemy's work as zeros, the Tyrant's `ewP` and the zombie's line-of-sight wall are kept, a grab's stand-in goes masked), `EV_EMODEL` names an import by `em.key` (the guest draws the original without it), `COOP_HIT_MARK` is gone (Break Free has no grab immunity); within 62 (nothing on the wire changed, builds of 62 from before play with it): the stand-in shows the partner's poses played out ("The partner's playout"), snapshots go every 4th frame while the partner is in another room ("Datagrams"; the receiver takes the gaps as lost datagrams), and a server session sends through the relay too while its direct path is silent ([SERVER.md](SERVER.md) "Direct to relay"). 63: `PoseExt.plat` and `caps` in two of `br_pad`'s zero bytes (the sender's system and CPU, and `COOP_CAP_BIORAND_GEN`; see "PoseExt" and "BioRand"): a 62 build refused their non-zero bytes, so the version went up. 64: `PoseExt.look`, the sender's look when it is an imported model, as its key (`emodel_import_key`: the import's source and folder name, the same whatever order each player imported its games in; 0 otherwise; the extension grew to 112 bytes). The receiver draws it (in the game and in the lobby's preview) when it has that import and shows its game, else the character played, as before: a 63 build sent an import as the character played (`Pose.chr`), so with imported models from Umbrella or Darkside Chronicles the partner turned into Claire in the game while the co-op hub, which names an import by its key, showed it. `Pose.pflg` and `Pose.flr` were added inside protocol 18,
`Pose.rcase` inside protocol 22, the aim pitch in `Pose.pflg`'s spare bits inside protocol 23 (0 means "not
sent", and receivers fall back; a receiver before the pitch reads `pflg & 6` only and keeps the straight pose).

All structures are little-endian with the 32-bit build's layout, which the 64-bit builds keep (pinned by
`_Static_assert`s at most 4-byte alignment; "Mixed architectures").

### Datagrams

At most `COOP_DGRAM_MAX` = 1200 bytes on the wire (below every internet path MTU). In a session each
is sealed: `"CVXE"`, a 64-bit counter, the datagram encrypted, a 16-byte Poly1305 tag (28 bytes more:
`rdv_seal`, directly with the handshake's keys, through a server with the server session's). A
frame's content goes into as many datagrams as needed, each starting with the pose so each is useful
alone:

```
Pose (112) | Event x nev (96 each, nev <= 16) | [u16 len, u8 part, nene snapshot records: len bytes] (if nene) | PoseExt (108, if PF_EXT)
```

The size must be exactly that sum. The first datagram of a frame carries the `PoseExt`. Events: every new one
goes in the frame it was queued (up to 96 a frame, so a grab's `EV_ESTATE` chunks and its `EV_GRAB` go at once)
and once more in the next frame (a lost datagram of a burst then costs a frame, not a round trip); one not acknowledged
goes again once its answer is overdue (the round trip + 80 ms, at most 600), at most 64 sent again a frame. The receiver
applies them in order; since protocol 56 it keeps those that come ahead of a gap (a datagram lost, or overtaken by a later
one) until the gap is filled. Before, it dropped them, and each came again only once its answer was overdue: with jitter
that reorders datagrams a hand-over's 50 events waited for one resend after another, up to 8.4 s, and every event behind
them with them. Before, every unacknowledged event went again in every frame, at
most 16: a grab's handover took 5 round trips (190 ms on a LAN, 400-860 ms over the internet). Snapshots: up to
`COOP_SNAP_BUDGET` (2400) bytes of snapshot records per frame (protocol 45, see "Snapshot records"), every slot we run
every frame in practice. The receiver keeps each slot's under its frame ("Enemy playout"). **While the partner is in
another room** our snapshots only keep its copies of our room's enemies current for when it comes in (protocol 56), so
they go every 4th frame (`snaps_sparse`; they are still built every frame: the motion anchors and the hand-over seeds
stay current). Full rate again as soon as the partner's pose names our room (its door towards us, its loading: what it
first shows of ours is a frame old, not 4) and while a hand-over of one of ours is under way (`giving`, `take_at`, the
new runner's first snapshot not seen yet). Measured, the host running three zombies in 0/6, the guest in 0/1, bytes a frame
the host sent (of them snapshots): 80 ms +-20 ms, 2 % loss: direct 362 (139) -> 257 (36), relayed 372 (148) -> 269 (48);
150 ms, 5 % loss: direct 368 (145) -> 262 (42), relayed about 1050 (840) -> 432 (211). In the same room nothing changed.
On the guest's entry its zombies are within 2 units of the host's in the first 40 samples (before: 2-3) and move at most
5-6 units between two samples 2 frames apart, before and after (a zombie's walk).

| Packet type (`Pose.type`) | Meaning |
|---|---|
| `PKT_POSE` 1 | A frame's pose with events, snapshots, extension. |
| `PKT_BYE` 2 | Goodbye: a bare `Pose`, sent three times by every stop and at exit. `reject` 3 (`COOP_REJ_REMOVED`): the host removed us; 4 (`COOP_REJ_BIORAND`, a joiner's): its BioRand pack is not the host's; 5 (`COOP_REJ_STATE`, a joiner's): the host's game state failed its checks there (the joiner leaves rather than wait for the same again). |
| `PKT_REJECT` 3 | Host to a sender it will not adopt: `reject` 1 wrong join code, 2 already has a partner. At most one per second, plain text (the only datagram a session sends unsealed). |
| `PKT_HELLO` 4, `PKT_HELLO_ACK` 5 | The direct handshake (`CoopHello`, as large as a `Pose`: magic, version, type, a zero byte, the 32-byte public value, zeros), joiner to host and back; never inside a session. |

### Pose (112 bytes)

| Bytes | Fields |
|---|---|
| 0-15 | `magic` "COOP" (0x504F4F43), `version` u16, `type` u8, `flags` u8, `sid` (sender's session), `snap_ack` (protocol 45: the newest frame of the peer's snapshots taken whole, 0 none; 28..43 zero; 27 and before: the 32-bit join-code proof) |
| 16-31 | `seq` (sender's frame counter; older poses dropped), `t_ms`, `echo_ms`, `echo_age` (ping) |
| 32-39 | `chr`, `costume`, `stg`, `rom`, `pos` (room entry point), `opts` (host's game rules: `OPT_INDIVIDUAL` 1, `OPT_TRADE_FREEZE` 2, `OPT_IMPORTANT` 4, `OPT_NO_RIBBON` 8, `OPT_SKIP_SYNC` 16, `OPT_GAMEOVER_BOTH` 32, `OPT_SKIP_DETECTOR` 64, `OPT_QUICK_START` 128), `regroup` (host counter), `mfile` (sender's own part file - 10) |
| 40-91 | position (3 floats), angles (3 ints), `mtn_no`, `frm_no` (the frame shown, before the step's advance: `actor_frame`), `mtn_md`, `hokan_count`, `hokan_rate`, `wpnr_no`, `hp`, `mode0`, `mode1`, `nev`, `nene` |
| 92-107 | `stflg`, `ev_ack` (highest event id applied from the peer), `mset` (`MSET_OWN` -1, `MSET_ROOM` -2, `MSET_NONE` -3, or an enemy slot 0..254), `busy` (`BUSY_NONE/EVENT/MENU/BOX/TRADE`; protocol 56 `BUSY_PAUSED`: in game, its enemies stand still, and `BUSY_DOOR`: a door or the next room loading, before `BUSY_NONE`), `reject` (`PKT_BYE`, `PKT_REJECT`) or, in `PKT_POSE`, `rcase` (the room case of the room the sender is in + 1, 0 not sent; same room means the same case too, and the follow loads it), `voice_n`, `voice`, `pflg` (`flg & 6`: hit / held; bits 0 and 3-7 the aim pitch, -31..31 steps of 60/31 degrees, 0 straight or not sent: `coop_pitch_get`), `flr` (`flr_no + 3`, 0 not sent) |
| 108-111 | `use` (the room trigger the sender examined and is held by + 1, 0 none: the partner does not take it meanwhile), `opts2` (host's further game rules: `OPT2_EXTRA_OBJECTS` 1, `OPT2_HEADSHOTS` 2, `OPT2_OWNERSHIP` 4 "Shared Enemy Control", `OPT2_SHOVE` 8 "Break Free Pushes Enemies" (protocol 59); other bits refused), `legs` (the walk under the aim: bits 0-1 which walk, bit 2 backward, bits 3-7 the hips' turn in steps of 4 degrees: `coop_legs_*`), `legs_frm` (its frame + 1, 0: none) |

`flags`: `PF_IN_GAME` 1, `PF_VISIBLE` 2, `PF_ROOM_MTN` 4, `PF_WANT_BLOB` 8 (joiner asks for the
game state), `PF_EXT` 16 (a `PoseExt` follows), `PF_CINE` 32 (in a cutscene its skip button could
skip now), `PF_SKIP` 64 (pressed skip in it: waits for the partner), `PF_GAME_OVER` 128 (our game over
runs; every bit of `flags` is in use).

**Skip Cutscenes Together** (`OPT_SKIP_SYNC`): the skip button reaches the game as pad bit
`0x10000` (`pad.c bhSetPad`; `system.c bhSysCallGame` sets `cb_flg 0x10000000`, which the room
script's skip branch tests). `coop_skip_pad` (called from `trade_pad`) withholds it while the partner's
pose says `PF_CINE` in our room, and notes the press (`PF_SKIP` in our pose from then on). The host,
in a cutscene with `PF_SKIP` of its own and the partner's, sets `cb_flg 0x10000000` and sends
`EV_SKIP`; the guest applies it only while it still asks in a skippable cutscene of that room. A
request ends with the cutscene; while the partner is no longer in one in our room, a pending request
skips at once.

### PoseExt (112 bytes)

`name[16]`, `lchr` (lobby model), `lobby` (lobby open), `items` (joiner: `ITEMS_NEW/SAVE/HOST/CURRENT`),
`rec` (host: `REC_UNKNOWN/NONE/HAVE/OFF`), `note[40]` (what the player chose), `pid[16]` and `tag[16]`
(joiner: player id and rejoin tag), then BioRand (protocol 27): `br` (host: 1 it plays its pack; joiner: 1 it
has a pack; anything above 1 refused), (protocol 63) `plat` (the sender's system `COOP_OS_*` in the low 4 bits:
1 Windows, 2 Linux, 3 Android, 4 other, 0 unknown; its CPU `COOP_ARCH_*` in the high 4: 1 i686, 2 x86_64, 3 arm64,
4 other; a value above those refused) and `caps` (`COOP_CAP_BIORAND_GEN` 1: it generates BioRand packs, not on
Android; an unknown bit refused), one zero byte (else refused), `br_seed` (the sender's pack's seed number,
0xFFFFFFFF unknown), `br_id` (its identity, `biorand_id`: a hash of `log_pl0.txt` with the seed string and spoiler,
and the room files' names and sizes; 0 no pack). A joiner whose `br_id` differs from the host's while the host's
`br` is 1 says goodbye with `COOP_REJ_BIORAND`. Then (protocol 29) `imp_id`, the sender's imported models
(`cast_import_id`, 0 none; see "Added enemies and options"), and (protocol 64) `look`: the sender's look ("Character
Model", as played) when it is an imported model, its key (`enemymdl.h emodel_import_key`, as `EV_EMODEL` names an import),
0 otherwise. Any value passes the checks: the receiver looks it up in its own imports (`coop_glue.c coop_partner_look`,
only those of a game it shows, logged once per key: "coop: the partner's look: our import K (name)" or "... an import we
do not have ...: shown as the character played") and draws that one on the stand-in (`coop_look.c partner_chr`: its
actor index, over the sender's own part file as a catalogue model) and in the lobby's preview (`g_coop.peer_lchr`
`COOP_CHR_IMPORT + k`); one it lacks shows as the character played (`chr`). `pc/tools/coop_look_check.sh` (needs Umbrella
and Darkside imports, `RECVX_IMPORT_MODS`) checks both ways and the lobby. Only printable ASCII is shown. `plat` is shown with the partner's name in the lobby ("Ann (Android)") and in the
status line (F3, the lobby's STATUS: "127.0.0.1:7140, encrypted, Android arm64"), and logged ("coop: the partner
plays on Android arm64 (cannot generate BioRand packs)"); `caps` decides the BioRand case below. Test aid:
`RECVX_TEST_PLATFORM=android` sends Android without `COOP_CAP_BIORAND_GEN` and plays a guest's BioRand part as Android.

### Snapshot records (protocol 45)

`EneSnap` is no longer sent as it is. The block's `part` is the datagram's index among the frame's datagrams with
snapshots (bits 0-3) and bit 7 on the last one. A record: slot (u8), `age` (u8), a varint change mask over the 30
fields of `CoopSnapQ` (`coop_proto.h` `SQ_*`), then per changed field a zigzag varint of the difference to the
base, 32-bit wrapping. `age` 0: the base is zero (a full record); otherwise the slot's state of the sender's frame
`seq - age`, always a frame the receiver acknowledged whole (`Pose.snap_ack`: every part in, every record's base
there), the newest one within `COOP_SNAP_HIST` (16) frames, else a full record. A lost datagram or acknowledgement
only makes later records larger; a receiver that lacks a base (restarted) drops that record and acknowledges
nothing until the bases age out. Quantized: position and capsule to 1/64 unit (the capsule relative to the
position), `frm_no` and `mtn_frm0` to 1/256 frame (truncated: the whole frame is exact); the rest exact. Order
and budget: an enemy and its linked parts are a group, kept in one datagram where they fit; each group gains 4 per
frame near a player (10 m) or targeting the partner, 1 otherwise, and the highest go first, its gain reset when sent.
New fields: `mtn_add` (the motion's speed as played: the game's, 0 while the motion stands still), the anchor `mtn_seq`/`mtn_frm0` (from that sender frame
`frm_no = mtn_frm0 + (seq - mtn_seq) * mtn_add`, modulo the motion's length; the sender re-anchors whenever that
would not hold, and every frame for back-and-forth motions), and `neck` with `SNAP_NECK` 2 in `root`: a zombie
upper half's node 11 and node 8 yaw after its step (`bhEne01_SearchNeck`), which the puppet sets after posing.

### EneSnap

Slot (0..254), `mode[4]`, model index (`mlwP` as index into the enemy's `mdl[]`, -1..15), motion set (offset
0..511 from the enemy's own set, `MNW_ROOM`, `MNW_KEEP`), `flg flg2 stflg mdflg`, position, angles,
`mtn_no` (< 512), `frm_no`, `mtn_md`, `hokan_count` (16 bits), the enemy type `id` (< 100), `root` (`SNAP_ROOT_STILL` 1: the root
node's x and z are 0 after the step; other bits refused), `hokan_rate`,
hp, hit capsule `watr[7]`. The receiver applies an active slot's snapshot only to an enemy of the same `id` (the slot
layouts differ where one side made an enemy the other did not: a moth's leader, children, eggs), and not a new
enemy's (`mode[0]` 0) to one whose own Init ran.

### Events

`Event` (96 bytes): `id` (reliable, in order), `type`, `idx` (enemy slot 0..254 or a type-specific index),
`stg`, `rom` (events for another room are dropped), then an 80-byte payload.

| Type | Id | Direction | Payload |
|---|---|---|---|
| `EV_ENE_HIT` | 1 | either | Our shot hit a puppet: joints, damage, hit bits, hit point/direction, weapon; `flg` also carries the shooter's aim height (`at_flg & 0xE` << 8, with `COOP_HIT_AIM`) and `COOP_HIT_PRECISE` when the shooter's "Precise Shots" judged it (a zombie's head then bursts only from a head hit), `COOP_HIT_FWD` (protocol 56) when the receiver of the shooter's event passed it on to the game running the enemy (once at most). Protocol 59: `COOP_HIT_SHOVE` (no hit: the sender broke free from a grab at `dp`, the runner knocks the enemy back, `pc_shove_apply`; only with `COOP_HIT_FWD`, no joints, damage or other bits) (protocol 59..61 also `COOP_HIT_MARK` 0x10000, the sender's grab immunity; refused since 62) |
| `EV_PLY_HIT` | 2 | host | A host enemy hit the partner's stand-in: hp delta, flag bits, modes, direction |
| `EV_BLOB` | 3 | host | Game state chunk (save region; `pad` 1: its items are the joiner's saved ones; 2: the host's Retry of a shared game over, with the joiner's items of that continue point) |
| `EV_FLAGS` | 4 | either | 1..6 changed flag words: set and cleared bits, base event id |
| `EV_PICKUP` | 5 | either | Item taken: item for the partner too (0: spot only), spot, its `it_flg` bit; `undo` 1 (host only, bit given): both took that spot, the joiner's pickup goes back |
| `EV_LOST` | 6 | either | A key item used up |
| `EV_ESTATE` | 7 | either | Enemy state chunk (enemy work, `exp0`, linked child, for a grab the player); protocol 56: the transfer is `coop_zpack`ed (a u16 size, a bit per 4-byte word, the words not zero) |
| `EV_GRAB` | 8 | either | A zombie grab handed to the victim's game: child slot (255 none), model/set indices, the stand-in's flag changes, the `EV_ESTATE` transfer id |
| `EV_UNGRAB` | 9 | either | The grab refused (without state: the giver lets the zombie go), handed back with its state, or over (state 2: the victim's game runs it on) |
| `EV_TRIG` | 10 | either | World event block: gate flag set/bit/value, room case, script signature, action offsets (24 per event, up to 48) |
| `EV_TRADE` | 11 | either | F3 trade: `TD_OFFER`, `TD_ANSWER`, `TD_CANCEL`, `TD_QUERY`; transaction id, item word |
| `EV_BOX` | 12 | either | Shared item box: words taken out and put in (up to 16) |
| `EV_BOXFIX` | 13 | host | Box correction: items the joiner could not have |
| `EV_SPAWN` | 14 | either | An added enemy (`SpawnNote`), the randomizer result of a room load (`SPAWN_NOTE_DONE`, `SPAWN_NOTE_RAND`); from the joiner (protocol 53) its own result and extras of a room it was in first, then `SPAWN_NOTE_XDONE` |
| `EV_EOPTS` | 15 | host | Enemy options: extra 0..3, placements, randomizer, seed, variety 0..1, event enemies 0..1, cutscene cast 0..1, its models 0..1, assignment 0..1, imported models 0..1, its enemy models 0..3 and their unchecked entries (4 bytes) |
| `EV_ATR` | 16 | either | 1..2 room records (wall, trigger, floor, object) after a world event |
| `EV_FX` | 17 | either | An effect started here (`FX_BURST` 308, `FX_PARTICLE` 302, `FX_ARM`, `FX_REACT`, `FX_POOL`, `FX_CALL` (protocol 58), or a generic entry). What it follows (`idx`), its model's owner and `exp0` are each an enemy slot or, with their bit in `refs` (`FXR_IDX` 1, `FXR_OWNER` 2, `FXR_EXP0` 4), `FX_RECEIVER` 0, `FX_SENDER` 1 or `FX_NONE` 2 |
| `EV_GRANT` | 18 | either | An event gave the sender an item: item, count, floor, position |
| `EV_TSCREEN` | 19 | either | Trade screen op (below) |
| `EV_GONE` | 20 | joiner | Dead enemies (up to 26: slot, type, model version) |
| `EV_OWN` | 21 | joiner | The joiner's own items, chunk of 1564 bytes total; `tid`: the last `EV_BLOB` transfer it got |
| `EV_SKIP` | 22 | host | Both pressed skip: the cutscene ends now (`op` `SKIP_GO` 1; `stg`/`rom` the host's room) |
| `EV_CASTOFF` | 24 | host | The cutscene cast's "Custom" list ([ACTORS.md](ACTORS.md) "Custom": a bit per "All models" entry, set: not checked): bytes `at`..`at`+`n`-1 (`at` a multiple of 64, `n` 1..64, within 272; `pad` 0), each chunk that changed and all of them to a new partner, before `EV_EOPTS`. The guest keeps them for the session (its own list stays) |
| `EV_ENEOWN` | 25 | either | Who runs enemy `idx` (`gr` fields): 0 refused (the giver runs it on), 1 a hand-over (`EV_ESTATE` transfer `tid`, 0 none; `pset` 1 the giver leaves; `stflg_b` its frame; `flg_b` type and look), 2 taken back / the receiver runs it already, 3 a guest's claim (guest only), 4 the host's answer (host only), 5 the room's runner (`child`: `COOP_ROOM_CLAIM` host, `COOP_ROOM_DONE` guest, `COOP_ROOM_HOST` host), 6 the receiver of a hand-over runs it now (`stflg_b`: its frame) |
| `EV_EMODEL` | 26 | host | Its "Enemy Models" ([ENEMIES.md](ENEMIES.md) "Enemy models"), at the session's start and on every change: `v` a choice per category (`enemymdl.h`; the unused ones 0); (protocol 62) an import is `EM_IMPORT` with its `key` (`emodel_import_key`: its source and folder name), never its index in the host's list. The guest draws the original for an import it lacks (or whose game it has unchecked) and for a random group over imports while the two import lists differ (`PoseExt.imp_id`) |
| `EV_BRSEED` | 23 | host | While it plays BioRand, to each new partner and when they change: its pack's seed string (`str[68]`, `log_pl0.txt`'s `Seed:`, BioRand's alphabet, `R` and the dashes in place; all 0: unknown) and the first 12 hex digits of its CLI archive's SHA-256 (`dig[12]`, lower case; all 0: unknown). The guest decodes the string too (`biorand_seed_decode`; one it cannot read counts as unknown). |

Transfers (`EV_BLOB`, `EV_ESTATE`, `EV_OWN`) carry a transfer id, total size, offset (a multiple of
64) and length (64, the last chunk less); a transfer is complete only when every chunk of that id
arrived, and a new id restarts it.

Trade screen ops (`EV_TSCREEN`):

| Op | From | What |
|---|---|---|
| `TS_REQ` 1 | either | Request (its id `sid`) |
| `TS_CANCEL` 2 | either | Request withdrawn |
| `TS_OPEN` 3 | either | Accepted: both open screen `sid` |
| `TS_CLOSE` 4 | either | Left the screen |
| `TS_STATE` 5 | either | Our side: grid words, cells (8/10), equipped word, our cell and word, the partner's cell and word as we saw them, ready |
| `TS_SWAP` 6 | host | Commit: transaction id, both cells and words |
| `TS_DONE` 7 | joiner | Swap made or not (and why) |
| `TS_QUERY` 8 | host | After a reconnect: what became of transaction `tid` |
| `TS_WANT` 9 | either | Request the partner's cell and its word (`TSC_NONE`, 0: withdrawn) |
| `TS_DECLINE` 10 | either | Decline the partner's request |

### Reliability and sessions

* Events are reliable and ordered: ids from 1, resent until the peer's `ev_ack` covers them; the receiver applies
  only the next id, and keeps the ones that come ahead of it (protocol 56). The send ring holds 512 unacknowledged
  events; when it is full nothing is dropped: the push fails and the frame ends with a resync (a new
  session id, both streams restart, the host's game state goes over).
* A new session id from the peer resets both event streams and the pose sequence check.
* 3 s without a datagram: partner "not responding"; 15 s: lost (joiner stops, host waits again).
* The host adopts the first sender whose datagrams open with keys of the join code (see "Security");
  once a partner is there, datagrams from anyone else are dropped (a stranger with the code gets
  "busy", rate limited).

### Windows and Linux

Windows and Linux builds of the same `COOP_VERSION` play together (a Steam Deck joins a Windows host). What guarantees it:

* The wire is the 32-bit game's own little-endian layout on both (`Pose`, `PoseExt`, `Event` 96 bytes, `EneSnap` and the
  snapshot records, each field of a fixed type; `_Static_assert`s in `coop_proto.c` and `coop_glue.c`). Both builds are
  i686 with the same structs (`BH_PWORK` 1408 bytes).
* No address of the sender's process crosses (protocol 62). The two builds place their memory elsewhere (`ene` is at
  0x30afcea0 in the Linux build and 0x30a30f60 in the Windows one), and so do two builds of other commits. Everything that
  names something in memory goes as an index or is left out:
  * an enemy's state (`EV_ESTATE`, `ene_pack`): of its `BH_PWORK` only the allow-listed plain fields (`ene_fields`;
    models, motion sets, links, works, matrices, capsules go as zeros), its model as `mdl` (index into its own `mdl[]`),
    its motion set as `mnw` (offset in its set); of its work (`exp0`, `own_types`) every pointer either as a record of the
    room's collision (`atr`: table and index), the Tyrant's action as its `En19ActTbl` row, or kept by the receiver, which
    has its own (`keep`: other enemies, children, effects, joint rows, its own player). The kept ranges go as zeros.
    Before 62 they went as the sender's values (ignored by the receiver), except the Tyrant's `ewP` (0xC0, outside its
    keep range), which the receiver took: its plane fight's wind and fall code read another address there;
  * the stand-in in a grab's state (`grab_out`): masked like an enemy;
  * a Black Widow's legs off (`BwLeg`): plain values only (the leg's work is floats, ints and a flag word);
  * effects (`EV_FX`): their enemy or player as a slot or `FX_SENDER`/`FX_RECEIVER`, their models as indices, a spark
    burst's 18 parameter words (no pointer among them); an entry with any other pointer is not sent;
  * hits, flags, items, the save region (`EV_BLOB`), items (`EV_OWN`), triggers (script offsets), box and trade
    contents, the cast list, Enemy Models (imports by key): values and indices only.

| struct copied byte-wise | pointer fields | on the wire |
|---|---|---|
| `BH_PWORK` (`EV_ESTATE`, an enemy) | `mskp`, `skp[]`, `mbp[]`, `txp[]`, `mdl[]`, `mlwP`, `lkwkp`, `exp0..3`, `mtx`, `obj_a/b`, `mnwP/Pb`, `mtn_tp`, `cpcl`, `kdnp`, `dan_ap` | zeros (`ene_mask`); `mlwP` as `mdl`, `mnwP` as `mnw` |
| `BH_PWORK` (`EV_ESTATE`, the grab's stand-in, `grab_out`) | as above | zeros (62; before: raw, read only through the allow-list) |
| `exp0` zombie (en01/en01b) | 0x00..0x20 parts and children, 0x70 line-of-sight wall, 0x74 stairs | zeros, kept (0x70 since 62) |
| `exp0` Cerberus, Hunter/Sweeper, Bandersnatch, anatomist | walls, the other Hunter, helper, joint row | zeros, kept |
| the same: the record a step reads (Cerberus 0x40 stairs, Hunter 0x74 ledge, Bandersnatch 0x54 climb) | `atr` | table+index; NULL in such a step (a build before sent zeros) is refused, the enemy let go from its puppet |
| `exp0` Black Widow / Giant Black Widow | legs, babies (kept); surfaces (`atr`) | zeros / table+index |
| `exp0` moth, bat, Spotter, albinoid, baby spider, ceiling trap | wings, effects, walls (kept or `atr`) | zeros / table+index |
| `exp0` Tyrant (`FW_WORK`) | 0x48 `prgP` (row), 0x68 `b_prgP`, 0x94..0xB8 `ply_act`, **0xC0 `ewP`**, 0x1D4 `e0aP`, 0x1DC/0x1E0 claws, 0x1E8 `cam_clrP` | row index; zeros, kept (0xC0 since 62: before, the sender's address) |
| `exp0` Gulp Worm, Alexia 1, Alfred, Monster Steve | segments, walls, fire effects, laser, joint row | zeros, kept / `atr` |
| `BwLeg.x0` (a Black Widow's leg off, 0xD4 bytes) | none | as is (62: floats checked to the end) |
| `OR_WORK.free4` (`FX_BURST`, 18 words) | none (counts, floats, colours) | as is |
| `SYS_WORK` save region (`EV_BLOB`) | none | as is |

Test aid `RECVX_COOP_PTRSCAN=1` logs every word we send in an event or an enemy state that points into our image, which
holds all the game's memory (code, tables, data, `eff[]`, `ene[]`, `ply`, `sys`, the arena, `room`, `pool`,
`Ps2_tex_mem`). A 64-bit build finds an 8-byte pointer anywhere in it, and one cut to its low 4 bytes when the image's
low words are no common int or float (run without address randomisation, `setarch -R`, as the check below does). A
32-bit build's image reads as floats of 4.7e-10..2.0: it logs the words below 7.6e-6 (the code, data, `Ps2_tex_mem`,
the arena's first 30 MB); pointers higher up (the rest of the arena, `room`, `pool`) read as ordinary floats there, so
the 64-bit side of a mixed pair and the table above, kept by hand, cover them (`own_types`; any new hand-over type
needs its pointer fields in `keep` or `atr`). `pc/tools/coop_crossplay_check.sh OUT [PORT]` (about two minutes; needs
`build/pc/recvx_shift`, this build relinked with `-Ttext-segment=0x30100000`): the guest runs the relocated build, the
host this one, a zombie scene with grabs and a Tyrant handed over with its state; it fails on a crash or any pointer on
the wire. With the protocol 62 changes taken out it fails: a zombie's parts (state words 0x588..0x590), the Tyrant's
`ply_act` and effect table (0x638, 0x754) and its `ewP` (0x640, the relocated guest's `ene` 0x30bfc9a0: wrong on the host).

### Mixed architectures

The experimental 64-bit builds (Linux x86-64, Windows x64; BUILDING.md "64-bit configuration") play with
the 32-bit ones of the same `COOP_VERSION`, either way round, direct or through a server's relay; the
wire format is the same, nothing changed in the protocol:

* The wire structs (`Pose`, `PoseExt`, `Event`, `AtrRec`, `CoopHello`, `EneSnap`) are pinned to 4-byte
  alignment at most, so i686, x86-64, Win32 and Win64 lay them out alike (checked against the debug
  info of all four builds); the rendezvous protocol and the server's handover state are written field
  by field.
* An enemy's state goes in the 32-bit `BH_PWORK` byte layout (`coop_own.c` pins its offsets); a 64-bit
  build writes and reads it field by field, and its work (`exp0`) by `offsetof` of the 32-bit fields
  (the Tyrant's `FW_WORK` in the hand-in check). Pointers never cross (protocol 62, above), so the
  width of a pointer does not matter on the wire.
* The game itself runs alike: the same frame stream, pictures and sound on Linux i686 and x86-64
  (ARCHITECTURE.md "Determinism").

`pc/tools/coop_crossplay_check.sh` takes the two builds as `RECVX_BIN` (host) and `RECVX_BIN2` (guest):
with a 32-bit and a 64-bit build, both orders pass (the zombie grab across games, the Tyrant handed
over with its state, no pointer on the wire). A 32-bit and a 64-bit `recvx-server` serve both kinds of
client.

## Security

Co-op is meant for playing with friends. The host and joiner trust each other's game for game
outcomes (a host could give a partner any items); the checks below keep a malformed or hostile
datagram from corrupting memory or crashing the game.

**Every received datagram** is opened with its session's keys (a forged, altered or replayed one is
dropped) and passes `coop_check_all` (`pc/src/net/coop_proto.c`) before anything changes (peer, session,
event stream or game):

* Header (`coop_check_dgram`): size at least a `Pose`, magic, version, a known type, a non-pose exactly a
  `Pose`; for a pose `nev <= 16` (`COOP_EV_FRAME`) and the size exactly what the counts and the snapshot
  block's own length say (`nene` is a byte: up to 255, bounded by that length); `PoseExt` enumerations
  in range.
* Pose (`coop_check_pose`): finite position (below 1e7, as every float checked here), `busy`, `mset`, `flr` (floors -2..29) and `rcase` in
  range, no `flags`, `opts` or `opts2` bit this protocol does not have.
* Every event (`coop_check_event`) within range for its type and **direction**. Host only:
  `EV_BLOB`, `EV_BOXFIX`, `EV_EOPTS`, `EV_SKIP`, `EV_BRSEED`, `EV_CASTOFF`, `EV_EMODEL`, `TS_SWAP`,
  `TS_QUERY`, `EV_PICKUP` with `undo`, `EV_ENEOWN` 4 and 5 (but `COOP_ROOM_DONE`). Joiner only: `EV_GONE`,
  `EV_OWN`, `TS_DONE`, `EV_ENEOWN` 3, `EV_ENEOWN` 5 `COOP_ROOM_DONE`, `EV_SPAWN` `SPAWN_NOTE_XDONE`.
  Everything else goes either way: with Shared Enemy Control the joiner runs enemies too, so `EV_PLY_HIT`,
  `EV_GRAB`, `EV_UNGRAB`, `EV_ESTATE` and `EV_SPAWN` (the joiner's randomizer results and extras) come
  from both sides. Examples: joints -1..63, damage 0..10000 and none on an absent joint, only the hit
  bits, weapon < 23; flag words < 120 (and the extras' dead-flag words after them); item words id
  1..155, count <= 999; enemy slots < 255; transfer chunks aligned and inside the total; effects only as
  listed in "Effects and voices", references an enemy slot or `FX_*`; world-record objects in slots
  4..31; grant positions within the save format; `EV_SKIP` only `SKIP_GO` in a room 0..9 / 0..99;
  `EV_SPAWN`'s record `type` within the tables its enemy indexes by type (`coop_ene_type_ok`) and `flr`
  -2..29; `EV_BRSEED` only BioRand's alphabet and shape.
* Every snapshot record (`coop_check_snap`, as `coop_snaprx_take` decodes it): slot < 255, model index
  -1..15, motion set and motion < 512, enemy type < 100, finite floats.

Then, when applying:

* Motion numbers are checked against what is left of the 512-entry set they index (an enemy's set
  may start mid-way). A model index must name a model there.
* An enemy's state (`EV_ESTATE` with `EV_GRAB`, `EV_UNGRAB`, `EV_ENEOWN`; `coop_own.c` `ene_unpack`) is
  copied through an allowlist of field runs (`PW_RUNS`: modes, position, flags, motion state, counters,
  damage); ids, types, model data, every pointer, the slot index and the active/linked bits stay local.
  Its type and modes must be within the tables the enemy's code calls through (`coop_ene_modes_ok`), a
  few per-type `exp0` words within theirs (`ene_modes_ok`). The fields the game indexes with are kept in
  range (`coop_ene_idx_fit`): `flr_no`/`flr_nob` -2..29, `wpnr_no`/`wpnl_no` and `comb_wep` (the weapon of
  the last hit, which the enemies' own damage tables are read with) < 23, `djnt_no` -1 and
  `lok_jno`, `clp_jno[]` (-1 ends it) below the model's node count; out of range, ours stays. `kdnidx`
  (`bhClrUseKaidanFlag` clears a bit in the record it names), `flr_snd`, `footeff` and `src_no` are
  always ours: each game finds them itself. The host takes back only slots it handed over.
* `EV_GRAB`'s image of our own player: only the grab's start is taken (`mode0` 4, `bhCtrPly_mode0[9]`;
  `mode2` < 2, `bhEne01_PlyDmgMode[2]`; `coop_grab_ply_ok`), with its position finite, its motion in our
  set, no wall between, within 10 units.
* An added or randomized enemy (`spawn_glue.c` `spawn_at`, every path: the host's notes, the joiner's,
  `rec_become`): its record type and floor are checked again as above.
* The game state is checked before loading: version, character, a stage/room/case a room file exists
  for, difficulty, a floor -2..29, finite position, weapons < 23, items < 156 in the inventories and
  boxes (`sys->itm` 0..255) and in the pending event items (`GRANT0`, with their floor: 6 bits of
  -2..29, `coop_grant_flr`). Word 0 of each of the four inventories is no item but the equipped slot,
  which the game reads and writes the weapon in the hand with: 0..11. The other words
  of `sys->itm` are no items and take any value: the important item spots (256..287, bitmaps),
  BioRand's marker and pack id (288, 289), the files read (383, a bit per file), unused words.
  The same check (`coop_save_check`, `coop_proto.c`: it needs no game, so `test_coop` runs it field by
  field) is what every save load passes. A state that fails ends the joiner's session with the reason
  (it would only get the same again), and the host shows that it left. Room follow only to a room that exists.
* `pos_no` and `evt_posno` (the state's, Follow host's entry) index the entries of the room they were
  set for, which need not be the state's room, so the check cannot hold them to a count. Nor can the
  game where it reads with them: the disc's own doors lead past the count (7/3 has one entry and is
  entered at 1, 2 and 3; the game reads what follows in the room file, and a port that put the player
  at entry 0 there would not be the game). `pc_entry_no` (`room.c`, `event.c`) keeps the read inside the
  room file's data: past its end, entry 0. What a host can do with an entry number is therefore what
  it can do with the state's position: place the partner anywhere.
* Effects: the partner's references must name works that are here, with the node (`lkono`), model
  and texture (`tex_id` within the texture list) the effect will index; at most 64 a frame and 256
  alive (half of `eff[]`).
* World events and records: see "World events and records" (only the receiver's own script's
  blocks and writes). Of a block's actions a controller op runs only behind a `LoadWork` that the same
  list ran here (`coop_trig_step`): never on the work some other script selected last.
* Item box changes apply only with shared loot; trade requests only for the open screen and when our
  real inventory holds exactly that word at that cell.

A new wire field the game indexes with needs its bound here and a row in `test_coop`
(`test_events`, `test_index_fields`); `ctest coop_fuzz` (`pc/tests/fuzz_coop.c`, ASan + UBSan) runs the
receive side on mutated datagrams. The two-instance checks (`pc/tools/coop_*_check.sh`) each default to
their own port; in one network namespace run them only with distinct ports.

**Limits**: per frame at most 96 datagrams, 128 KB and 3 ms of reading (checked before a datagram is
read); oversized datagrams and ICMP errors are skipped. 1200-byte datagrams are never fragmented.

**Join code and direct sessions** (protocol 28, `coop_proto.h` `CoopDirect`): the code is 8
characters of a 32-character alphabet (40 bits) from the system's randomness; the log shows only its
first half. It is the password of a PAKE handshake (CPace on X25519, Monocypher): both games map the
code to a curve point G (Elligator 2 of `BLAKE2b("recvx direct v1 G" || code)`), the joiner sends
`Y = X25519(y, G)` for a fresh secret y in `PKT_HELLO`, the host answers with its own in
`PKT_HELLO_ACK`, and both take `K = X25519(own secret, other's Y)` with both values and the whole
code into `BLAKE2b-512`, which gives one XChaCha20-Poly1305 key per direction. Every datagram of the
session is then sealed with a 16-byte Poly1305 tag (counter nonces, a 64-entry replay window); the
host takes a partner, and the joiner listens to a host, only when its datagrams open with these keys.
So:

* A wrong code gives other keys: the host cannot open the joiner's datagrams (and answers "wrong
  join code"), nothing the joiner sends is taken, and nothing of its game state reaches it.
* Nothing on the wire lets anyone test codes offline, not even a whole recorded handshake (the
  values are uniform points; K needs a secret): each guess costs a handshake with the host, answered
  only then. An attacker who intercepts a join can try one code per handshake it intercepts.
* The host answers at most `COOP_HS_RATE` (20) new handshakes a second in all, keeps at most 64
  (an answered one stays at least 3 s however many come), lets each address have `COOP_HS_ADDR` (4)
  guesses open at a time, and after each wrong code an address waits: 250 ms, doubled per failure, up
  to a minute, forgotten after 10 minutes (`CoopGuard`, the last 32 addresses). A guesser gets at most
  20 guesses a second however many addresses it has (four a minute per address after nine failures);
  the code is one of 2^40, so on average 2^39 guesses: about 870 years at that rate. A flood of
  handshakes can delay a join (the budget is shared), not get in.
* Until the first sealed datagram opens, the handshake's packets and `PKT_REJECT` are plain text, and
  whoever can send from another's address can send them. None of them decides anything alone:
  * An answer (`PKT_HELLO_ACK`) proves nothing. The joiner keeps its secret and one set of keys per
    different answer, seals its datagrams with each in turn and repeats its HELLO once a second; the
    first answer whose keys open a datagram is the host's, and the others go (with more answers than
    the table holds the joiner starts over with a new HELLO). Each answer is one guess at the code
    for its sender, as before.
  * The host keeps a handshake that a datagram did not open with (it counts as that address's
    failure once and is answered with one "wrong join code"): the datagram need not be the joiner's.
    It gives no second guess, since its keys follow from one code only. A HELLO again gets the same
    answer; an address with a proven session is not made to wait.
  * A direct joiner takes a refusal only while it has keys, and ends the join on it only if nothing
    of the host's opens within 5 s (`REJ_WAIT`; through a server the refusal is sealed and ends it at
    once). A wrong code therefore shows after 5 s.
  * What stays: a sender who forges a joiner's address before that joiner ever proved the code (a
    HELLO and a datagram that does not open) makes that address wait, as a wrong code would; the
    per-address wait cannot tell them apart.
* Everything is encrypted: someone who reads the traffic learns nothing of the game.

**Through the server**: every session is encrypted end to end (X25519 key exchange,
XChaCha20-Poly1305 per datagram, Argon2id for the password); the room code and the introduction are
bound into the session keys. Without a password a passive observer, including a logging server, learns nothing; a
room password also protects against an actively malicious server. Details and the server's own
limits: [SERVER.md](SERVER.md).

**Rejoin and saved items**: the player secret never leaves `recvx.key`; the rejoin tag is bound to
the session's code. A takeover needs a non-zero tag that matches.

## Determinism and limits

* Each game simulates its own frames; nothing is lockstep. Enemies of a shared room are the host's;
  the joiner sees them one way trip late, and the host sees the partner's stand-in one way trip
  behind (an attack lands where the host saw it).
* Only explicit fields travel. Room memory layout is deterministic per room load, but depends on
  what was loaded before, so raw structs are sent only where needed (grab state, save region) and
  then through allowlists and checks.
* Placements and the randomizer depend only on the room file, the seed and the story flags; a joiner that loads a
  room in the same moment as the host (following it through the door) may draw its own before the host's result
  arrives (logged: "came after our load of it").
* Bandwidth (two instances, 30 frames/s): a pose-only datagram ~164 bytes; a host in a room with 30
  enemy slots ~3.4 KB per frame in 3 datagrams; effects add at most a few percent. The joiner sends
  ~170 bytes per frame.

## Known limits and risks

* A black (or frozen) screen while you can move: a script's fade to black whose fade-in never ran, or the
  under-water view's full-screen picture left on without its effect, after co-op cut a script step short.
  After 3 s in normal play (no event, scene, door or menu) the screen fades in / the room is drawn again
  (`coop_glue.c screen_guard`, logged "the screen stayed black" / "the room was not drawn"); before, it lasted
  until the next door.
* UDP and IPv4 only; networks that block UDP cannot play (no TCP fallback).
* Two players only.
* Only zombie (en01) grabs are handed over to the victim's game; other grabbers reach the victim as
  a hit. A larva a moth lays on the partner rides on the partner's stand-in in the runner's game only
  (at most three; its bites reach the partner as hp loss; it goes when the partner leaves the room). The grab's start
  takes a one-way trip during which that zombie stands still in the runner's game.
* Two games simulate one enemy only one at a time, so where it changes hands the giver's view of it is a round trip
  behind afterwards: with Shared Enemy Control (between attacks) the giver's copy eases back that far (the blend back).
  When the runner leaves the room the player staying sees no gap.
* An enemy not in a state to go with its state when its runner leaves (mid-grab, on stairs, most types mid-attack: the
  table of "The hand-in") runs on in the other game from what it showed, let go (a zombie stands, another type starts its
  Move): what the snapshots do not carry (counters, its private work) is that game's own. So does every enemy when the
  runner's game ends or crashes, or does not hand them over for 45 frames (1.5 s) after leaving.
* A network outage (3 s without a datagram) holds the other player's view of the enemies its partner runs; after it,
  they are where the runner has them now (a jump by what they did meanwhile).
* The runner's own scenes (a cutscene, an item's scene, a text a room script shows) stop its enemies, as in single
  player: after 8 frames (`PAUSE_LEAVE`) they go to the partner playing in the room (only the host's examine of a
  trigger lets them run, see "The host's examine").
* The partner has no facial animation and no aim pitch.
* Some effects are not mirrored: shell casings (the shooter's) and those an effect's own step starts from a pointer the
  record cannot name (see "Effects and voices").
* A cutscene the joiner triggers alone plays only for the joiner (its flags reach the host).
* A puzzle solved by the partner's own steps in our room changes our room's walls, triggers, object
  placement and effects (its entry script's), not its lights or which models show: those follow when the
  room is entered again. A door or bridge moved that way jumps to its end position (no animation).
* One player at a trigger: two presses on the same trigger within one pose's trip (a ping) both
  get in.
* A room whose entry script writes world flags sets them for both when either enters (the lifts'
  floor, the palace piano's music, ambient voices, a room's entry cutscene: transient state that the
  room sets again). Of the clears that undo a solution only 9/31's is kept from it (see "An entry script
  that would undo a solution").
* Of a world event's results that depend on local state (per-room flags, timing), only collision
  and object placement are synced afterwards.
* Both taking one pool item (shared loot): the player who gives it back gives the amount a pickup
  of that item adds (`getbulletmax`); an equipped weapon, or a stack used up meanwhile, is not taken
  back (logged). Which player keeps it follows the order the flags arrive, not the order of the
  "Yes" presses: a player still in the status screen after taking has not sent its pickup yet.
* Shared loot, a pool item from the partner's event that this game replayed: given back by amount as
  above, only while the replay's window is open.
* A key put into the item box is not "used up" for the partner.
* Two voices of the partner within one lost datagram's frames play only the last.
* Enemy options changed in game: a joiner that loads a room before the change arrives builds that
  room with the old options until it loads it again.
* Items held in escrow live in memory until the session ends; closing the game while one is held
  loses it with the unsaved state.
* Through a server, a relayed session ends if the server restarts.
* Duplicate Weapons and Ribbons: a pickup is known as one only when it happens in a session with the
  rule on. A weapon the host took while playing alone (or before this build) is gone for a joining
  partner too; one a guest took in its own game before joining can be taken again.
* Synchronized skip: the skip waits for the partner's pose (one way trip) and, when the joiner asked
  second, its skip comes one round trip after its press. A scene the partner has not started yet
  (it replays it a moment later) does not hold the first press.
* The joiner's lobby shows the host's game over and metal detector rules and enemy options, not its
  loot, skip and ink ribbon rules.

## Test aids

Environment variables for headless and scripted runs. Frames are co-op frames unless noted.

| Variable | Effect |
|---|---|
| `RECVX_COOP_TRACE=1` | Log poses, events, flags, enemies, world events, effects, sounds (stderr). Also the enemy owner checks: "STALL" (host: our enemies have not run for 30 frames while the partner plays in our room; expected during the host's own scenes and script texts, which stop them as in single player) and "ORPHAN" (guest: a puppet without the host's state for 60 frames). |
| `RECVX_COOP_STATS=1` | Every 300 frames: datagrams, bytes, effects sent/dropped, ping; how the partner's poses were shown ("coop: partner playout: ...": exact, between, carried on, held, newest). |
| `RECVX_COOP_PARTNER_RAW=1` | The stand-in shows the partner's newest pose as it comes, as before "The partner's playout" (the comparison runs). With `RECVX_COOP_TRACE` every frame logs the pose shown ("coop: partner shown at frame ..."). |
| `RECVX_COOP_ECHO=n` | Show our own pose n frames late as the partner, without a network. |
| `RECVX_COOP_CODE=CODE` | Fix the host's join code (logged as a warning). |
| `RECVX_COOP_E2E=0` | Server sessions without a password unencrypted (logged as a warning). Not in released builds (`RECVX_TEST_OVERRIDES=OFF`, BUILDING.md "CMake options"). |
| `RECVX_COOP_FORCE_RELAY=1`, `RECVX_COOP_NO_PUNCH=1`, `RECVX_COOP_PUNCH_MS=ms` | Server path: always relay, no hole punching, punch duration. |
| `RECVX_COOP_DROP="from:to,..."` | Send nothing in those frames; `RECVX_COOP_DROP_EVENTS` holds back only the events. |
| `RECVX_COOP_LOSS=pct` | Drop that share of our datagrams at random. |
| `RECVX_COOP_NETSIM="delay_ms,jitter_ms,loss_pct"` | A network path in our send path (`net.c`, every datagram, also the server's): each waits delay + uniform(-jitter, +jitter) ms, never leaving before the one sent before it (a path keeps a burst's order), and that share is lost; a thread sends them when due. Set it on both instances for both directions (through a server it is each player's leg to it). Two instances on one PC, Linux or Windows, without a proxy. |
| `RECVX_COOP_REJOIN="frame,..."` | Join again (new session). |
| `RECVX_COOP_KICK=n` | Host: "Remove Partner" at frame n. |
| `RECVX_COOP_BYE_GRABBED=n` | Joiner: Disconnect n frames into a zombie grab it runs. |
| `RECVX_COOP_KILL="hostframe:slot[:damage],..."` | A lethal hit (or one of that damage) on our enemy in that slot, as the weapon code leaves it. |
| `RECVX_COOP_OWNERSHIP=0\|1` | Host: forces "Shared Enemy Control" (engaged-player ownership) off (0: the host runs the enemies, only zombie grabs of the joiner go over) or on (1), whatever the setting says; the joiner follows the host's rule either way. |
| `RECVX_COOP_SCENE="hostframe:slot:frames"` | Host: from that frame its game stops its enemies as a scene does (`Pose.busy` `BUSY_PAUSED`; after `PAUSE_LEAVE` frames they go to the joiner, leaving), and in the frame it hands `slot` over the scene's event takes that one back (`EV_ENEOWN` 2 in the same datagram as the hand-over; `coop_scene_check.sh`). |
| `RECVX_COOP_PTRSCAN=1` | Linux: log every word we send in an event or an enemy state that points into our image ("pointer on the wire"; 64-bit: also cut to 4 bytes; "Windows and Linux", `coop_crossplay_check.sh`). |
| `RECVX_COOP_ALIVE="hostframe,..."` | Log the room's living, shown enemies (slot:type), how many `ed_flg` bits are set, `rm_flg` (a kill-count door's bit), and the story flags word by word ("flags at host frame"). |
| `RECVX_COOP_ENEPOS="hostframe,..."` | Log the room's enemies (not linked parts): slot:type.look@x,z,hp,mode0, `D` dead, `H` hidden (also one of ours waiting for the runner's state, protocol 56; `coop_handin_check.sh`, `coop_owner_check.sh`), `G` the guest's game runs it. |
| `RECVX_COOP_SYNC=n` | Every n host frames both sides log what must agree: the shared flag words, who is where, the room's enemies (`pc/tools/coop_sync_compare.py HOSTLOG GUESTLOG` lists what stays different). |
| `RECVX_COOP_WARP="hostframe:x:z,..."` | Both players to x/z at that host frame. |
| `RECVX_COOP_VOMIT="hostframe,..."` | Host: the walking zombie nearest the partner vomits. |
| `RECVX_COOP_JUMP="hostframe"` | Host: its Hunters jump to a ledge and it leaves the room at once (they go to the partner's game in the jump). |
| `RECVX_COOP_CRAWL="hostframe,..."` | Host: its walking zombies become crawlers (as a knock-down with little health left), which crawl towards their target and grab its legs. |
| `RECVX_COOP_ORPHAN=frame` | Put our player in a grab with no holder, 3 m off (failsafe test). |
| `RECVX_COOP_NO_EMBRACE=1` | Both sides: Alexia 1's step that starts her embrace (`en12` BR00, which kills its victim at its frame 60 whatever its health) is undone (her modes as before it, the victim's busy flag off), so a fight of two players with `RECVX_INF_HEALTH` runs on without game overs (about one every 320 frames otherwise). |
| `RECVX_COOP_STALE="hostframe,..."` | Our player's busy flag set with no enemy to clear it (the busy flag watchdog's test). |
| `RECVX_COOP_LARVA="hostframe,..."` / `RECVX_COOP_HATCH="hostframe,..."` | A moth's larva on our player (as one carried into a room) / our larvae hatch now (not while held). |
| `RECVX_COOP_BUSYLOG=n` | Every n frames: our player's busy flag, modes, motion, whether the status screen is open, the larvae (count, the last one's mode2/mode3 and player: 1xx ours, 2xx the partner's). |
| `RECVX_COOP_FX=0` | Send no `EV_FX`. |
| `RECVX_COOP_FXLIVE=n` | Every n frames, log the live `eff[]` entries per effect number (`id:live/from the partner`, 1263 / 1265: Alexia 1's fires and burning blood) stamped with the host's frame, to compare what the two screens show. |
| `RECVX_COOP_GOTO="hostframe:x:z:angle,..."` | Our player alone to x/z, facing angle (0..65535), at that host frame. |
| `RECVX_COOP_PAD="hostframe:hex,..."` | These game pad bits pressed for one frame (`b00` confirm/Cross, `10000` the cutscene skip button). |
| `RECVX_COOP_TEST_KILL="frames:levelmask"` | End the replayed world event's tasks of those levels that many frames into a replay. |
| `RECVX_COOP_GRANT="item:stage:room[:floor:x:y:z],..."` | As if the partner got these items from events there. |
| `RECVX_COOP_TAKE=n` | Walk onto a shown event item and take it. |
| `RECVX_COOP_TRADE="frame:slot:count"` | F3 trade: offer; `"0:0:0:1"` / `"0:0:0:0"` accept / decline offers. |
| `RECVX_COOP_BOX="frame:entry,..."` | Take a box entry out (100 + n puts inventory slot n in), as the box screen would. |
| `RECVX_COOP_TSCREEN="hostframe:act,..."` | Trade screen actions: `k` trade key, `s<cell>` select, `r` confirm, `l` leave, `d` Disconnect, `i` log inventory, `c<cell>` / `cp<cell>` cursor ours / partner's, `a` confirm on cursor, `b` cancel, `w<cell>` request (`w-1` withdraw), `o` offer the requested, `x<cell>` wrong request, `P<hex>` pad presses, `M<x>/<y>[l\|r]` mouse. |
| `RECVX_COOP_TS_LOSE="s<n>"` / `"d<n>"` | Host's n-th `TS_SWAP` / joiner's n-th `TS_DONE` not sent. |
| `RECVX_TRADE_TRACE=1` | Every 10 frames: enemies frozen?, a hash of their state. |
| `RECVX_ENEMY_POSE=1` | At every frame each zombie's motion, its upper half's, root, joint angles (`epose`) and joints as drawn from its position (`emtx`), with the host frame they show (the joiner's: its last snapshot's) and whether the step ran here (`pc/tools/coop_enemy_sync_check.sh`). |
| `RECVX_ENEMY_TRACE=dist` | One line per step of every living enemy within `dist` units of a player: type, target (`H`, `h` while the partner is no target, `P`), distances, modes, motion, whether each player counts as busy, run here or puppet, its flags (`fl`: 0x20 hittable) and `stflg`, a guest puppet's frames since the host's state (`age`); on the host also an `atk` line per attack on the partner. |
| `RECVX_TEST_JOIN="n,..."` / `RECVX_TEST_STOP="n,..."` | F3 Join / Disconnect at the n-th frame hand-off. |
| `RECVX_TEST_TITLE=n` | Back to the title from a game (as game over "No"). |
| `RECVX_TEST_SAVE="gameframe:slot,..."` | Write the game in progress as a save (with the partners file). |
| `RECVX_LOBBY_KEYS="frame:text,..."` | Type into the edited lobby field (`\|` Enter, `` ` `` Escape, `<` Backspace). |
| `RECVX_SHOW_OVERLAY=3` | Open the F3 window at start. |
| `RECVX_DUMP_OVERLAY=1` | With `RECVX_DUMP_FRAMES`: also dump the window with the overlay (name tags, windows). |
| `RECVX_INF_HEALTH=1` | The F2 infinite-health cheat (survive grabs in tests). |

General test aids used with these (`RECVX_TELEPORT`, `RECVX_WARP`, `RECVX_EQUIP`, `RECVX_FLAGS`,
`RECVX_SKIP_CINE`, `RECVX_SPAWN`, `RECVX_KEYS`, `RECVX_TEST_EXAMINE`, `RECVX_TEST_ROOMFLAGS`, `RECVX_MENU_MOUSE`, `RECVX_EXIT_FRAME`,
`RECVX_TRACE_SND`, `RECVX_DUMP_*`) are listed in [ARCHITECTURE.md](ARCHITECTURE.md).

ctest `coop` (`pc/tests/test_coop.c`) checks every event type from the side that sends it and
refused from the other, malformed variants of each (`EV_SKIP`: its op, its room, from the joiner; `EV_BRSEED`: the alphabet, case, length, the dashes, the digest, from the joiner), pose
fields out of range and every pose flag and game rule (all eight bits of each are in use), datagram headers, every effect co-op sends against its rule (crafted ones refused: unknown effects, type 65535, modes, missing textures and models), the direct handshake (keys of every code character, replays, the backoff and its bounds), transfers, the event
ring, join address parsing, world event actions, record merging, the spots a room script wakes enemies on
(`coop_wake_scan`: 0/8's block, and the blocks it must not take: a door, the player's work, a world flag, a "not
there" test, an else part, an event the script lacks, a block on the spot touching no enemy), the target rule and
the loop guard, then fuzzes 200000 random and mutated datagrams. ctest `net` covers the socket (busy port,
oversized datagrams, receive timestamps) and port mapping start/stop cycles.

`pc/tools/coop_wake_check.sh OUT [PORT]` (needs the disc image, `RECVX_ISO`, and a build, `RECVX_BIN`; about two
minutes, so not in ctest): two instances in 0/8, only the joiner steps onto the floor that wakes the zombies and
fires; it fails unless the host logs the partner on that floor, its zombie turns hittable and goes for the joiner,
the joiner's hits are applied, and neither side logs STALL or ORPHAN.

`pc/tools/coop_lugers_check.sh OUT [PORT]` (the same needs, about three minutes): the host, without sub machine
guns, skips Steve's swap in 3/10 while the joiner, holding them, waits in 3/9; it fails unless the host gets the
Gold Lugers and sends them, and the joiner keeps them for 3/10 and finds them there.

`pc/tools/coop_enemy_sync_check.sh OUT [PORT] [ITEM:COUNT]` (the same needs, about two minutes): both in 0/6, the joiner
fires at its zombies (handgun, or e.g. `8:1` the knife, `6:60` the grenade launcher) with `RECVX_ENEMY_POSE=1` on
both sides; each of the joiner's zombie poses is compared with the host's of the same frame (or the next). It fails
unless the joiner's hits land, under 3% of the poses have a drawn joint more than a unit off, no zombie is off for 25
frames in a row, no puppet shows the same host frame for 15 frames in a row, and neither side logs STALL or ORPHAN
(before the upper half was posed, nearly every pose was off).

`pc/tools/coop_crash_cases_check.sh OUT [PORT]` (the same needs, about three minutes): the crashes the random players found
(`pc/tools/playtest.py --coop`): the guest follows the host as its map or status screen opens; Hunters handed over in a jump; an
enemy of the F2 spawner that the host's fresh load of the room no longer has goes for the guest too; and a guest that asked to
skip a cutscene the host then leaves arrives in the host's room (no request is answered during a door).

`pc/tools/coop_roomchange_check.sh OUT [PORT]` (the same needs, about two minutes): both in 0/8 of a new game, the
host goes to the heliport 6/10, whose entry block fires at once, and the joiner follows while `RECVX_TEST_READ_HOLD=150`
holds its room file read (its room data cleared that long). It fails unless the host's world event waits until the
joiner's room is set up and is then handled in 6/10, and neither side crashes. With `RECVX_BIORAND_MODS` (a mods
folder with a BioRand pack with random doors in `biorand/`) also the reported case: the host kills Nosferatu in 6/10
with its read held, and the joiner's entry block of 7/24 waits for the host's room.

`pc/tools/coop_gameover_door_check.sh OUT [PORT]` (the same needs, about four minutes): "Game over: Both", one player dies again and
again while the other, alive, walks through doors. The survivor's own game over starts while it still walks; no door may start
then (`pc_door_gameover`, both the player's doors and a script's): the next room was read over the memory of the game over
screen, which went on writing into it. It fails if a side crashes or no shared game over came.

`pc/tools/coop_join_check.sh OUT [PORT]` (the same needs, about two minutes): a joiner of a new game while the host is in
0/0's opening and never presses a button: N in the session before the title's NEW GAME, L joining with F3 while the
host's "If I were equipped with a lighter..." is open; with `RECVX_BIORAND_MODS` also B and BL, the same from the lobby's
START of a BioRand game. It fails unless the host sends its state in the opening, the joiner joins 0/0 with the new-game
inventory (BioRand: the pack's start inventory once, as many items from events as the host's new game had), and neither
side crashes (main before `blob_now`: no state in all four).

`pc/tools/coop_look_check.sh OUT [PORT]` (the same needs and `RECVX_IMPORT_MODS`, a mods folder whose `import/` holds
`umbrella/` and `darkside/`, linked read-only; about a minute): the partner's imported look (protocol 64, `PoseExt.look`).
Both players' Character Model is their first import. K: the host has Darkside only, the guest both, so the host's import
is at another index in the guest's list; M: the other way round; L: as K with the guest in the lobby. It fails unless
the guest shows the host's import at its own index (K), a player without the partner's import shows it as played (K's
host, M's guest), the lobby's preview shows it (L), and neither side crashes (0.9.0: the partner was Claire in all).

`pc/tools/coop_items_check.sh OUT [PORT]` (the same needs, about three minutes): saved partner inventories over two
sessions. In the first the guest's bag is set and the host saves (save file 1 and its partners file); the second starts
both again with the first's save folders, the host loads save 1 with the lobby's START and the guest joins with *Saved
with the host*. P: plain, the guest joins again in the second session; T: in the first the guest sends nothing for a while
(`RECVX_COOP_DROP`), the host times it out and the same session comes back, then only its health changes, it joins again
and the host saves. It fails unless the host's save holds the guest's bag (T: and the later health), the guest joins again
with it and joins the second session with it. Main before the `own_in` fix: T's guest joined again, and the second
session, with an empty inventory.

`pc/tools/coop_gone_check.sh OUT [PORT]` (the same needs, about three minutes): a new game in 0/6 with an extra enemy
(the host's `enemy_extra`), the joiner with `coop_follow = 0`; three pairs at once. A: the host goes to 0/7, the joiner
kills a zombie record and an extra, then leaves too; the host comes back, then the joiner. B: the same, but the joiner
stays until the host is back (`EV_GONE`). C: the host kills them while the joiner is in 0/7, and the joiner comes back
alone (it draws the extras itself, protocol 53: the dead one stays away). It fails unless the killed ones stay dead on both sides, each side logs the other's extra dead flag arriving
(`EV_FLAGS`), and both see the same enemies in the same slots.

`pc/tools/coop_handin_check.sh OUT [PORT]` (the same needs, about four minutes, 20 instances at once): the joiner is in a
room from ~1000 host frames with the host in 0/1 ("Extra Enemies" 5, the randomizer, seed 88119), the host comes in at
~3000, the joiner leaves at ~3440; ten pairs at once: A 0/2 (the joiner kills record 3), B 0/6 (it kills record 1), C 0/6
(it kills the extra), D 0/2 with `ev_flg` 104 (walking zombies, records the room's scripts act on: handed in to the host,
which kills one), M as D without the randomizer and the joiner with a modded RM_0020 (made from the disc image into OUT),
M2 5/63 with a look of another count of linked parts, T1..T4 bats and Spotters (0/13), ants (9/17), Black Widows (6/9),
Tyrants (1/0, Custom rates). It fails unless the joiner has the randomized enemies and the extras before the host comes,
the host makes the joiner's extras (no second set; the one it killed dead, its corpse shown on both sides), at 3400 both
sides list the same enemies, HP and dead ones within 6 units, no enemy moves more than 12 units in 5 frames on the joiner
while the host comes in nor on the host while the joiner leaves (`RECVX_COOP_ENEPOS` every 5 frames), the host's kill counts
in both games' `ed_flg`, both warn of the different room file, and each type of T1..T4 goes to the host with its state when
the joiner leaves. Main before protocol 53: B and C jump 70-77 units (a Hunter back at its start), and no extras on the
joiner until the host comes; before 54: T3 jumps 72 (Black Widows), T1 23, T2 13, C leaves the host without the corpse, M
jumps 136.

`pc/tools/coop_owner_check.sh OUT [PORT]` (the same needs, about four minutes, 14 instances at once; protocol 56, "Who runs
the enemies"): seven pairs over an in-order path with jitter and loss both ways (`RECVX_COOP_NETSIM`, `NETSIM` default
"40,10,2"): E1 the guest comes into the host's 0/6, E2 the host into the guest's, L1 the host leaves 6/9 (Black Widows) to
the guest, L2 the guest leaves 0/6 to the host, R both come into 0/2 at the same frame, H the guest's scripted hits (1 each,
every 10 frames on three slots) while the host goes out and in twice, S as H with Shared Enemy Control. It fails unless no
enemy moves more than 12 units in 5 frames on either side (entries, leaves, hand-overs), both sides list the same enemies
afterwards, the leaving runner's enemies go with their state, and no hit is lost (each slot's HP falls by its hits). Main
before protocol 56: the entering side's enemies stood at their records' places up to 16 frames (34 to 182 units), the
Black Widows jumped when the host left, hits were lost around hand-overs.

`pc/tools/coop_scene_check.sh OUT [PORT] [SCENE] [SLOT]` (the same needs, about a minute; `NETEM` puts a `tc netem` path on
`lo` inside a network namespace of its own): a scene of the host's starts during a hand-over (`RECVX_COOP_SCENE`). Both are
in 0/6, the host runs the zombies; at SCENE (1330) its game stops them, hands them to the joiner (leaving) and its event
takes zombie SLOT (0) back while the joiner's take of it is pending. It fails unless the joiner drops that take (or gives
the zombie back, had it taken it first) and both list the same enemies afterwards. Main before: the joiner took it at its
frame anyway and both games ran it to the end of the room load. Hits kept for a hand-over that does not happen (this one,
or one refused as stale) go on to the runner.

`pc/tools/coop_pose_check.sh OUT [PORT] [SCENE]` (the same needs, about a minute): an enemy the room script holds in its
event pose changes hands. In 3/5 (RM_3050) enemy record 0 is a zombie the room's entry event pauses for good
(`MotionPauseSet`: mode0 5, on the room's motion set); at SCENE (900) the host's game stops its enemies (`RECVX_COOP_SCENE`)
and hands them to the joiner, that one without its state. It fails unless the joiner keeps it in mode 5. Main before: the
joiner put it back to standing and ran the zombie AI on the room's motion set, whose walk motions (40, 41) are empty: with a
walk type of 2 or 4 the next `bhEne01_MV00` divided by their frame count (integer division by zero), in that game and, once
it was gone, in the partner's (issue 5, 0.8.3). Its case `dead`: the host dies there and stays at its game over screen; the zombies its scripts
act on must go to the joiner's game and stay, also when the joiner dies too (before: thousands of hand-overs a minute, there and back, and they hardly moved). Its case `retry`: the host dies there and continues; no enemy may wait 10 s for a snapshot.

`pc/tools/coop_passage_check.sh OUT [PORT] [host|guest]` (the same needs, about two minutes): in the palace's passage
to the residence (1/10) the watcher (default the host) examines the trigger at the foot of the stairs, whose scene
(Alfred's laugh) takes it to 2/0, while the other stands halfway up the passage; then the other walks to the foot of
the stairs and presses the action button. It fails unless the other gets the flags only, its trigger becomes the
door by the entry script, and it goes through to 2/0 too.
