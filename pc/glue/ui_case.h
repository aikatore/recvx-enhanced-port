/* The "Case File" screen (docs/MENUS.md): tabs on top, a list on the left, a panel on the right that explains the row
   under the cursor, a button bar. Only EXTRA > BIORAND (brn_menu.c) uses it so far; nothing in it knows BioRand.
   The owner keeps the values. Every frame it fills the rows (case_rows, case_row), asks case_input what the player did
   (CE_*), applies it, fills the rows again and the panel, and calls case_draw. All texts come translated (they are drawn as
   they are: a profile may be called "Off"). Game thread. */
#ifndef RECVX_UI_CASE_H
#define RECVX_UI_CASE_H
#include "../src/host/menu_mouse.h"
#include <stdint.h>

enum {
    CK_HEAD,     /* a heading; value: words at its right end */
    CK_COLS,     /* a heading over a table: col[] */
    CK_CHOICE,   /* Left / Right change, Confirm the next one */
    CK_SLIDER,   /* a number: f[0] where it stands */
    CK_RANGE,    /* two ends, Min and Max: f[0], f[1], end[]; Left / Right change the marked one, Confirm marks the other */
    CK_CHECKS,   /* a table's check boxes: on[] (-1 none there); Left / Right choose one, Confirm switches it */
    CK_ACTION,   /* Confirm runs it */
    CK_DIFF,     /* old -> value */
};
#define CASE_COLS 2
typedef struct CaseRow {
    int kind, id;                  /* id: the owner's, the cursor stays on it when rows come and go */
    char label[112], suffix[56], value[72], old[72], share[16];
    char col[CASE_COLS][48], end[2][24];
    int icon;                      /* the game's item id, 0 none */
    float f[2], def[2];            /* 0..1; def: the default's mark on the track */
    int on[CASE_COLS];
    int changed, locked, wide;     /* locked: CK_CHECKS bit k for on[k]; wide: no value (the label has the row) */
    int no_ok;                     /* Confirm does nothing here */
} CaseRow;

typedef struct CasePanel {
    char title[112], sub[64], text[900];
    char line[4][160];             /* "Default: 5", the share, ... */
    int mark;                      /* the line with the arrow (a range's marked end), -1 none */
    char why[200];                 /* why the row cannot change */
    char note[200];                /* at the panel's foot: hidden rows */
    char seed[64], go[64];         /* over the button; the button */
    char ok[48];                   /* what Confirm does here, "" nothing (the button bar's words, English) */
    char change[48];               /* ... Left / Right */
    char mode[48];                 /* ... Tab / Select */
    int def;                       /* the row has a default */
    int icon;
} CasePanel;

enum { CE_NONE, CE_CHANGE /* dir */, CE_SET /* end, frac */, CE_OK, CE_DEFAULT, CE_TAB /* tab */, CE_BACK, CE_GO, CE_MODE, CE_ANSWER /* yes */ };
typedef struct CaseEvent { int what, dir, end, yes, tab; float frac; } CaseEvent;   /* dir: -n..n, n > 1 after a while of holding */

#define CASE_TABS 10
#define CASE_ROWS 192
typedef struct CaseUi {
    CaseRow row[CASE_ROWS];
    int n;
    char tab[CASE_TABS][64];
    int tabs, cur;                 /* the tab shown */
    int page;                      /* the owner's: which list this is (its cursor is remembered), < CASE_PAGES */
    /* the cursor */
    int sel, top;                  /* row indexes */
    int end, col;                  /* the marked end and column, kept from row to row */
    struct { int id, off; } mem[16];
    /* a question */
    int ask, yes;                  /* ask: the owner's, 0 none */
    char q1[200], q2[400], b0[48], b1[48];
    char msg[200];
    int msg_t;
    /* input */
    MouseTake mt;
    unsigned char keys[80];
    uint64_t hold;
    int held_done, reps, wait;
    int drag, moved;               /* 1 a knob, 2 the list by a finger, 3 the scroll bar, 4 a finger down, nothing decided */
    float dx, dy;                  /* where the drag began */
    int dtop;
    struct { uint64_t frame; int page, n, top, sel; } was;   /* as last drawn (case_draw: the in-between images) */
} CaseUi;
#define CASE_PAGES 16

void case_open(CaseUi* c);
void case_page(CaseUi* c, int page);                 /* another list from now on: its remembered cursor */
void case_rows(CaseUi* c);                           /* start filling */
CaseRow* case_row(CaseUi* c, int kind, int id, const char* label);
void case_done(CaseUi* c);                           /* the rows are there: the cursor on its row, in view */
const CaseRow* case_at(const CaseUi* c);             /* the row under the cursor (never NULL) */
void case_goto(CaseUi* c, int id);                   /* the cursor on row id once it is there */
void case_say(CaseUi* c, const char* text);          /* in the panel for a while */
void case_ask(CaseUi* c, int id, const char* q1, const char* q2, const char* b0, const char* b1, int yes);   /* (translated; yes: b0 is chosen first) */
int  case_input(CaseUi* c, int port, CaseEvent* e);  /* e->what */
void case_draw(CaseUi* c, const CasePanel* p);       /* p NULL: the frame alone (a dialog or the character grid follows) */

#endif
