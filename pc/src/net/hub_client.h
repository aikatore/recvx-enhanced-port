/* Co-op hub, client side (docs/HUB.md sections 3, 5 and 7.1): the handshake with recvx-hub, the
   sealed and reliable frames, presence (halls, roster, ghosts with their interpolation buffer),
   the public game list, proposals and the end-to-end sealed handoff, and the player's hub
   identity and local mute/hide lists (recvx.ini). Runs on net.c's socket from the game thread:
   no blocking call (DNS on net.c's background resolver), no thread of its own. Everything the
   hub says is validated as HUB.md 3.11 says before it is kept or shown.

   One client is the game's (the hubc_* calls act on it); the fake-player test aid and the tests
   make more (hubc_new / hubc_select): each has its own keys and session, all share the socket and
   hubc_input hands each datagram to the client whose session it is. */
#ifndef RECVX_HUB_CLIENT_H
#define RECVX_HUB_CLIENT_H
#include "hub_proto.h"
#include "net.h"
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

/* hubc_state */
enum { HUBC_OFF, HUBC_CONNECTING, HUBC_READY, HUBC_IN_HALL, HUBC_FAILED };
/* why it failed (hubc_error): a HUB_E_* code of the hub, or one of these (> 100) */
enum { HUBC_E_NO_REPLY = 101,   /* "No reply from the hub server." (10 s of handshake) */
       HUBC_E_RESOLVE,          /* the hub's name does not resolve */
       HUBC_E_RANDOM,           /* no OS randomness: fail closed (HUB.md 4) */
       HUBC_E_KEY,              /* the hub's static key is not the pinned one (or degenerate); detail 1: not the one
                                   remembered for this Custom hub (hub_key in recvx.ini) */
       HUBC_E_BAD_HUB,          /* WELCOME named another player ID than ours, or impossible values (a hostile hub) */
       HUBC_E_BYE,              /* the hub ended the session (BYE; detail = reason << 16 | min(seconds, 65535)) */
       HUBC_E_SOCKET };         /* no UDP socket */

/* hubc_event: what happened since the last call, oldest first */
enum {
    HUBE_NONE,
    HUBE_PROPOSAL,      /* a join request (kind 1: to our game) or invite (kind 2) to answer: pid, kind, id, name, plat, setup, has_setup.
                           A muted or hidden proposer never shows: declined at once (HUB.md 3.10) */
    HUBE_RESULT,        /* our proposal's answer: cid, pid, answer (HUB_A_*). ACCEPT on a join: wait for HUBE_HANDOFF; on an
                           invite: we host now and call hubc_handoff(pid, ...) once the room code exists */
    HUBE_CLOSED,        /* a proposal ended: pid, answer = the reason (HUB_A_*; HUB_A_SERVER: the hub restarted) */
    HUBE_HANDOFF,       /* the hosting side's room: pid, code (8 characters), password; already checked (HUB.md 3.8) */
    HUBE_BAD_HANDOFF,   /* a HANDOFF_IN for our proposal that did not open or check: "The host's game sent no usable join information." */
    HUBE_INSTANCE,      /* we are in hall `hall` (an entry or a switch): the roster and ghosts start over */
    HUBE_FAIL,          /* an in-session refusal: code (HUB_E_*), detail (the ref: cid, req, seconds to wait, capacity) */
    HUBE_NOTICE,        /* code (HUB_N_*), detail (its arg) */
    HUBE_PUBLISHED,     /* our game listed (code 0, game_id) or refused (code HUB_E_*) */
    HUBE_LIST,          /* a LIST page arrived: hubc_games */
    HUBE_HALLS,         /* a HALLS answer arrived: hubc_halls */
    HUBE_RECONNECTED    /* the hub restarted or lost us and we are back (ENTER and PUBLISH again were sent by the client) */
};
typedef struct HubEvent {
    int type;
    uint32_t pid, cid, game_id, detail;
    int kind, answer, code, plat, has_setup, hall;
    uint8_t id[16];                     /* the other player */
    char name[HUB_NAME_LEN];            /* its name ("Player" when the hub hides it or it breaks the rules) */
    HubSetup setup;
    char room[9];                       /* HUBE_HANDOFF: the room code, normalized */
    char password[HUB_PW_LEN];          /* ... and its password ("" none): never logged or saved (wipe the event after use) */
} HubEvent;

