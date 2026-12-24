/* The model page (lobby_glue.c step 6: the list with the 3D preview) with a list of its caller's own: EXTRA > BIORAND's
   models and pools (brn_menu.c). GAME SETUP, the lobby, BIORAND LEGACY and the hub open it with a settings row
   (pc_lobby_models) and see none of this. The caller fills it, keeps it until the page is over and changes row[] in take. */
#ifndef RECVX_LOBBY_PICK_H
#define RECVX_LOBBY_PICK_H

typedef struct PickRow {
    char name[96];
    const char* group;      /* its game (English): L1 / R1 go from one to the next */
    char right[24];         /* in place of the group's name ("12 / 74") */
    short num;              /* the caller's */
    signed char on;         /* a check box: 0, 1, 2 some of them; -1 none */
    int chr;                /* the preview's ("You appear as" number); -1 none */
    int away;               /* its model is not imported here */
} PickRow;
typedef struct PickList {
    PickRow* row;
    int n, cur;             /* cur: the row in use (gold, the page opens on it); -1 none */
    int look;               /* the voice and animations are told (a person's look) */
    char count[48];         /* over the list, "" the cursor's place in it */
    const char *tab, *head, *help, *ok;   /* the page's place, what it is, its help and Confirm's word (English) */
    int (*take)(int i);     /* Confirm on row i: 1 the page is over */
} PickList;

void pc_lobby_pick(PickList* p);

#endif
