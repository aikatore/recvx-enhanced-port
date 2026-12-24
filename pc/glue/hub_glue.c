/* The co-op hub's game mode (docs/HUB.md section 5; the API in pc/src/host/hub.h): entering the hub (a new game started
 * by the title into the hub's room RM_1900, hub_room.h), the sandbox (5.2, 5.2a, 5.2b: every rule a guard where its tool
 * or path acts, all under pc_hub_on(), so the game outside the hub runs exactly as before), our pose and look for the
 * hub (hub_client.h) at the frame hand-off, and leaving (the title, or a game started from the hub, after which the
 * player comes back: hub_return, D6). The ghosts are pc/glue/hub_ghost.c's.
 *
 * The hub's game is a throwaway: a new game's state (no save opened), an empty bag, Claire, Normal; nothing is written
 * to the save folder (no typewriter, save screen or save prompt can open, 5.2a); the next game replaces the whole
 * SYS_WORK (the title's new game or a save's load), so nothing of the hub reaches it. */
#include "coop_int.h"
#include "../src/host/hub.h"
#include "../src/host/hub_room.h"
#include "../src/net/hub_client.h"
#include "../src/net/hub_hall.h"
#include "../src/net/update.h"
#include "../../decomp/include/ps2/veronica/prog/system.h"

int coop_hub_plat(void);                /* coop_glue.c: PoseExt.plat and caps of this build */
int pc_new_menu_on(void);               /* pause_glue.c: the new menu (the hub's screens are its pages) */
int coop_hub_caps(void);
int my_chr(void);                       /* coop_look.c: our look ("Character Model", as played) */
void setup_lobby_type(int on);          /* setup_glue.c: the next lobby's Game Type (1 BioRand) */

static struct {
    int on;                             /* pc_hub_on: from the hub's start at the title until it is left */
    int want;                           /* an entry asked for (--hub, RECVX_HUB, back from a game of the hub's) */
    char host[128];                     /* the hub server ("" the Co-op Server's) */
    int started;                        /* the hub's game reached its room once (from then on the title means: left) */
    int gen;                            /* enemy_room_gen of the hub room's set-up we placed the player in */
    int entered;                        /* ENTER sent for this room set-up */
    int ret;                            /* hub_return: the game in play came from the hub (RETURN TO LOBBY, back after it) */
    int pending;                        /* hub_leave_for's action for the title (-1 none) */
    int quit_lobby;                     /* the pause menu's last pick: RETURN TO LOBBY */
    int go;                             /* the title starts a game at once: 1 the hub's, 2 a game from the hub (hub_title_go) */
    int out;                            /* frames outside the hall's boxes */
    int switching;                      /* a hall switch asked (HALLS): its INSTANCE puts us on a spawn point there */
    int leave_later;                    /* hub_leave_later's action (-1 none): done at the hand-off once OPTION has closed */
    int back;                           /* M4: a game or lobby from the hub ended: the title enters the hub again once co-op is off */
    char why[TR_TEXT_MAX];              /* ... and the note it shows there (a failed join's reason) */
    int game;                           /* M6: our game opened in the hub (CREATE GAME, hub_game): we stay in the hub, Listing
                                           Public lists it (no room yet), Private takes our invites; an accepted request or
                                           invite opens its lobby. It ends with CANCEL GAME, leaving the hub any other way,
                                           or once its lobby hosts with a room code (the lobby's own listing goes on) */
    HubModel model;                     /* the look we announced */
    uint16_t seq;                       /* our pose counter */
    int posed;                          /* lx, ly, lz: our last pose's place (a jump from it: own_pose) */
    float lx, ly, lz;
} hub = { .pending = -1, .leave_later = -1 };

int pc_hub_on(void) { return __atomic_load_n(&hub.on, __ATOMIC_RELAXED); }

int hub_test(void)
{
    static int t = -1;
    if (t < 0) {
        t = getenv("RECVX_HUB_TEST") && getenv("RECVX_HUB_TEST")[0] == '1';
        if (t) net_peers_track(1);   /* (the addresses we exchange datagrams with: test_peers) */
    }
    return t;
}

void hub_request(const char* host)
{
    snprintf(hub.host, sizeof(hub.host), "%s", host ? host : "");
    hub.want = 1;
}

/* the hub server: the one asked for, else the Co-op Server's host on the hub's port (HUB.md 2.2: the same domains) */
static void hub_host(char* out, int n)
{
    if (hub.host[0]) { snprintf(out, (size_t)n, "%s", hub.host); return; }
    snprintf(out, (size_t)n, "%s", g_coop.server);
    out[strcspn(out, ":")] = 0;   /* (the game server's port is not the hub's) */
}

int hub_enter(void)
{
    char host[128];
    hub_host(host, sizeof(host));
    if (!host[0]) { host_log("hub: no hub server (no Co-op Server chosen)\n"); return -1; }
    if (g_coop.state != COOP_OFF) { host_log("hub: not while a co-op session runs\n"); return -1; }
    if (hub_room_set(1)) { host_log("hub: the hub's room cannot be made: %s\n", hub_room_error()); return -1; }
    hubc_self(g_coop.name, coop_hub_plat(), coop_hub_caps(), update_installed() + 1);   /* ("v0.8.4" -> "0.8.4") */
    if (hubc_state() == HUBC_OFF || hubc_state() == HUBC_FAILED) {
        if (hubc_connect(host, HUB_DEFAULT_PORT)) { host_log("hub: cannot connect to %s\n", host); hub_room_set(0); return -1; }
    }
    host_log("hub: entering (server %s)\n", host);
    hub.started = hub.entered = 0;
    hub.gen = -1;
    hub.posed = 0;
    memset(&hub.model, 0, sizeof(hub.model));
    __atomic_store_n(&hub.on, 1, __ATOMIC_RELAXED);
    return 0;
}

/* the hub's game is over (any way to the title, or a game from it): its room no longer served, the ghosts' models
   freed, presence left; the session itself only when the title is where we go */
static void hub_off(int close)
{
    if (!pc_hub_on()) return;
    hubc_leave();
    if (close) { hubc_close(0); hub.game = 0; }
    hub_ghost_free();
    hub_room_set(0);
    __atomic_store_n(&hub.on, 0, __ATOMIC_RELAXED);
    hub.started = hub.entered = 0;
    host_log("hub: left (%s)\n", close ? "the session ended" : "the session stays");
}

void hub_leave_for(int action)
{
    if (!pc_hub_on()) return;
    host_log("hub: leaving for %s\n", action == HUB_LEAVE_TITLE ? "the title" : action == HUB_LEAVE_HOST ? "a game we host" :
             action == HUB_LEAVE_JOIN ? "a game we join" : "a new game (test)");
    hub.ret = action != HUB_LEAVE_TITLE;
    hub.pending = action == HUB_LEAVE_TITLE ? -1 : action;
    if (action != HUB_LEAVE_HOST && hub.game) { hub.game = 0; host_log("hub: our game in the hub ends (we leave)\n"); }   /* (its
                                                    listing goes at the next hand-off: host_frame) */
    hub.want = 0;
    hub_off(action == HUB_LEAVE_TITLE || action == HUB_LEAVE_GAME);
    if (sys && !(sys->tk_flg & 0x8)) {   /* (as PAUSE > RETURN TO TITLE: system.c bhSysCallOption) */
        RequestAllStopSoundEx(1, 1, 0);
        bhReturnTitle();
    }
}

/* from the hub's screens (inside the OPTION task, where the title cannot be returned to: bhReturnTitle there broke
   the pause's drawing): leave at the next hand-off in play, after OPTION closed */
void hub_leave_later(int action) { hub.leave_later = action; }

int hub_pending(void)
{
    int p = hub.pending;
    if (p == HUB_LEAVE_HOST || p == HUB_LEAVE_JOIN) hub.pending = -1;
    return p == HUB_LEAVE_HOST || p == HUB_LEAVE_JOIN ? p : -1;
}

int hub_return_shown(void) { return hub.ret && !pc_hub_on(); }
void hub_quit_pick(int lobby) { hub.quit_lobby = lobby; }
int hub_quit_lobby(void) { return hub.quit_lobby; }
void hub_quit_done(void)
{
    if (pc_hub_on()) return;   /* (the hub's own RETURN TO TITLE: left at the title, hub_title) */
    if (!hub.quit_lobby) hub.ret = 0;   /* RETURN TO TITLE: no way back into the hub (HUB.md 5.1) */
    else host_log("hub: RETURN TO LOBBY\n");
    hub.quit_lobby = 0;
}