/* the open halls (HUB.md 3.6 HALLS), after hubc_halls_req */
typedef struct HubHallView { int hall, count, full, closing; } HubHallView;
/* one roster member (no position) */
typedef struct HubRosterView {
    int slot, flags, plat, coop_ver;    /* flags: HUB_RF_*; coop_ver: its game's COOP_VERSION ("other game version" when not ours) */
    uint8_t id[16];
    char name[HUB_NAME_LEN];            /* "Player" when the hub hides it (RF_HIDDEN) or the name breaks the rules */
    HubModel model;                     /* the default Claire (kind 0) when the hub sent one that breaks the rules */
    int marks;                          /* HUB_MARK_* of our local lists */
} HubRosterView;
/* one ghost to draw: interpolated at now - delay, validated, nearest to our own last pose first */
typedef struct HubGhostView {
    int slot;
    float x, y, z;                      /* units */
    float ay;                           /* 0..65536 = 360 degrees */
    int motion;                         /* < the motion set's count (hubc_motion_len), else 0 */
    float frame;                        /* motion frames (within the motion's length, else 0) */
    int flags;                          /* HUB_PF_* */
    int rflags;                         /* the roster's HUB_RF_* */
    HubModel model;
    char name[HUB_NAME_LEN];
    uint8_t id[16];
    float dist;                         /* from our own last pose (units) */
} HubGhostView;
/* one listed game (HubGame as the hub sent it, checked; unknown enumeration values kept for "?") */
typedef HubGame HubGameView;

/* ---------------------------------------------------------------- the game's API (HUB.md 7.1) */
/* who we are on the hub (call before hubc_connect): name (the co-op name), plat (PoseExt.plat),
   caps (COOP_CAP_*), build ("0.9.3") */
void hubc_self(const char* name, int plat, int caps, const char* build);
int  hubc_connect(const char* host, int port);          /* 0 started; state via hubc_state(). host "name" or "name:port" */
void hubc_tick(uint64_t now_ms);                        /* once per game frame: timers, retries, keepalives, resends */
/* every datagram read from net.c's socket: 1 it was the hub's (taken), 0 not ours (the caller goes on with it) */
int  hubc_input(const NetAddr* from, const uint8_t* b, int n);
/* hubc_tick reads the socket itself (calling hubc_input) when on: the glue turns it off while co-op's receive loop
   reads the socket and passes hub datagrams on (both use one socket) */
void hubc_own_socket(int on);
void hubc_close(int reason);                            /* BYE (twice), everything forgotten and wiped */
int  hubc_state(void);
int  hubc_error(uint32_t* detail);                      /* HUBC_FAILED: why (HUB_E_* or HUBC_E_*), detail as the code says */
int  hubc_hub_version(void);                            /* HUB_E_VERSION: the hub's HUB_VERSION */
int  hubc_restricted(void);                             /* WELCOME's WF_RESTRICTED / NOTICE RESTRICTED: no PUBLISH, PROPOSE */
void hubc_halls_req(void);                              /* HALLS_REQ (at most once a second) */
int  hubc_halls(HubHallView* out, int max);            /* the last HALLS: open halls */
int  hubc_halls_cap(int* can_new);                     /* the last HALLS: players per hall (0 none yet); can_new: its flag 1 (always 0 since M6) */
int  hubc_hall(void);                                   /* the hall we are in (0 none) */
void hubc_enter(int hall, const HubModel* m);           /* 0 automatic (HUB_HALL_NEW: hubs since M6 refuse it as a switch); in a hall: a switch */
void hubc_leave(void);
void hubc_model(const HubModel* m);
void hubc_pose(const HubPose* p);                       /* our pose; sent at the hub's pose_hz (the latest wins) */
int  hubc_ghosts(HubGhostView* out, int max, uint64_t now_ms);   /* interpolated, validated, nearest first; locally hidden ones never */
int  hubc_roster(HubRosterView* out, int max);
int  hubc_list(int page);                               /* LIST_REQ; 0 when rate-limited here (once a second) or not connected */
int  hubc_games(HubGameView* out, int max, int* pages); /* the last LIST page: compatible, not muted/hidden hosts */
int  hubc_propose_join(uint32_t game_id);               /* a join request: its cid (0 not sent: one is open, not connected, restricted) */
int  hubc_invite(const uint8_t id[16]);                 /* an invite: its cid (0 not sent) */
void hubc_cancel(void);                                 /* our open proposal */
void hubc_reply(uint32_t pid, int accept);
int  hubc_publish(const HubPublish* g);                 /* list our game / update it (coop_ver, rdv_ver, plat, build filled here); 0 not sent */
void hubc_unpublish(void);
/* hosting side after ACCEPT: seal the room code and password for the guest of proposal pid and send
   it (again with a new code: a re-handoff). 0: no such accepted proposal, or sealing failed */
