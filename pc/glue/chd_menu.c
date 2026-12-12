/* The CHD question (docs/USER_GUIDE.md "CHD disc images"; import/chd.h chd_to_iso): when the game's disc is a CHD
 * (picked, --game, RecompLauncher's), the title menu asks once per run, as the question about older imports
 * (import_menu.c pc_import_update), to write it out as an ISO; SETTINGS > GAMEPLAY "Convert Disc Image to ISO"
 * (g_chd_iso.request) starts it at once. Adv_BioCvTitle mode 30 (lobby_glue.c pc_title_mouse), the update dialog's box
 * (update_menu.c). States:
 *   C_ASK   why (a CHD loads slower and can lead to reading issues); CONVERT NOW, LATER (preselected: a Start pressed
 *           through the title does not start it; asked again at the next start) or DON'T ASK AGAIN (recvx.ini chd_iso_noask)
 *   C_WORK  the conversion on a thread of its own (chd_iso_begin): writing, then reading back; a bar, MB, CANCEL
 *   C_DONE  the ISO is in <data folder>/disc; remembered (g_chd_iso: recvx.ini chd_iso_from/_to), played from the next start
 *           (host.c), the imports and BioRand reading it too; OK
 *   C_FAIL  not enough free space (how much needed, how much there is), or it could not be written or read back; OK.
 *           Nothing is kept; the CHD plays as before
 * Test aid: RECVX_CHD_ASK=0 never asks, 1 asks in a scripted run too (RECVX_INPUT, which otherwise skips it). Game thread. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/adv.h"
#include "../../decomp/include/ps2/veronica/prog/padman.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaDraw.h"
#include "../src/host/menu_mouse.h"
#include "../src/host/lang.h"
#include "../src/host/settings.h"
#include "../src/host/bindings.h"
#include "../src/import/chd.h"
int cdvd_is_chd(void);        /* ps2/cdvd.c */
const char* cdvd_path(void);
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...);
extern ADV_WORK AdvWork;
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);
float pc_ui_text_w(const char* s, float sc);
void pc_ui_rect(float x0, float y0, float x1, float y1, unsigned int argb, float z);
void pc_ui_dialog_place(const char* l1, const char* l2, float sc2, int lines, float extra, float* y0, float* y1);   /* options_glue.c */
void pc_ui_dialog_btns(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                       const char* const* b, int n, int sel);
int pc_ui_dialog_btns_hit(float y1, const char* const* b, int n, float x, float y);

enum { BTN_START = 0x800, BTN_UP = 0x1000, BTN_RIGHT = 0x2000, BTN_DOWN = 0x4000, BTN_LEFT = 0x8000 };
enum { C_ASK, C_WORK, C_DONE, C_FAIL };

/* (the update dialog's depths and progress layout, update_menu.c) */
#define Z_DIM 0.012f
#define Z_BOX 0.303f
#define Z_BAR 0.32f
#define Z_FILL 0.33f
#define BOX_X0 112.0f
#define BOX_X1 528.0f
#define WORK_TEXT 34.0f
#define WORK_BAR 30.0f

static struct {
    int asked, open, state, sel, esc, space;
    int working;              /* chd_iso_begin's thread runs (import/chd_iso.c) */
    char msg[TR_TEXT_MAX];
    MouseTake mt;
} cv;

/* lobby_glue.c pc_title_mouse, at the title menu: 1 when the dialog is to open (once per run, or the setting's request) */
int pc_chd_menu_offer(void)
{
    const char* e = getenv("RECVX_CHD_ASK");
    if (__atomic_exchange_n(&g_chd_iso.request, 0, __ATOMIC_ACQ_REL) && cdvd_is_chd()) { cv.asked = 2; return 1; }   /* (2: straight to work) */
    if (cv.asked) return 0;
    cv.asked = 1;
    if ((e && *e == '0') || (!e && getenv("RECVX_INPUT"))) return 0;
    return cdvd_is_chd() && !g_chd_iso.noask;
}

static void start(void)
{
    host_log("chd: converting %s\n", cdvd_path());   /* (a CHD: not played from an ISO, host.c; g_config.iso_path) */
    cv.state = C_WORK;
    cv.working = chd_iso_begin(cdvd_path());
}