/* lobby_glue.c pc_title_menu_init: each time the title screen is set up (the boot, every return to it) */
void hub_title(void)
{
    static int env;
    hub_test();   /* (a test: from the first title on) */
    if (!env) {   /* RECVX_HUB=host[:port]: as --hub (a test aid; docs/ARCHITECTURE.md) */
        env = 1;
        if (getenv("RECVX_HUB")) hub_request(getenv("RECVX_HUB"));
    }
    hub.go = 0;
    if (pc_hub_on() && hub.started) {   /* back at the title from the hub's game (PAUSE > RETURN TO TITLE) */
        hub_off(1);
        hub.ret = 0;
    }
    if (pc_hub_on()) { hub.go = 1; return; }   /* (its start did not get through: once more) */
    if (hub.pending == HUB_LEAVE_GAME) {   /* (test aid) a plain new game, as the hub's lobby will start one (M4) */
        hub.pending = -1;
        host_log("hub: a new game from the hub\n");
        hub.go = 2;
        return;
    }
    if (hub.pending >= 0) return;   /* the host's lobby or the join: the lobby flow takes it (hub_pending, lobby_glue.c) */
    if (hub.ret) {   /* (entered at hub_title_go once the co-op session of that game is off: RETURN TO LOBBY ends it) */
        hub.ret = 0;
        hub.back = 1;
        host_log("hub: the game from the hub ended: back into the hub\n");
        return;
    }
    if (!hub.want) return;
    hub.want = 0;
    if (!hub_enter()) hub.go = 1;
}

/* host.c pc_skip_intro_press_start: the title's PRESS START passed at once while a start waits (no attract demo);
   lobby_glue.c pc_title_mouse: the menu is up, the game starts (1 the hub's, 2 a game from the hub), taken once */
int hub_title_waiting(void) { return hub.go != 0 || hub.back || hub.pending == HUB_LEAVE_HOST || hub.pending == HUB_LEAVE_JOIN; }
/* (the host's lobby and the join wait too: without them the title stopped at PRESS START after CREATE GAME, the hub's
   session closed there after 3 s with nothing to broker, and an idle title ran its attract demo) */
int hub_title_go(void)
{
    int g;
    if (hub.back && g_coop.state == COOP_OFF && !g_coop.request) {   /* back into the hub (D6): the session of the game is off */
        hub.back = 0;
        if (!hub_enter()) hub.go = 1;   /* (the reason, if any, waits in hub.why until we stand in the hub: hub_frame) */
        else { host_log("hub: cannot go back into the hub\n"); hub.why[0] = 0; }
    }
    g = hub.go;
    hub.go = 0;
    return g;
}

/* coop_glue.c pc_quick_start (system.c bhSysCallMonitor, a new game after AllItemInit, before the player and the first
   room are read): the hub's room, Claire in her first costume, the bag empty (AllItemInit: nothing given; the room's
   entry script gives nothing either) */
int hub_new_game(void)
{
    if (!pc_hub_on()) return 0;
    sys->stg_no = HUB_ROOM_STAGE;
    sys->rom_no = HUB_ROOM_NO;
    sys->rcase = 0;
    sys->pos_no = 0;
    sys->ply_id = 0;
    sys->costume = 0;
    memset(sys->itm, 0, sizeof(sys->itm));
    host_log("hub: the hub's game starts (room %d/%d)\n", sys->stg_no, sys->rom_no);
    return 1;
}

/* ---------------------------------------------------------------- in the hub */
/* the hall's walkable area (hub_hall.h), y up from the ground floor, plus margin */
static int in_hall(float x, float y, float z, float margin)
{
    for (int i = 0; i < HUB_HALL_NBOX; i++) {
        const HubBox* b = &hub_hall_boxes[i];
        if (x >= b->x0 - margin && x <= b->x1 + margin && z >= b->z0 - margin && z <= b->z1 + margin && y >= b->y0 - margin && y <= b->y1 + margin)
            return 1;
    }
    return 0;
}

static void put_on_spawn(void)
{
    const HubSpawn* s = &hub_hall_spawns[(unsigned)net_ms() % HUB_HALL_NSPAWN];
    EXP_WORK* e = (EXP_WORK*)plp->exp0;
    float dy = s->y - plp->py;   /* (y up; the spawn points are on the ground floor: from the gallery down with its height) */
    cheat_put_player(s->x, s->z, s->ay);
    plp->py += dy; plp->pyb += dy;
    if (e) { e->fpy += dy; e->bpy += dy; e->bpyb += dy; e->spy += dy; e->ply += dy; }
    bhSetFloorNum(plp);
    hub.out = 0;
    host_log("hub: placed on the spawn point at %d %d facing %d\n", s->x, s->z, s->ay);
}

/* our look as the hub carries it (HubModel, HUB.md 3.6): Claire, a player file, a catalogue entry or an import (its key) */
static void own_model(HubModel* m)
{
    int chr = my_chr();
    memset(m, 0, sizeof(*m));
    if (chr == COOP_CHR_DC) { m->kind = 1; m->num = 6; }
    else if (chr >= 2 && chr <= 5) { m->kind = 1; m->num = (uint16_t)chr; }   /* (1: Claire's own file, the default) */
    else if (chr == COOP_CHR_CINE || (chr >= COOP_CHR_ACTOR && chr <= COOP_CHR_MAX) || (chr >= COOP_CHR_IMPORT && chr < COOP_CHR_DC)) {
        int e = chr == COOP_CHR_CINE ? 0 : chr >= COOP_CHR_IMPORT ? ACTOR_MODELS + chr - COOP_CHR_IMPORT : chr - COOP_CHR_ACTOR;
        m->kind = e >= ACTOR_MODELS ? 3 : 2;
        m->num = (uint16_t)(e < ACTOR_MODELS ? e : 0);
        cast_entry_key(e, m->key, sizeof(m->key));
        if (!hub_model_ok(m)) memset(m, 0, sizeof(*m));   /* (a key the wire cannot carry: Claire) */
    }
}

/* our look: announced when it changes (the Character Model setting: the locker's confirm, PAUSE > SETTINGS' look rows), at
   most once in LOOK_MS: a change inside it waits, and whatever the look is when it ends goes out (the last one wins; every
   MODEL makes the hub send our roster entry to the whole hall, and every viewer may load a model for it). hub.model is the
   look the hub has (ENTER carries it) */
#define LOOK_MS 3000u
static void own_look(void)
{
    static uint64_t sent;
    uint64_t now = net_ms();
    HubModel m;
    own_model(&m);
    if (!memcmp(&m, &hub.model, sizeof(m)) || (sent && now - sent < LOOK_MS)) return;
    sent = now;
    hub.model = m;
    hubc_model(&m);
    host_log("hub: our look: kind %d num %d %s\n", m.kind, m.num, m.key);
}

static void own_pose(void)
{
    HubPose p;
    float x = plp->px, y = plp->py, z = plp->pz;
    memset(&p, 0, sizeof(p));
    p.x = (int16_t)lroundf(x * 16); p.y = (int16_t)lroundf(y * 16); p.z = (int16_t)lroundf(z * 16);
    p.ay = (uint16_t)(plp->ay & 0xFFFF);
    if (plp->mnwP == plp->mnwPb && plp->mtn_no < HUB_MOTION_MAX) {   /* (a room's or an enemy's motion set: the ghost stands) */
        p.motion = (uint16_t)plp->mtn_no;
        p.frame = (uint16_t)(((unsigned)actor_frame(plp) >> 12) & 0xFFFF);   /* (16.16 -> frames x 16) */
    }
    p.flags = (uint8_t)((plp->spd != 0 && (sys->sp_flg & 0x2) ? HUB_PF_MOVING : 0) | (sys->st_flg & 0x10000008 ? HUB_PF_MENU : 0));   /* (0x10000000: OPTION, the hub's screens) */
    p.seq = hub.seq++;
    /* a jump (back on a spawn point from out of the hall; a test aid's warp): the hub's speed check would refuse every pose
       from here on and end the session (50 bad poses a minute, HUB.md 3.11). ENTER into our own hall again: the hub
       starts over there and takes the next pose at a spawn point, where put_on_spawn puts us */
    if (hub.posed && (x - hub.lx) * (x - hub.lx) + (y - hub.ly) * (y - hub.ly) + (z - hub.lz) * (z - hub.lz) > 30 * 30) {
        host_log("hub: a jump of our pose: entering the hall again\n");
        hubc_enter(hubc_hall() ? hubc_hall() : HUB_HALL_AUTO, &hub.model);
    }
    hub.lx = x; hub.ly = y; hub.lz = z;
    hub.posed = 1;
    hubc_pose(&p);
}