int  hubc_handoff(uint32_t pid, const char code[8], const char* password);
int  hubc_event(HubEvent* ev);                          /* 1 an event, 0 none */
/* the ghosts' motion check (HUB.md 3.11): the frames of motion m in the loaded motion set, 0 when it does not exist.
   NULL (default): motions below HUB_MOTION_MAX taken, frames not checked */
extern int (*hubc_motion_len)(int motion);

/* more clients in one process (the fake players, the tests): hubc_new makes one, hubc_select makes the hubc_* calls act
   on it (NULL: the game's) and returns the one before; hubc_free closes and frees one */
typedef struct HubCli HubCli;
HubCli* hubc_new(void);
HubCli* hubc_select(HubCli* c);
void hubc_free(HubCli* c);
/* test aid: the seed this client uses in place of g_hub.seed (NULL: g_hub's) */
void hubc_test_seed(const uint8_t seed[32]);
/* the fake players (HUB.md 7.1 test aid): n clients (at most 32) with throwaway identities, "Fake 01".., each in a hall
   walking a circle through a spawn point, on the same hub and socket. The game starts them with RECVX_HUB_FAKE=n on
   its hubc_connect and ticks and stops them with its client; a CLI or test calls hub_fake_tick itself. A real hub
   needs sessions_per_ip above n for them (they share one address). */
int  hub_fake_start(const char* host, int port, int n);
void hub_fake_tick(uint64_t now_ms);
void hub_fake_stop(void);

/* ---------------------------------------------------------------- identity (recvx.key) and local lists (recvx.ini) */
#define HUB_MARKS_MAX 512
#define HUB_KNOWN_MAX 16
#define HUB_KNOWN_HOST 60               /* "host:port" (a recvx.ini value holds it and the key) */
enum { HUB_MARK_MUTE = 1, HUB_MARK_HIDE = 2 };
enum { HUB_TAGS_ON, HUB_TAGS_NEARBY, HUB_TAGS_OFF };
typedef struct HubLocal {
    uint8_t seed[32];                   /* hub_identity: the identity key's seed, drawn on the first hub contact (zero: none yet) */
    uint8_t mute[HUB_MARKS_MAX][16];    /* hub_mute lines: no prompts, games not listed */
    uint8_t hide[HUB_MARKS_MAX][16];    /* hub_hide lines: also no ghost, no name */
    int n_mute, n_hide;
    struct { char host[HUB_KNOWN_HOST]; uint8_t pk[32]; } known[HUB_KNOWN_MAX];   /* hub_key lines: the static key a Custom
                                           hub had at our first session there (trust on first use, HUB.md 3.3); another
                                           one is refused until the player removes the line. The oldest goes when full */
    int n_known;
    int drawn;                          /* hub_players_drawn: "Players Drawn" 4, 8, 16, 32 */
    int nametags;                       /* hub_name_tags: HUB_TAGS_* */
} HubLocal;
extern HubLocal g_hub;
int  hub_marks(const uint8_t id[16]);                   /* HUB_MARK_* bits */
void hub_set_mark(const uint8_t id[16], int mark, int on);   /* recvx.ini written soon (settings_save_later) */
int  hub_my_id(uint8_t id[16]);                         /* our player ID (1), 0 before the identity exists */
int  hub_ini_line(const char* key, const char* val);    /* config.c: 1 if it is a hub key (hub_identity, hub_mute, hub_hide, hub_key) */
void hub_ini_write(FILE* f, int key);                   /* key: recvx.key's line (hub_identity, the secret), else recvx.ini's (hub_mute, hub_hide, hub_key) */

#ifdef __cplusplus
}
#endif
#endif