/* C_WORK: the conversion's end */
static void work_end(void)
{
    char err[1100];
    int rc = cv.working ? chd_iso_end(err, sizeof(err)) : CHD_ISO_FAIL;
    if (rc == CHD_ISO_RUNNING) return;
    if (!cv.working) snprintf(err, sizeof(err), "already running");
    cv.working = 0;
    host_log("chd: conversion %s: %s\n", rc == CHD_ISO_OK ? "done" : rc == CHD_ISO_CANCELLED ? "cancelled" : "failed", err);
    cv.sel = 0;
    cv.state = rc == CHD_ISO_OK ? C_DONE : C_FAIL;
    cv.space = rc == CHD_ISO_SPACE;
    if (rc == CHD_ISO_OK) settings_save_later();   /* (remembered in g_chd_iso: recvx.ini) */
    if (rc == CHD_ISO_CANCELLED) cv.open = 0;   /* (back to the title menu: pc_chd_menu sees open 0) */
}

/* the state's answers, translated; their number in *n */
static const char* const* btns(int* n)
{
    static const char* b[3];
    *n = cv.state == C_ASK ? 3 : 1;
    if (cv.state == C_ASK) { b[0] = tr("CONVERT NOW"); b[1] = tr("LATER"); b[2] = tr("DON'T ASK AGAIN"); }
    else b[0] = tr(cv.state == C_WORK ? "CANCEL" : "OK");
    return b;
}

static const char* head(void) { return cv.state == C_DONE ? "ISO READY" : cv.state == C_FAIL ? "CONVERSION FAILED" : "CHD DISC IMAGE"; }

static const char* text(void)
{
    switch (cv.state) {
    case C_ASK: return "Your disc image is a CHD file. Loading from a CHD is slower and can lead to reading issues. Converting it to an ISO "
                       "first is highly recommended. The ISO goes into the game's data folder; the CHD is kept.";
    case C_WORK: return g_chd_iso_job.cancel ? "Cancelling..." : __atomic_load_n(&g_chd_iso_job.stage, __ATOMIC_ACQUIRE) ? "Checking the ISO..." : "Converting to ISO...";
    case C_DONE: return "The ISO is ready in the disc folder of the game's data folder. The game plays from it from the next start.";
    default:
        if (!cv.space) return "The ISO could not be written or did not match the CHD. Nothing was kept; the game keeps playing from the CHD.";
        tr_snprintf(cv.msg, sizeof(cv.msg), tr("Not enough free space: the ISO needs %.1f GB, the data folder has %.1f GB free. Free up space and try again."),
                    g_chd_iso_job.need / 1073741824.0, g_chd_iso_job.avail / 1073741824.0);
        return cv.msg;
    }
}

static void box(float* y0, float* y1)
{
    if (cv.state == C_WORK) pc_ui_dialog_place(head(), NULL, 0.55f, 0, WORK_TEXT + WORK_BAR, y0, y1);
    else pc_ui_dialog_place(head(), text(), 0.55f, 6, 0, y0, y1);
}

/* answer i (-1: cancel, a right click): 1 back to the title menu */
static int choose(int i)
{
    CallSystemSe(0, i == 0 && cv.state == C_ASK ? 3 : 0);
    switch (cv.state) {
    case C_ASK:
        host_log("chd: %s\n", i == 0 ? "CONVERT NOW" : i == 2 ? "DON'T ASK AGAIN" : "LATER");
        if (i == 2) { g_chd_iso.noask = 1; settings_save_later(); }
        if (i != 0) return 1;
        start();
        return 0;
    case C_WORK:
        __atomic_store_n(&g_chd_iso_job.cancel, 1, __ATOMIC_RELEASE);   /* (the thread ends at its next chunk: work_end) */
        return 0;
    default:
        return 1;
    }
}