/* M3: a screen asked for (hub_menu_request, hub_pad); the action button facing a ghost */
static struct { int page, age; uint8_t id[16]; } want_menu;
static int prompt_due;                  /* a proposal came whose prompt has not opened yet (hub_menu_take): asked again in play */
#define PROMPT_BURST 3                  /* the pause opens by itself for this many proposals in a row, then ... */
#define PROMPT_GAP_MS 180000            /* ... for one more this often: whoever sends requests one after another (a new ID
                                           each time gets past mute and the hub's cooldown) cannot interrupt play again and
                                           again; the rest wait as the note and under INVITES */
static float prompt_tok = PROMPT_BURST;
static uint32_t prompt_ms;              /* (prompt_tok as of then) */
static struct { int frames; uint8_t id[16]; } faced;   /* the action button facing a ghost: its menu unless a prop takes the press */

/* ---------------------------------------------------------------- M3: proposals, notes (HUB.md 5.8) */
static HubAsk asks[HUB_ASKS];           /* incoming, oldest first */
static int n_asks;
static struct { int state; uint32_t cid, pid; int kind; uint8_t id[16]; char name[16]; } out;   /* ours (HUB_OUT_*) */
static char note[TR_TEXT_MAX];          /* hub_note */
static int note_age = 1000, listing;

const char* hub_who(const char* name, const uint8_t id[16], char* o, int n)
{
    char sfx[5];
    hub_id_suffix(id, sfx);
    snprintf(o, (size_t)n, "%s#%s", name && name[0] ? name : tr("Player"), sfx);
    return o;
}
const char* hub_who_long(const char* name, const uint8_t id[16], char* o, int n)
{
    char w[40];
    snprintf(o, (size_t)n, "%s [%02X%02X-%02X%02X]", hub_who(name, id, w, sizeof(w)), id[3], id[4], id[5], id[6]);   /* (after the suffix's bytes) */
    return o;
}
void hub_note_set(const char* t) { tr_snprintf(note, sizeof(note), "%s", t); note_age = 0; host_log("hub: note: %s\n", t); }
const char* hub_note(int* age) { if (age) *age = note_age; return note; }
int hub_listing(int set) { if (set >= 0) listing = set != 0; return listing; }
int hub_asks(const HubAsk** a) { *a = asks; return n_asks; }
int hub_out(char* who, int n) { if (who && n) hub_who(out.name, out.id, who, n); return out.state; }

static void ask_drop(int i) { memmove(&asks[i], &asks[i + 1], (size_t)(n_asks - i - 1) * sizeof(asks[0])); n_asks--; }
static int ask_find(uint32_t pid) { for (int i = 0; i < n_asks; i++) if (asks[i].pid == pid) return i; return -1; }

/* M4: the proposals we host (a join request to our listed game we accepted, our invite accepted): the room code each
   was handed (HUB.md 3.8 step 4; "" not yet: no room code yet), sent again whenever our room code changes (a re-handoff:
   the co-op server lost the room and opened a new one) until the hub's handoff_timeout after the last one or its CLOSED.
   Each is bound to the co-op session it was accepted for (the one we host then, or the lobby that opens for it): once
   that session ends (the lobby closed, the game over) the entry goes (gives_frame), so a later game's room code and
   password are never sealed to a guest accepted for an earlier one */
#define HUB_GIVES 4
static struct { uint32_t pid, t; int hosted; char code[9]; } gives[HUB_GIVES];
static void give_add(uint32_t pid)
{
    int k = 0;
    for (int i = 0; i < HUB_GIVES; i++) {
        if (!gives[i].pid || gives[i].pid == pid) { k = i; break; }
        if (gives[i].t < gives[k].t) k = i;   /* (all taken: the oldest goes) */
    }
    memset(&gives[k], 0, sizeof(gives[k]));
    gives[k].pid = pid;
    gives[k].t = net_ms();
}
static void give_drop(uint32_t pid) { for (int i = 0; i < HUB_GIVES; i++) if (gives[i].pid == pid) memset(&gives[i], 0, sizeof(gives[i])); }
static int gives_n(void) { int n = 0; for (int i = 0; i < HUB_GIVES; i++) n += gives[i].pid != 0; return n; }
/* M4: the guest's side: the newest room handed to our accepted join or invite, for the lobby (hub_join_take; wiped there) */
static struct { int have, from_hub; uint32_t pid; char code[9], pw[HUB_PW_LEN]; } got;
static uint32_t got_at;                /* it arrived in the hub (net_ms): we leave for the join (after RECVX_HUB_HOLD in a test) */
static int pub_on, pub_refused;         /* our game is published (hubc_publish); the hub refused it (not again until it changes) */
static void test_peers(const char* when);

void hub_ask_answer(uint32_t pid, int how)
{
    int i = ask_find(pid);
    char who[40];
    if (i < 0) return;
    hubc_reply(pid, how == HUB_ANS_ACCEPT);
    hub_who(asks[i].name, asks[i].id, who, sizeof(who));
    host_log("hub: %s %s's %s\n", how == HUB_ANS_ACCEPT ? "accepted" : how == HUB_ANS_MUTE ? "declined and muted" : "declined", who,
             asks[i].kind == HUB_K_JOIN ? "join request" : "invite");
    if (how == HUB_ANS_MUTE) hub_set_mark(asks[i].id, HUB_MARK_MUTE, 1);
    if (how == HUB_ANS_ACCEPT && asks[i].kind == HUB_K_INVITE) {   /* we join the inviter's game: its room comes as HUBE_HANDOFF */
        char t[TR_TEXT_MAX];
        if (out.state == HUB_OUT_WAIT) hubc_cancel();   /* (ours, if any, goes: one game at a time) */
        memset(&out, 0, sizeof(out));
        out.state = HUB_OUT_HANDOFF; out.pid = pid; out.kind = HUB_K_INVITE;
        memcpy(out.id, asks[i].id, 16); memcpy(out.name, asks[i].name, sizeof(out.name));
        tr_snprintf(t, sizeof(t), tr("Waiting for %s's game..."), who);
        hub_note_set(t);
        if (hub.game) { hub.game = 0; host_log("hub: our game in the hub ends (we join another)\n"); }
    }
    if (how == HUB_ANS_ACCEPT && asks[i].kind == HUB_K_JOIN) {   /* a join request to our listed game: our room goes to the
                                                    guest at the next hand-off once we host (lobby or game already) */
        give_add(pid);
        if (pc_hub_on()) {   /* (M6) our game listed from the hub: its lobby opens now, with the setup chosen there (5.7) */
            host_log("hub: a request accepted: to our lobby\n");
            hub_leave_later(HUB_LEAVE_HOST);
        }
    }
    if (how == HUB_ANS_ACCEPT) test_peers("accepted");
    ask_drop(i);
}

static int propose_ok(void)
{
    if (out.state) { hub_note_set(tr("Cancel your other request first.")); return 0; }
    if (hubc_restricted()) { hub_note_set(tr("You cannot do this on this hub.")); return 0; }
    return 1;
}
static void out_set(int cid, int kind, const uint8_t id[16], const char* name)
{
    char who[40], t[TR_TEXT_MAX];
    memset(&out, 0, sizeof(out));
    out.state = HUB_OUT_WAIT; out.cid = (uint32_t)cid; out.kind = kind;
    memcpy(out.id, id, 16); snprintf(out.name, sizeof(out.name), "%s", name);
    tr_snprintf(t, sizeof(t), tr("Waiting for %s..."), hub_who(name, id, who, sizeof(who)));
    hub_note_set(t);
}

int hub_ask_join(uint32_t game_id, const uint8_t host[16], const char* name)
{
    int cid;
    if (!propose_ok()) return 0;
    if (!(cid = hubc_propose_join(game_id))) { hub_note_set(tr("That game is gone.")); return 0; }
    out_set(cid, HUB_K_JOIN, host, name);
    host_log("hub: asked to join game %u\n", game_id);
    return 1;
}

