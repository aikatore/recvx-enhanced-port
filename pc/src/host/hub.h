/* The co-op hub's game mode (docs/HUB.md section 5): a sandbox game in the hub's room RM_1900 (hub_room.h) where the
   player walks among the other players' ghosts (pc/glue/hub_ghost.c), with the network of pc/src/net/hub_client.h.
   pc/glue/hub_glue.c: entering and leaving, the sandbox rules (every rule a guard `if (pc_hub_on())` where the tool or
   the rule acts; nothing changes outside the hub), the frame hand-off. Game thread unless said otherwise. */
#ifndef RECVX_HUB_H
#define RECVX_HUB_H
#ifdef __cplusplus
extern "C" {
#endif

/* the hub game runs (from the new game's start in the hub room until it is left): any thread may read it */
int pc_hub_on(void);
/* test aids act in the hub only in a test run: RECVX_HUB_TEST=1 (HUB.md 5.2b; the headless checks set it, a player never) */
int hub_test(void);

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