static int input(void)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int press = Pad[ap->PortId].press, rept = Pad[ap->PortId].Rept;
    unsigned int ok = AdvGetOkButton() | BTN_START, cancel = AdvGetCancelButton();
    MouseTake* m = &cv.mt;
    int n, hit;
    const char* const* b = btns(&n);
    const bool* k = bind_keys();
    int esc = k && k[41] && !cv.esc && pad_game_input_enabled();   /* (41: SDL's Escape) */
    float y0, y1;
    cv.esc = k && k[41];
    menu_mouse_take(m);
    if (press || rept || m->left || m->right || m->moved || cv.state == C_WORK) StopAdvScreenSaver(0);
    box(&y0, &y1);
    hit = pc_ui_dialog_btns_hit(y1, b, n, m->x, m->y);
    if (cv.state == C_WORK && g_chd_iso_job.cancel) return 0;
    if (hit >= 0 && (m->moved || m->left) && hit != cv.sel) { cv.sel = hit; CallSystemSe(0, 2); }
    if (n > 1 && (rept & (BTN_LEFT | BTN_UP))) { cv.sel = (cv.sel + n - 1) % n; CallSystemSe(0, 2); }
    else if (n > 1 && (rept & (BTN_RIGHT | BTN_DOWN))) { cv.sel = (cv.sel + 1) % n; CallSystemSe(0, 2); }
    else if ((m->left && hit >= 0) || (press & ok)) return choose(cv.sel);
    else if (m->right || (press & cancel) || esc) return choose(-1);
    return 0;
}

static void draw_work(float y0, float y1)
{
    char line[64] = "";
    int64_t done = __atomic_load_n(&g_chd_iso_job.done, __ATOMIC_ACQUIRE), total = __atomic_load_n(&g_chd_iso_job.total, __ATOMIC_ACQUIRE) / 2;
    float f = 0, x, yb;
    int n;
    const char* const* b = btns(&n);
    pc_ui_dialog_btns(y0, y1, Z_BOX, head(), text(), 0.55f, 0xFFC0C0C0, 2, b, n, g_chd_iso_job.cancel ? -1 : 0);
    if (total > 0) {   /* (each stage its own bar: written, then read back) */
        if (done > total) done -= total;
        f = done >= total ? 1.0f : (float)done / total;
        snprintf(line, sizeof(line), "%.1f / %.1f MB", done / 1048576.0, total / 1048576.0);
    }
    x = BOX_X0 + 20 + (BOX_X1 - BOX_X0 - 40) * f;
    yb = y0 + 54 + WORK_TEXT + 2.5f;
    if (f > 0) pc_ui_rect(BOX_X0 + 20, yb, x, yb + 12, 0xFFFFE080, Z_FILL);
    if (f < 1) pc_ui_rect(x, yb, BOX_X1 - 20, yb + 12, 0xFF303038, Z_BAR);
    pc_ui_text(BOX_X1 - 20 - pc_ui_text_w(line, 0.5f), yb + 15.5f, line, 0.5f, 0xFFC8C8C8);
}

void pc_chd_menu_close(void)
{
    if (!cv.open) return;
    if (cv.working) chd_iso_stop();   /* the title ends (a soft reset): the conversion with it, nothing kept */
    cv.working = 0;
    cv.open = 0;
    host_log("chd: closed\n");
}

/* Adv_BioCvTitle mode 30 while the dialog is up (lobby_glue.c pc_lobby): 1 back to the title menu */
int pc_chd_menu(void)
{
    float y0, y1;
    int r = 0;
    if (!cv.open) {
        cv.open = 1;
        cv.sel = 1;   /* LATER first */
        cv.esc = 1;   /* (an Esc still down from the title) */
        cv.state = C_ASK;
        host_log("chd: open (%s)\n", cdvd_path());
        if (cv.asked == 2) start();   /* (the setting: no question) */
    }
    if (cv.state == C_WORK) { work_end(); if (!cv.open) return 1; }
    r = input();
    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);   /* the title picture, darkened, as the lobby */
    pc_ui_rect(0, 0, 640, 480, 0xB0000000, Z_DIM);
    box(&y0, &y1);
    if (cv.state == C_WORK) draw_work(y0, y1);
    else {
        int n;
        const char* const* b = btns(&n);
        pc_ui_dialog_btns(y0, y1, Z_BOX, head(), text(), 0.55f, cv.state == C_FAIL ? 0xFFFFC060 : cv.state == C_ASK ? 0xFFFFFFFF : 0xFFC0C0C0, 6, b, n, cv.sel);
    }
    AdvEasySetTextureList(0);   /* the title's texture list again (the font set its own) */
    if (r) pc_chd_menu_close();
    return r;
}