int hub_invite_player(const uint8_t id[16], const char* name)
{
    int cid;
    if (!propose_ok()) return 0;
    if (!(cid = hubc_invite(id))) { hub_note_set(tr("That player is gone.")); return 0; }
    out_set(cid, HUB_K_INVITE, id, name);
    host_log("hub: invited a player\n");
    return 1;
}

void hub_out_cancel(void)
{
    if (!out.state) return;
    /* ours, also accepted (the hub closes it for both: CLOSED CANCELLED); an invite we accepted is the inviter's: forgotten
       here, it ends with the hub's handoff_timeout */
    if (out.state == HUB_OUT_WAIT || out.state == HUB_OUT_HOST || out.kind == HUB_K_JOIN) hubc_cancel();
    give_drop(out.pid);
    memset(&out, 0, sizeof(out));
    memset(&got, 0, sizeof(got));
    hub_note_set(tr("Request cancelled."));
}

static const char* answer_text(int a)
{
    switch (a) {
    case HUB_A_BUSY: return "%s is busy. Try again later.";
    case HUB_A_TIMEOUT: return "%s did not answer.";
    case HUB_A_CANCELLED: return "%s cancelled.";
    case HUB_A_GONE: return "%s left the hub.";
    case HUB_A_FULL: return "%s's game is full.";
    case HUB_A_INCOMPATIBLE: return "%s plays another game version.";
    case HUB_A_RESTRICTED: return "You cannot do this on this hub.";
    case HUB_A_SERVER: return "The hub restarted.";
    }
    return "%s declined.";
}

/* the error codes of HUB.md 3.10 as the game shows them */
const char* hub_error_text(int code, uint32_t d, char* o, int n)
{
    const char* s = "No reply from the hub server.";
    switch (code) {
    case HUB_E_VERSION: tr_snprintf(o, (size_t)n, tr("The hub speaks version %d; this game %d. Update the game."), hubc_hub_version(), HUB_VERSION); return o;
    case HUB_E_BANNED: tr_snprintf(o, (size_t)n, tr("You are banned from this hub (%d h left)."), (int)((d + 3599) / 3600)); return o;
    case HUB_E_FULL: s = "The hub is full. Try again later."; break;
    case HUB_E_RATE: s = "Too many requests. Wait a moment."; break;
    case HUB_E_NAME: s = "Choose another player name."; break;
    case HUB_E_NO_GAME: s = "That game is gone."; break;
    case HUB_E_RESTRICTED: s = "You cannot do this on this hub."; break;
    case HUB_E_TOO_MANY: s = "Too many games from your address."; break;
    case HUB_E_HALL: s = "The hub expects another hall version. Update the game."; break;
    case HUB_E_HALL_FULL: s = "This hall is full."; break;
    case HUB_E_HALLS_FULL: s = "No new hall can open now."; break;
    case HUBC_E_RESOLVE: s = "The hub server's name does not resolve."; break;
    case HUBC_E_KEY: case HUBC_E_BAD_HUB:
        s = code == HUBC_E_KEY && d ? "The hub server's key has changed. To trust it, delete its line in recvx.ini (see recvx.log)."   /* (a Custom hub) */
                                    : "This is not the hub server it claims to be.";
        break;
    case HUBC_E_BYE: s = "The hub server ended the connection."; break;
    }
    tr_snprintf(o, (size_t)n, "%s", tr(s));
    return o;
}

/* what the hub told us: proposals queued for their prompt, answers and refusals as notes; a handoff's password wiped */
static void events(void)
{
    HubEvent e;
    char who[40], t[TR_TEXT_MAX];
    while (hubc_event(&e)) {
        switch (e.type) {
        case HUBE_INSTANCE:
            host_log("hub: in hall %d\n", e.hall);
            tr_snprintf(t, sizeof(t), tr("Hall %d"), e.hall);
            hub_note_set(t);
            if (hub.switching && pc_hub_on() && hub.started && hub.gen == enemy_room_gen && plp) {   /* a switch: the new hall's
                                                    speed check starts at a spawn point (HUB.md 2.4), so we stand on one */
                put_on_spawn();
                hub.posed = 0;
            }
            hub.switching = 0;
            hubc_halls_req();   /* (HALLS shows the new counts at once; at most once a second) */
            break;
        case HUBE_FAIL:
            host_log("hub: refused: code %d detail %u\n", e.code, e.detail);
            if (e.code == HUB_E_RATE && e.detail > 0 && e.detail < 600 && !(out.state && e.detail == out.cid))
                tr_snprintf(t, sizeof(t), tr("You can change halls again in %d s."), (int)e.detail);
            else hub_error_text(e.code, e.detail, t, sizeof(t));
            hub_note_set(t);
            if (out.state == HUB_OUT_WAIT && e.detail == out.cid) memset(&out, 0, sizeof(out));   /* (our proposal refused) */
            if (e.code == HUB_E_HALL_FULL || e.code == HUB_E_HALLS_FULL || e.code == HUB_E_RATE) hub.switching = 0;
            break;
        case HUBE_RECONNECTED:   /* (proposals end with a hub restart: R_SERVER) */
            host_log("hub: reconnected\n");
            n_asks = 0;
            memset(&out, 0, sizeof(out));
            memset(gives, 0, sizeof(gives));
            break;
        case HUBE_PROPOSAL:
            hub_who(e.name, e.id, who, sizeof(who));
            if (n_asks == HUB_ASKS) { host_log("hub: a proposal from %s: declined (%d waiting)\n", who, n_asks); hubc_reply(e.pid, 0); break; }
            if (!pc_hub_on() && e.kind == HUB_K_INVITE) {   /* (outside the hub we host a game already: no invites into another one) */
                host_log("hub: an invite from %s while we host: declined\n", who);
                hubc_reply(e.pid, 0);
                break;
            }
            memset(&asks[n_asks], 0, sizeof(asks[0]));
            asks[n_asks].pid = e.pid; asks[n_asks].kind = e.kind; asks[n_asks].plat = e.plat; asks[n_asks].has_setup = e.has_setup;
            memcpy(asks[n_asks].id, e.id, 16);
            snprintf(asks[n_asks].name, sizeof(asks[0].name), "%s", e.name);
            asks[n_asks].setup = e.setup;
            asks[n_asks].until = net_ms() + 60000;   /* (the hub's proposal_timeout default; its CLOSED TIMEOUT ends it anyway) */
            n_asks++;
            host_log("hub: %s from %s%s\n", e.kind == HUB_K_JOIN ? "a join request" : "an invite", who, e.has_setup ? " (with its game's setup)" : "");
            tr_snprintf(t, sizeof(t), tr(e.kind == HUB_K_JOIN ? "%s asks to join your game." : "%s invites you to a game."), who);
            hub_note_set(t);   /* (outside the hub: the toast in a game with PAUSE > CO-OP > REQUESTS, hub_menu.c hub_prompt_draw;
                                   the host's lobby shows its row above START GAME, lobby_glue.c) */
            if (pc_hub_on()) {   /* (the prompt: the pause opens on it) */
                prompt_tok += (float)(uint32_t)(net_ms() - prompt_ms) / PROMPT_GAP_MS;
                prompt_ms = net_ms();
                if (prompt_tok > PROMPT_BURST) prompt_tok = PROMPT_BURST;
                if (prompt_tok >= 1) { prompt_tok -= 1; hub_menu_request(HM_INVITES, NULL); prompt_due = 1; }
                else host_log("hub: its prompt does not open by itself (%d did, one more every %d s)\n", PROMPT_BURST, PROMPT_GAP_MS / 1000);
            }
            test_peers("asked");
            break;
        case HUBE_RESULT:
            if (!out.state || e.cid != out.cid) break;
            out.pid = e.pid;
            hub_who(out.name, out.id, who, sizeof(who));
            if (e.answer == HUB_A_ACCEPT) {
                out.state = out.kind == HUB_K_JOIN ? HUB_OUT_HANDOFF : HUB_OUT_HOST;
                host_log("hub: our %s was accepted\n", out.kind == HUB_K_JOIN ? "join request" : "invite");
                tr_snprintf(t, sizeof(t), tr(out.kind == HUB_K_JOIN ? "Waiting for %s's game..." : "%s accepted your invite."), who);
                hub_note_set(t);
                test_peers("accepted");
                if (out.kind == HUB_K_INVITE) {   /* we host (HUB.md 3.8 "Flow, invite"): our room goes to the guest once it exists */
                    give_add(out.pid);
                    if (pc_hub_on()) {   /* to the title's lobby as its host: Private, or as our game in the hub is (5.7) */
                        if (!hub.game) hub_listing(0);
                        hub_leave_later(HUB_LEAVE_HOST);
                    }
                }
            } else {
                host_log("hub: our proposal: answer %d\n", e.answer);
                tr_snprintf(t, sizeof(t), tr(answer_text(e.answer)), who);
                hub_note_set(t);
                memset(&out, 0, sizeof(out));
            }
            break;
        case HUBE_CLOSED: {
            int i = ask_find(e.pid);
            if (i >= 0) { host_log("hub: a proposal to us closed: %d\n", e.answer); ask_drop(i); }   /* (cancelled, the proposer left, TIMEOUT) */
            for (i = 0; i < HUB_GIVES; i++)
                if (gives[i].pid && gives[i].pid == e.pid) { host_log("hub: a proposal we host closed: %d\n", e.answer); give_drop(e.pid); }
            if (out.state && e.pid == out.pid) {   /* (ACCEPT: done, the guest joined or the handoff time is over) */
                host_log("hub: our proposal closed: %d\n", e.answer);
                if (e.answer != HUB_A_ACCEPT) {
                    hub_who(out.name, out.id, who, sizeof(who));
                    tr_snprintf(t, sizeof(t), tr(answer_text(e.answer)), who);
                    hub_note_set(t);
                }
                memset(&out, 0, sizeof(out));
            }
            break;
        }
        case HUBE_HANDOFF:   /* the host's room for our accepted join or invite, checked by the client (HUB.md 3.8) */
            if (out.state != HUB_OUT_HANDOFF || e.pid != out.pid) break;
            host_log("hub: the host's room arrived%s\n", got.pid == e.pid ? " again (a new room code)" : "");
            if (hub_test()) { printf("test: hub room handed %.8s\n", e.room); fflush(stdout); }
            got.have = got.from_hub = 1;
            got.pid = e.pid;
            memcpy(got.code, e.room, 9);
            memcpy(got.pw, e.password, sizeof(got.pw));
            if (pc_hub_on()) {   /* we leave for the title's JOIN with it (5.7): the lobby takes it (hub_join_take) */
                hub_note_set(tr("The host's game is ready."));
                got_at = net_ms();
            }   /* (else we are on the way or joining: the lobby takes the newer one and joins with it) */
            break;
        case HUBE_BAD_HANDOFF: hub_note_set(tr("The host's game sent no usable join information.")); memset(&out, 0, sizeof(out)); break;
        case HUBE_PUBLISHED:
            if (e.code) { hub_error_text(e.code, e.detail, t, sizeof(t)); hub_note_set(t); pub_on = 0; pub_refused = 1; }
            host_log("hub: our game %s (code %d)\n", e.code ? "is not listed" : "is listed", e.code);
            break;
        default: host_log("hub: event %d\n", e.type); break;
        }
        memset(&e, 0, sizeof(e));   /* (a handoff's password: not kept) */
        __asm__ __volatile__("" ::: "memory");
    }
    for (int i = n_asks - 1; i >= 0; i--)   /* (a CLOSED that never came: gone 5 s after its time) */
        if (net_ms() > asks[i].until + 5000) ask_drop(i);
    if (note_age < 1000) note_age++;
}

