/* The co-op hub's game mode (docs/HUB.md section 5): a sandbox game in the hub's room RM_1900 (hub_room.h) where the
   player walks among the other players' ghosts (pc/glue/hub_ghost.c), with the network of pc/src/net/hub_client.h.
   pc/glue/hub_glue.c: entering and leaving, the sandbox rules (every rule a guard `if (pc_hub_on())` where the tool or
   the rule acts; nothing changes outside the hub), the frame hand-off. Game thread unless said otherwise. */
#ifndef RECVX_HUB_H
#define RECVX_HUB_H
#include <stdint.h>
#ifndef __cplusplus
#include "../net/hub_proto.h"   /* (HubSetup; overlay.cpp needs none of the hub's types) */
#endif
#ifdef __cplusplus
extern "C" {
#endif

/* the hub game runs (from the new game's start in the hub room until it is left): any thread may read it */
int pc_hub_on(void);
/* test aids act in the hub only in a test run: RECVX_HUB_TEST=1 (HUB.md 5.2b; the headless checks set it, a player never) */
int hub_test(void);
int hub_test_menu_frames(void);   /* RECVX_HUB_MENU (test aid): the hub's screens close after this many frames; 0 never */

/* where to: hub_leave_for's action */
enum {
    HUB_LEAVE_TITLE,    /* RETURN TO TITLE: the hub session ends, the title menu */
    HUB_LEAVE_HOST,     /* CREATE GAME / an accepted invite: presence ends, the title opens the host's lobby (M4: hub_pending) */
    HUB_LEAVE_JOIN,     /* a handoff arrived: presence ends, the title joins it (M4: hub_pending) */
    HUB_LEAVE_GAME      /* test aid: a plain new game from the title, as if the hub had started it (RECVX_HUB_LEAVE) */
};
/* --hub [host[:port]] / RECVX_HUB: enter the hub at the title (the next title menu starts it; "" the Co-op Server's hub) */
void hub_request(const char* host);
/* entering: the hub room made and served, the session started; 0 ok, -1 failed (logged). The game itself starts at the
   title's next menu (hub_title) */
int hub_enter(void);
/* leaving the hub (any time in it): presence ends; the game goes to the title (bhReturnTitle), which then does the action.
   HOST / JOIN / GAME set hub_return: when that game or lobby ends the player comes back into the hub (D6) */
void hub_leave_for(int action);
void hub_leave_later(int action);        /* the same from the hub's screens (OPTION): at the next hand-off in play */
/* the action the title has to do after hub_leave_for (HUB_LEAVE_HOST / JOIN for M4's lobby flow; -1 none), taken once */
int hub_pending(void);
/* the game was started from the hub: PAUSE shows RETURN TO LOBBY (HUB.md 5.10) */
int hub_return_shown(void);
/* the pause menu's choice before its question: 1 RETURN TO LOBBY, 0 RETURN TO TITLE; hub_quit_done when YES was given
   (RETURN TO TITLE forgets hub_return) */
void hub_quit_pick(int lobby);
int  hub_quit_lobby(void);               /* (its question: "Return to the co-op hub?") */
void hub_quit_done(void);

/* hooks */
void hub_title(void);                   /* lobby_glue.c pc_title_menu_init: left at the title, or a start to make (hub_title_go) */
int  hub_title_waiting(void);           /* host.c: PRESS START passed at once (a start waits) */
int  hub_title_go(void);                /* lobby_glue.c pc_title_mouse: 1 start the hub's game now, 2 a game from the hub (once) */
int  hub_new_game(void);                /* coop_glue.c pc_quick_start: the hub's new game set up (room, empty bag); 1 = it is one */
void hub_frame(void);                   /* libgraph.c, the frame hand-off: the network, our pose, the rules */
unsigned int hub_pad(unsigned int pad); /* weapon_glue.c wpn_pad's end: no aiming, firing, status screen or map in the hub */

/* ---------------------------------------------------------------- M3: the screens (HUB.md 5.6, 5.8; pc/glue/hub_menu.c)
   The HUB TERMINAL, the locker's look, a ghost's menu and the prompts are pages of the PAUSE menu (pause_glue.c, the
   game's OPTION task, which does not stop the hub: hub_frame runs at every hand-off). The terminal, the locker, the
   status button, the action button facing a ghost and an incoming proposal open the pause on their page. */
enum { HM_NONE, HM_TERMINAL, HM_LOCKER, HM_PLAYER, HM_INVITES };
void hub_menu_request(int page, const uint8_t id[16]);   /* open the pause on page (HM_PLAYER: the player id) at the next frame */
int  hub_menu_take(uint8_t id[16]);     /* pause_glue.c pc_new_menu_entry: the page asked for (HM_*), taken once */
/* pause_glue.c: the hub's pages in the pause (0: none up); input returns the next OPTION level as pause_input does */
int  hub_menu_up(void);
void hub_menu_open(int page, const uint8_t id[16], int from_pause);
void hub_menu_close(void);
int  hub_menu_input(int port, int esc);
void hub_menu_draw(void);
void hub_prompt_draw(void);             /* in play (weapon_glue.c wpn_draw, after the tags): the note line at the top */

#ifndef __cplusplus
/* incoming proposals (HUBE_PROPOSAL; HUB.md 5.8): queued, one prompt at a time */
#define HUB_ASKS 8
typedef struct HubAsk {
    uint32_t pid;
    int kind, plat, has_setup;          /* kind: 1 a join request to our game, 2 an invite */
    uint8_t id[16];
    char name[16];                      /* "Name#XXXX" is made by hub_who */
    HubSetup setup;
    uint64_t until;                     /* net_ms: unanswered, it times out (the hub's TIMEOUT, 60 s by default) */
} HubAsk;
int  hub_asks(const HubAsk** a);        /* the queue, oldest first */
void hub_ask_answer(uint32_t pid, int how);   /* HUB_ANS_*; a muted proposer is declined and muted */
#endif
enum { HUB_ANS_DECLINE, HUB_ANS_ACCEPT, HUB_ANS_MUTE };
/* our own proposal (at most one, HUB.md 3.8) */
enum { HUB_OUT_NONE, HUB_OUT_WAIT, HUB_OUT_HANDOFF, HUB_OUT_HOST };   /* asked; a join accepted: the host's game; an invite accepted: we host */
int  hub_out(char* who, int n);         /* HUB_OUT_*; who: "Name#XXXX" */
int  hub_ask_join(uint32_t game_id, const uint8_t host[16], const char* name);   /* ASK TO JOIN; 0 not sent (the note says why) */
int  hub_invite_player(const uint8_t id[16], const char* name);   /* INVITE; 0 not sent */
void hub_out_cancel(void);
/* "Name#XXXX" of a name and an ID (a hidden name "Player") */
const char* hub_who(const char* name, const uint8_t id[16], char* out, int n);
/* "Name#XXXX [1A2B-3C4D]": hub_who and 32 more bits of the ID as hex (the suffix's 20 bits alone are found by trying about
   a million identities): where it decides whom we join or let in (the prompts, a player's page, our own in SETTINGS) */
const char* hub_who_long(const char* name, const uint8_t id[16], char* out, int n);
/* the line the hub's screens show (a refusal, a result): translated, with its age in frames (> 150: gone) */
const char* hub_note(int* age);
void hub_note_set(const char* translated);
/* a HUB_E_* / HUBC_E_* code as the player reads it (HUB.md 3.10), translated */
const char* hub_error_text(int code, uint32_t detail, char* out, int n);
/* CREATE GAME's and the host lobby's "Listing": 0 Private (the default, not saved), 1 Public (HUB.md 5.9). Publishing: M4 */
int  hub_listing(int set);              /* -1: just read */
/* MULTIPLAYER > HUB (lobby_glue.c): the hub entered (0) or why not (the text), hub_cancel ends a start before the game did */
const char* hub_start(void);
void hub_cancel(void);
void hub_switch_hall(int hall);          /* HALLS: change to hall (HUB_HALL_NEW: a new one) */
int  hub_ready(void);                   /* 1 connected, -1 failed (hub_error_text of hubc_error), 0 still connecting */

/* ---------------------------------------------------------------- M4: brokering (HUB.md 3.8, 5.7-5.10)
   The hub session also lives outside the hub while we host a Public game (it is listed: PUBLISH), while a proposal we
   host waits for its handoff (and its re-handoffs after a new room code), and while our accepted join waits for the
   host's room; then it closes. All of it at hub_frame's hand-off. */
/* the lobby that came from the hub ended (CLOSE LOBBY, LEAVE, a failed join: why, NULL none): 1 the title enters the hub
   again (hub_title_go, once the co-op session is off) and the lobby closes; 0 it was not the hub's */
int  hub_back(const char* why);
/* the guest's lobby: a room code (8 characters + NUL) and password handed by the host's game, taken once (also a newer
   one: a re-handoff after the host's room was lost); 0 none. The caller wipes pw after use */
int  hub_join_take(char code[9], char* pw, int npw);
int  hub_leaving(void);                 /* hub_leave_later waits: the hub's pages close (hub_menu.c) */
/* M6: our game opened in the hub (CREATE GAME): we stay in the hub; Listing Public lists it with its setup (no room yet),
   Private takes our invites; an accepted join request or invite opens its lobby (hub_leave_later HOST), which hosts and
   hands the room over. set 1 open (0: refused, the note says why), 0 CANCEL GAME, -1 read */
int  hub_game(int set);
int  hub_game_listed(void);             /* ... and the hub lists it now */
/* the lobby's row above START GAME (HUB.md 5.8): the oldest join request waiting ("Name#XXXX" into who), 0 none */
int  hub_request_waiting(char* who, int n, uint32_t* pid);

/* pc/glue/hub_ghost.c */
void hub_ghost_frame(void);             /* hub_glue.c hub_frame (the hand-off, in the hub's room): the next frame's ghosts, their models loaded */
void hub_ghost_draw(void);              /* placer_glue.c placer_draw (bhAllDrawModel): the ghosts posed and drawn */
void hub_tags_draw(void);               /* weapon_glue.c wpn_draw (2D, after the 3D): their name tags */
void hub_ghost_free(void);              /* the model cache and the shared skeleton released (hub exit) */
int  hub_ghost_drawn(void);             /* ghosts drawn in the last frame (test aid, perf log) */

#ifdef __cplusplus
}
#endif
#endif