/* ---------------------------------------------------------------- M4: brokering (HUB.md 3.7, 3.8, 5.1, 5.7-5.10)
   At every hand-off, in the hub or not: the socket, the handoffs of the proposals we host, our Public game's listing,
   the session's life outside the hub, the joining side's way to the title. */
void setup_hub(HubSetup* s);            /* setup_glue.c: the lobby's game setup as the hub lists it */

static int hosting(void) { return g_coop.state != COOP_OFF && g_coop.host; }

/* net.c's one socket is shared with co-op: while a co-op session runs, its receive loop reads it and hands the hub's
   datagrams on (coop_glue.c receive -> hubc_input); else the hub client reads it itself, and opens one when co-op's end
   closed it (the hub takes the new port as a NAT rebinding of the session, HUB.md 3.5) */
static void hub_socket(void)
{
    int coop = g_coop.state != COOP_OFF;
    hubc_own_socket(!coop);
    if (!coop && !net_local_port()) net_open(0);
}

/* our game Public, hosted on the co-op server with no password (5.9): listed while the session lives */
static int pub_ok(void) { return hub_listing(-1) && g_coop.conn != COOP_CONN_DIRECT && g_coop.server[0] && !g_coop.password[0]; }
static int pub_want(void) { return hosting() && pub_ok(); }
/* M6: our game in the hub (hub.game) Public: listed before any room exists (a listing carries no room code, HUB.md 3.7;
   the room is made in its lobby after an acceptance, and handed over then). From the hub, on the way through the title,
   and in its lobby until the room code exists, when pub_want takes over (one game per session: the same listing) */
static int hub_game_want(void) { return hub.game && pub_ok() && !(hosting() && g_coop.room[0]); }

/* every frame, the hub connected or not: the entries whose co-op session ended go (gives[]). An invite of ours is
   cancelled at the hub (CLOSED for both); a join request is the guest's: the hub ends it with its handoff_timeout */
static void gives_frame(uint32_t now)
{
    for (int i = 0; i < HUB_GIVES; i++) {
        if (!gives[i].pid) continue;
        if (hosting()) { gives[i].hosted = 1; continue; }
        if ((int32_t)(now - gives[i].t) > 125000) host_log("hub: a proposal we host: no handoff time left\n");   /* (the hub closed it) */
        else if (!gives[i].hosted && !gives[i].code[0]) continue;   /* (accepted in the hub: its lobby is not open yet) */
        else {
            host_log("hub: a proposal we host: its co-op session ended\n");
            if (out.state == HUB_OUT_HOST && out.pid == gives[i].pid) { hubc_cancel(); memset(&out, 0, sizeof(out)); }
        }
        memset(&gives[i], 0, sizeof(gives[i]));
    }
}

static void host_frame(uint32_t now)
{
    int want = (pub_want() && g_coop.room[0]) || hub_game_want();
    if (hub.game && hosting() && g_coop.room[0]) { hub.game = 0; host_log("hub: our game from the hub is hosted now: the lobby lists it\n"); }
    for (int i = 0; i < HUB_GIVES; i++) {   /* the handoffs (3.8 step 4) and the re-handoffs after a new room code */
        if (!gives[i].pid) continue;
        if ((int32_t)(now - gives[i].t) > 125000) {   /* (the hub's handoff_timeout is over: it closed it) */
            host_log("hub: a proposal we host: no handoff time left\n");
            memset(&gives[i], 0, sizeof(gives[i]));
            continue;
        }
        if (!hosting() || !g_coop.room[0] || !strncmp(gives[i].code, g_coop.room, 8)) continue;
        if (hubc_handoff(gives[i].pid, g_coop.room, g_coop.password)) {
            host_log("hub: our room handed to the guest%s\n", gives[i].code[0] ? " again (a new room code)" : "");
            if (hub_test()) { printf("test: hub handed our room %.8s\n", g_coop.room); fflush(stdout); }
            memcpy(gives[i].code, g_coop.room, 8);
            gives[i].t = now;
        }
    }
    if (!want) pub_refused = 0;
    if (want && !pub_refused && hub_ready() > 0) {
        HubPublish g;
        memset(&g, 0, sizeof(g));
        setup_hub(&g.setup);
        g.used = g_coop.state == COOP_CONNECTED || g_coop.state == COOP_LOST ? 2 : 1;   /* (2 of 2: unlisted until a place is free) */
        g.max = 2;
        g.state = in_session_game() && !pc_hub_on() && !hub.game ? 1 : 0;   /* (in lobby / in game: games in progress with a free place
                                                    are listed, D10; a game open in the hub is one waiting to start: "In lobby") */
        if (hubc_publish(&g) && !pub_on) { pub_on = 1; host_log("hub: publishing our game\n"); }
    } else if (!want && pub_on) {
        hubc_unpublish();
        pub_on = 0;
        host_log("hub: our game is no longer listed\n");
    }
}

/* the session outside the hub: opened for a Public game, kept while something needs it, else closed (5.1: during a
   game that is not Public the hub connection is closed) */
static void session_frame(void)
{
    static int idle;
    static uint32_t tried;
    int st = hubc_state(), need;
    if (!pc_hub_on() && out.state == HUB_OUT_HANDOFF && g_coop.state == COOP_CONNECTED && !g_coop.host) {   /* joined: done */
        host_log("hub: in the host's lobby: our proposal is done\n");
        memset(&out, 0, sizeof(out));
        memset(&got, 0, sizeof(got));
    }
    need = pc_hub_on() || hub.go || hub.back || hub.pending >= 0 || pub_want() || hub_game_want() || gives_n() || out.state || got.have;
    if (need && !pc_hub_on() && (pub_want() || hub_game_want()) &&(st == HUBC_OFF || st == HUBC_FAILED) && (!tried || net_ms() - tried > 15000)) {
        char host[128];
        tried = net_ms() | 1;   /* (a hub that does not answer: again every 15 s) */
        hub_host(host, sizeof(host));
        hubc_self(g_coop.name, coop_hub_plat(), coop_hub_caps(), update_installed() + 1);
        if (host[0] && !hubc_connect(host, HUB_DEFAULT_PORT)) host_log("hub: connecting to list our game (server %s)\n", host);
    }
    if (need || st == HUBC_OFF) { idle = 0; return; }
    if (++idle < 90) return;   /* (3 s: the way from the hub to the lobby passes moments without a reason) */
    idle = 0;
    host_log("hub: nothing to broker: the session ends\n");
    hubc_close(0);
    pub_on = 0;
    n_asks = 0;
}

static void test_answer(void);
static void broker(uint32_t now)
{
    static int was_host;
    if (was_host && !hosting() && !hub.game && listing) { listing = 0; host_log("hub: the co-op session ended: Private again\n"); }
    was_host = hosting();   /* (a Public listing is for that one game: the next starts Private, D2, unless chosen again) */
    gives_frame(now);
    if (hubc_state() != HUBC_OFF) host_frame(now);
    session_frame();
    if (got_at && got.have && pc_hub_on() && (int32_t)(now - got_at) >= (hub_test() && getenv("RECVX_HUB_HOLD") ? atoi(getenv("RECVX_HUB_HOLD")) : 0)) {
        got_at = 0;   /* (RECVX_HUB_HOLD=ms, a test aid: the hub holds a handoff that long: a re-handoff can come meanwhile) */
        hub_leave_later(HUB_LEAVE_JOIN);
    }
    if (hub_test()) test_answer();
}

int hub_leaving(void) { return hub.leave_later >= 0; }

/* M6: CREATE GAME in the hub opens our game (1) or CANCEL GAME ends it (0); -1 reads. Opening refuses (0, the note says
   why) what the lobby would refuse: Public without a co-op server (Direct, none), a restricted player */
int hub_game(int set)
{
    if (set < 0) return hub.game;
    if (!set) {
        if (hub.game) { hub.game = 0; hub_note_set(tr("Your game is closed.")); host_log("hub: our game in the hub cancelled\n"); }
        return 0;
    }
    if (!pc_hub_on()) return 0;
    if (hubc_restricted()) { hub_note_set(tr("You cannot do this on this hub.")); return 0; }
    if (hub_listing(-1) && (g_coop.conn == COOP_CONN_DIRECT || !g_coop.server[0])) { hub_note_set(tr("Public games need a co-op server.")); return 0; }
    if (hub_listing(-1) && g_coop.password[0]) g_coop.password[0] = 0;   /* (Public games have no password, 5.9) */
    hub.game = 1;
    pub_refused = 0;
    hub_note_set(tr(hub_listing(-1) ? "Your game is listed. You stay in the hub until you accept a request." :
                                      "Your game is open: invite players. You stay in the hub until one accepts."));
    host_log("hub: our game in the hub opened (%s)\n", hub_listing(-1) ? "Public" : "Private");
    return 1;
}
int hub_game_listed(void) { return hub.game && pub_on; }

int hub_back(const char* why)
{
    if (!hub.ret || pc_hub_on()) return 0;
    hub.ret = 0;
    hub.back = 1;
    snprintf(hub.why, sizeof(hub.why), "%s", why ? why : "");
    host_log("hub: the lobby from the hub ended: back into the hub\n");
    return 1;
}

int hub_join_take(char code[9], char* pw, int npw)
{
    if (!got.have || pc_hub_on()) return 0;
    got.have = 0;
    memcpy(code, got.code, 9);
    snprintf(pw, (size_t)npw, "%s", got.pw);
    memset(got.pw, 0, sizeof(got.pw));
    __asm__ __volatile__("" ::: "memory");   /* (the password: not kept) */
    host_log("hub: joining the host's room from the hub\n");
    return 1;
}

int hub_request_waiting(char* who, int n, uint32_t* pid)
{
    for (int i = 0; i < n_asks; i++)
        if (asks[i].kind == HUB_K_JOIN) { if (who && n) hub_who(asks[i].name, asks[i].id, who, n); if (pid) *pid = asks[i].pid; return 1; }
    return 0;
}

/* test aids (RECVX_HUB_TEST=1): RECVX_HUB_ANSWER="accept|decline|mute|none[:ms]" answers every proposal ms (default
   2000) after it came, outside the hub too (the host's lobby); "test: hub peers WHEN (own port N): ADDR ..." lines list
   every address this game exchanged a datagram with so far (net.c net_peers), when a proposal came and when one was
   accepted: hub_check.sh's proof that no player's address reaches the other before the acceptance (HUB.md 5.2b) */
static void test_answer(void)
{
    static const char* a = (const char*)-1;
    const char* c;
    uint32_t ms;
    if (a == (const char*)-1) a = getenv("RECVX_HUB_ANSWER");
    if (!a || !n_asks || !strncmp(a, "none", 4)) return;
    ms = (c = strchr(a, ':')) ? (uint32_t)atoi(c + 1) : 2000;
    if (net_ms() + 60000 - asks[0].until < ms) return;
    hub_ask_answer(asks[0].pid, !strncmp(a, "accept", 6) ? HUB_ANS_ACCEPT : !strncmp(a, "mute", 4) ? HUB_ANS_MUTE : HUB_ANS_DECLINE);
}
/* RECVX_HUB_MENU=F (test aid, hub_check.sh): the hub's screens close F frames after they opened (hub_menu.c); 0: never */
int hub_test_menu_frames(void)
{
    static int f = -1;
    if (f < 0) f = hub_test() && getenv("RECVX_HUB_MENU") ? atoi(getenv("RECVX_HUB_MENU")) : 0;
    return f;
}
static void test_peers(const char* when)
{
    char b[800];
    if (!hub_test()) return;
    net_peers(b, sizeof(b));
    printf("test: hub peers %s (own port %d): %s\n", when, net_local_port(), b);
    fflush(stdout);
}

/* test aids of the hub (only with RECVX_HUB_TEST=1, docs/ARCHITECTURE.md):
   RECVX_HUB_LEAVE="f:title|game" leaves the hub at hub frame f (game: a plain new game from the title, as if the hub's
   lobby had started it: RETURN TO LOBBY then brings it back);
   RECVX_HUB_TRY="f:what,..." does at hub frame f what a tool or a hit does, to show the sandbox refuses it (hub_check.sh):
   give, spawn, teleport, save, box, load (the F2 window's and its keys' requests), noclip, unlock (its switches), f2, f3
   (the windows opened), hurt (60 points of damage, as an enemy's hit), poison, map, status, typewriter, computer (the
   game's own requests of those screens, as a script or a trigger makes them), dead (health below 0);
   every 30 hub frames (and after each try) a "test: hub state" line */
void overlay_request(int which);
int overlay_windows_open(void);
static int hub_tried;                   /* a try this hub frame: a state line after the rules */
/* RECVX_HUB_DO="f:what,..." (M4, hub_check.sh) does at hub frame f what a player does on the terminal: ask (ASK TO JOIN
   the first listed game of a real player, YES: the list asked for every second until one is there), invite (INVITE the
   first player of the hall that is not a fake), create / createpub (CREATE GAME, Listing Private / Public: we stay in the
   hub, M6), uncreate (CANCEL GAME), lobby / lobbypub (OPEN LOBBY: the lobby at once, as CREATE did before M6), cancel
   (our request), terminal / locker (the HUB TERMINAL or the locker opened, as its button or prop does; RECVX_HUB_MENU=F
   closes either F frames later, hub_menu.c) */
static void test_do(int f)
{
    static const char* d = (const char*)-1;
    static int ask, invite;
    if (d == (const char*)-1) d = getenv("RECVX_HUB_DO");
    while (d && *d && atoi(d) <= f) {
        const char* w = strchr(d, ':');
        char what[16] = "";
        if (w) sscanf(w + 1, "%15[a-z]", what);
        printf("test: hub do %s at hub frame %d\n", what, f);
        fflush(stdout);
        if (!strcmp(what, "ask")) ask = 1;
        else if (!strcmp(what, "invite")) invite = 1;
        else if (!strcmp(what, "create") || !strcmp(what, "createpub")) { hub_listing(what[6] == 'p'); hub_game(1); }
        else if (!strcmp(what, "lobby") || !strcmp(what, "lobbypub")) { hub_listing(what[5] == 'p'); hub_leave_later(HUB_LEAVE_HOST); }
        else if (!strcmp(what, "uncreate")) hub_game(0);
        else if (!strcmp(what, "cancel")) hub_out_cancel();
        else if (!strcmp(what, "terminal")) hub_menu_request(HM_TERMINAL, NULL);
        else if (!strcmp(what, "locker")) hub_menu_request(HM_LOCKER, NULL);
        d = strchr(d, ',') ? strchr(d, ',') + 1 : NULL;
    }
    if (ask) {
        HubGameView g[12];
        int pages, n = hubc_games(g, 12, &pages);
        for (int i = 0; i < n; i++)
            if (strncmp(g[i].name, "Fake ", 5)) { ask = 0; hub_ask_join(g[i].game_id, g[i].host, g[i].name); break; }
        if (ask && f % 30 == 0) hubc_list(0);
    }
    if (invite) {
        HubRosterView r[32];
        uint8_t me[16];
        int n = hubc_roster(r, 32);
        hub_my_id(me);
        for (int i = 0; i < n; i++)
            if (strncmp(r[i].name, "Fake ", 5) && memcmp(r[i].id, me, 16)) { invite = 0; hub_invite_player(r[i].id, r[i].name); break; }
    }
}

/* RECVX_HUB_CYCLE=F (stress: hub_stress in /work, many hub entries and exits in one run): at hub frame F leave for a
   plain new game (as RECVX_HUB_LEAVE=F:game), F frames into it back to the title as its game over does (RETURN TO
   LOBBY), which takes us into the hub again; over and over */
static int cycles;
static int cycle_f(void)
{
    static int v = -1;
    if (v < 0) v = hub_test() && getenv("RECVX_HUB_CYCLE") ? atoi(getenv("RECVX_HUB_CYCLE")) : 0;
    return v;
}

static void test_frame(int f)
{
    static const char *lv = (const char*)-1, *tr = (const char*)-1;
    if (lv == (const char*)-1) lv = getenv("RECVX_HUB_LEAVE"), tr = getenv("RECVX_HUB_TRY");
    while (tr && *tr && atoi(tr) <= f) {
        const char* w = strchr(tr, ':');
        char what[16] = "";
        if (w) sscanf(w + 1, "%15[a-z0-9]", what);
        if (!strcmp(what, "give")) { g_cheat.give_id = 3; g_cheat.give_count = 1; __atomic_or_fetch(&g_cheat.request, CHEAT_GIVE, __ATOMIC_ACQ_REL); }
        else if (!strcmp(what, "spawn")) { g_cheat.spawn_idx = 0; __atomic_or_fetch(&g_cheat.request, CHEAT_SPAWN, __ATOMIC_ACQ_REL); }
        else if (!strcmp(what, "teleport")) { g_cheat.tp_stg = 1; g_cheat.tp_rom = 0; g_cheat.tp_pos = 0; __atomic_or_fetch(&g_cheat.request, CHEAT_TELEPORT, __ATOMIC_ACQ_REL); }
        else if (!strcmp(what, "save")) __atomic_or_fetch(&g_cheat.request, CHEAT_SAVE, __ATOMIC_ACQ_REL);
        else if (!strcmp(what, "box")) __atomic_or_fetch(&g_cheat.request, CHEAT_BOX, __ATOMIC_ACQ_REL);
        else if (!strcmp(what, "load")) __atomic_or_fetch(&g_cheat.request, CHEAT_LOAD, __ATOMIC_ACQ_REL);
        else if (!strcmp(what, "noclip")) g_cheat.noclip = 1;
        else if (!strcmp(what, "unlock")) g_cheat.unlock = 1;
        else if (!strcmp(what, "f2")) overlay_request(2);
        else if (!strcmp(what, "f3")) overlay_request(3);
        else if (!strcmp(what, "hurt")) { plp->hp -= 60; }
        else if (!strcmp(what, "poison")) plp->stflg |= 0x200000;
        else if (!strcmp(what, "dead")) plp->hp = -1;
        else if (!strcmp(what, "map")) sys->cb_flg |= 0x10000;
        else if (!strcmp(what, "status")) sys->cb_flg |= 0x10;
        else if (!strcmp(what, "typewriter")) sys->cb_flg |= 0x200000;
        else if (!strcmp(what, "computer")) sys->cb_flg |= 0x400000;
        printf("test: hub try %s at hub frame %d\n", what, f);
        hub_tried = 1;
        tr = strchr(tr, ',') ? strchr(tr, ',') + 1 : NULL;
    }
    test_do(f);
    if (lv && atoi(lv) <= f) {
        const char* w = strchr(lv, ':');
        lv = NULL;
        printf("test: hub leave at hub frame %d\n", f);
        hub_leave_for(w && !strncmp(w + 1, "game", 4) ? HUB_LEAVE_GAME : HUB_LEAVE_TITLE);
    }
    if (f == cycle_f()) {   /* RECVX_HUB_CYCLE: out of the hub again (hub_frame brings us back) */
        printf("test: hub cycle %d: leaving at hub frame %d\n", ++cycles, f);
        fflush(stdout);
        hub_leave_for(HUB_LEAVE_GAME);
    }
}

static void state_line(int f)
{
    const unsigned int* inv = &sys->itm[(sys->ply_id & 3) * 16];
    int items = 0, enemies = 0, i;
    for (i = 0; i < 384; i++) items += sys->itm[i] != 0;
    for (i = 0; i < (int)sys->ewk_n && i < PC_ENE_SLOTS; i++) enemies += (ene[i].flg & 1) && !(ene[i].stflg & 0x1000000);
    printf("test: hub state frame %d room %d/%d pos %.1f %.1f %.1f hp %d mode0 %d mode1 %d stflg %08x items %d equipped %u weapon %d "
           "st %08x cb %08x enemies %d noclip %u windows %d hub %d ghosts %d\n", f, sys->stg_no, sys->rom_no, plp->px, plp->py, plp->pz,
           plp->hp, plp->mode0, plp->mode1, plp->stflg, items, inv[0], plp->wpnr_no, sys->st_flg, sys->cb_flg, enemies, pc_noclip(), overlay_windows_open(),
           hubc_state(), hub_ghost_drawn());
    fflush(stdout);
}

static int ghost_motion_len(int m);

void hub_frame(void)
{
    static int f;
    uint64_t now = net_ms();
    if (hubc_state() != HUBC_OFF) { hub_socket(); hubc_tick(now); events(); }   /* (also outside the hub: brokering) */
    broker((uint32_t)now);
    if (cycle_f() && !pc_hub_on() && hub.ret && sys && (sys->tk_flg & 0x80)) {   /* (RECVX_HUB_CYCLE: the plain game's end) */
        static int g;
        if (++g >= cycle_f()) { g = 0; printf("test: hub cycle %d: the game ends\n", cycles); fflush(stdout); bhReturnTitle(); }
    }
    if (!pc_hub_on() || !sys || !plp) return;
    if (!hubc_motion_len) hubc_motion_len = ghost_motion_len;
    if (hub.leave_later >= 0 && !(sys->st_flg & 0x10000000) && (sys->sp_flg & 0x2)) {   /* (OPTION closed, in play again) */
        int a = hub.leave_later;
        hub.leave_later = -1;
        hub_leave_for(a);
        return;
    }
    if (hub.started && hub.gen == enemy_room_gen && (sys->st_flg & 0x10000000) && hub_room_here(sys->stg_no, sys->rom_no) && !hub.out) {
        own_look();   /* (the locker's look: at once) */
        own_pose();   /* the pause (OPTION: the hub's screens) does not stop the hub: we stand there "in a menu" for the others */
        return;
    }
    if (!hub_room_here(sys->stg_no, sys->rom_no) || !in_session_game() || !rom || !(sys->sp_flg & 0x2)) return;
    if (hub.gen != enemy_room_gen) {   /* the room is in: we stand on a spawn point (as the hub checks the first pose) */
        hub.gen = enemy_room_gen;
        hub.started = 1;
        put_on_spawn();
        own_model(&hub.model);
        if (!hub.entered) hubc_enter(HUB_HALL_AUTO, &hub.model);
        hub.entered = 1;
        f = 0;
        if (!hub.game) setup_lobby_type(biorand_setting() && biorand_pack());   /* (M6: CREATE GAME's Game Type starts as the
                                                    host's lobby starts it: the lobby rule BIORAND, the last used) */
        if (hub.why[0]) { hub_note_set(hub.why); hub.why[0] = 0; }   /* why we came back (a failed join): shown now, in play
                                                    (set at the title, its 5 s ran out while the hub's room loaded) */
    }
    f++;
    if (hub_test()) {
        test_frame(f);   /* (before the rules: they answer what it tried) */
        if (!pc_hub_on()) return;
    }
    {   /* no harm (HUB.md 5.2b): full health, no poison, never dying; nothing in the hub hurts, this is the guarantee */
        int max_hp = sys->gm_mode == 2 ? 320 : 160;
        if (plp->hp < max_hp) plp->hp = max_hp;
        plp->stflg &= ~0x281000u;   /* (poison: player.c bhControlPlayer) */
        if (plp->mode0 == 3) plp->mode0 = 1;   /* (death; cannot start with full health, but never) */
    }
    /* the screens the hub has none of (5.2a): status/item, item box, map, typewriter/save, computer; requested by a script,
       a trigger or a tool, they are refused here before the game's next frame (bhCheckSubTask reads them) */
    sys->cb_flg &= ~(0x64010u | 0x10000u | 0x200000u | 0x400000u);
    /* out of the hall (a fall, a slip past a wall): back on a spawn point (5.2b) */
    if (!in_hall(plp->px, plp->py, plp->pz, HUB_HALL_MARGIN)) { if (++hub.out > 15) put_on_spawn(); }
    else hub.out = 0;
    if (faced.frames && !--faced.frames && !want_menu.page) {   /* (no prop took the press: the ghost's menu) */
        host_log("hub: a ghost's menu\n");
        hub_menu_request(HM_PLAYER, faced.id);
    }
    if (prompt_due && !n_asks) prompt_due = 0;
    if (prompt_due && !want_menu.page && pc_new_menu_on()) {   /* the request ran out (OPTION could not open for 3 s: a fade, an action, the
                                              way back from a game) or another screen took its place: asked again, so a
                                              proposal never waits unseen under INVITES until it times out */
        host_log("hub: the prompt asked for again\n");
        hub_menu_request(HM_INVITES, NULL);
    }
    own_look();
    if (!hub.out) own_pose();   /* (outside the hall: none, the hub would refuse it; back on a spawn point it goes on) */
    hub_ghost_frame();   /* the ghosts of the next frame (hub_ghost.c) */
    if ((hub_test() || getenv("RECVX_HUB_STATE")) && (f % 30 == 0 || hub_tried)) state_line(f);   /* (RECVX_HUB_STATE: the lines alone, no test aids) */
    hub_tried = 0;
}

/* the ghosts' motion check (hub_client.h hubc_motion_len): the frames of motion m in the shared skeleton's set */
int coop_ghost_motion_len(int m);
static int ghost_motion_len(int m) { return coop_ghost_motion_len(m); }

/* ---------------------------------------------------------------- M3: opening the hub's screens
   The pause menu (OPTION in a game, pause_glue.c) hosts them: hub_menu_request remembers the page, hub_pad presses the
   game's OPTION button (pad bit 0x8000, Select: system.c bhCheckSubTask opens OPTION on its press) until OPTION opened and
   pc_new_menu_entry took the page (hub_menu_take). Only with the new menu (Menu Style Legacy has no hub screens). */

void hub_menu_request(int page, const uint8_t id[16])
{
    want_menu.page = page;
    want_menu.age = 0;
    memset(want_menu.id, 0, 16);
    if (id) memcpy(want_menu.id, id, 16);
}
int hub_menu_take(uint8_t id[16])
{
    int p = want_menu.page;
    if (id) memcpy(id, want_menu.id, 16);
    want_menu.page = HM_NONE;
    if (p == HM_INVITES && pc_hub_on()) prompt_due = 0;   /* (its prompt opens now) */
    return pc_hub_on() ? p : HM_NONE;
}

/* the action button facing a ghost within 12 units (in front, +-45 degrees): its player (HUB.md 5.6 "A ghost") */
static int ghost_faced(uint8_t id[16])
{
    HubGhostView g[8];
    int n = hubc_ghosts(g, 8, net_ms());
    for (int i = 0; i < n; i++) {
        float dx = g[i].x - plp->px, dz = g[i].z - plp->pz, d2 = dx * dx + dz * dz, a, da;
        if (d2 > 12 * 12 || fabsf(g[i].y - plp->py) > 12) continue;
        a = atan2f(-dx, -dz) * 65536.0f / 6.2831853f;   /* (the game's ay: forward is (-sin, -cos), zonzon.c bhKaidanAtrCheck) */
        da = fmodf(a - (float)(plp->ay & 0xFFFF) + 65536.0f * 2 + 32768.0f, 65536.0f) - 32768.0f;
        if (fabsf(da) > 8192) continue;
        memcpy(id, g[i].id, 16);
        return 1;
    }
    return 0;
}

/* extras_glue.c: a hub prop used (the action button facing it) */
void hub_prop_open(int prop) { faced.frames = 0; hub_menu_request(prop == 1 ? HM_LOCKER : HM_TERMINAL, NULL); }

/* weapon_glue.c wpn_pad (the last of pad.c's PC input steps): in the hub no aiming (and so no shot), no status screen,
   no map; the status button opens the HUB TERMINAL, the action button facing a ghost its menu, and a screen asked for
   (hub_menu_request) presses OPTION's button for it */
unsigned int hub_pad(unsigned int pad)
{
    static unsigned int was;
    static int pressed;
    unsigned int edge;
    if (!pc_hub_on()) return pad;
    edge = pad & ~was;
    was = pad;
    if (!pc_new_menu_on()) want_menu.page = HM_NONE;   /* (Menu Style Legacy: its OPTION has no hub pages) */
    else if (sys && plp && (sys->sp_flg & 0x2) && hub_room_here(sys->stg_no, sys->rom_no)) {   /* (in play in the hub's room) */
        uint8_t id[16];
        if (edge & 0x4000) { host_log("hub: the status button: the HUB TERMINAL\n"); hub_menu_request(HM_TERMINAL, NULL); }
        else if ((edge & 0x100) && !(pad & 0x10) && ghost_faced(id)) {   /* (the press goes on to the room: a prop in
                                                    front wins, hub_prop_open; else the ghost's menu at the hand-off, hub_frame) */
            memcpy(faced.id, id, 16);
            faced.frames = 3;
        }
    }
    pad &= ~(0x10u | 0x2000u | 0x4000u);   /* (0x100 stays: without aiming it is the action button, the props' use) */
    if (want_menu.page && ++want_menu.age > 90) want_menu.page = HM_NONE;   /* (OPTION could not open: a door, a fade) */
    if (want_menu.page && !pressed) { pad |= 0x8000; pressed = 1; }   /* (OPTION opens on the press: every other frame) */
    else pressed = 0;
    return pad;
}

/* ---------------------------------------------------------------- M3: MULTIPLAYER > HUB (lobby_glue.c) */
const char* hub_start(void)
{
    char host[128];
    hub_host(host, sizeof(host));
    if (!host[0]) return "Choose a co-op server first.";
    if (hub_enter()) return "No reply from the hub server.";
    return NULL;
}
void hub_cancel(void) { hub_off(1); hub.go = 0; }
/* HALLS: a switch (2.4) with our look; the hub answers INSTANCE (a note) or FAIL (its text) */
void hub_switch_hall(int hall) { host_log("hub: to hall %d\n", hall); hub.switching = 1; hubc_enter(hall, &hub.model); }
int hub_ready(void)
{
    int st = hubc_state();
    return st == HUBC_READY || st == HUBC_IN_HALL ? 1 : st == HUBC_FAILED || st == HUBC_OFF ? -1 : 0;
}
