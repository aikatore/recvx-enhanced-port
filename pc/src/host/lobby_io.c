/* Host side of the co-op lobby screen (pc/glue/lobby_glue.c): keyboard text for its text
   fields, the clipboard, recvx.ini and the save files (memory card or native). Main thread except
   lobby_read_save / lobby_settings_changed. */
#include "ps2_platform.h"
#include "lobby.h"
#include "settings.h"
#include "savestore.h"
#include "coop.h"
#include "net/net.h"
#include "import/import.h"
#include <SDL3/SDL.h>
#include "mobile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

LobbyIO g_lobby_io;
uint64_t gs_frame_count(void);

static void push(int k)
{
    unsigned int h = g_lobby_io.head;
    if (h - __atomic_load_n(&g_lobby_io.tail, __ATOMIC_ACQUIRE) >= 64) return;   /* full: the game thread is behind */
    g_lobby_io.keys[h & 63] = k;
    __atomic_store_n(&g_lobby_io.head, h + 1, __ATOMIC_RELEASE);
}

static void push_text(const char* s)
{
    for (; *s; s++)
        if (*s >= 32 && *s < 127) push(*s);   /* the game's font has no other characters */
}

void lobby_io_event(const void* e)
{
    const SDL_Event* ev = (const SDL_Event*)e;
    if (!g_lobby_io.text_on) {
        if (g_lobby_io.list_on && ev->type == SDL_EVENT_KEY_DOWN)
            switch (ev->key.key) {
            case SDLK_PAGEUP: push(LK_PGUP); break;
            case SDLK_PAGEDOWN: push(LK_PGDN); break;
            case SDLK_HOME: push(LK_HOME); break;
            case SDLK_END: push(LK_END); break;
            }
        return;
    }
    if (ev->type == SDL_EVENT_TEXT_INPUT) push_text(ev->text.text);
    else if (ev->type == SDL_EVENT_KEY_DOWN) {
#ifdef RECVX_MOBILE
        if (ev->key.scancode == SDL_SCANCODE_AC_BACK && !ev->key.repeat) { push(LK_ESC); return; }   /* (the keyboard's down: the first Back closed it) */
#endif
        switch (ev->key.key) {
        case SDLK_RETURN: case SDLK_KP_ENTER: push(LK_ENTER); break;
        case SDLK_ESCAPE: push(LK_ESC); break;
        case SDLK_BACKSPACE: push(LK_BACK); break;
        case SDLK_DELETE: push(LK_DEL); break;
        case SDLK_LEFT: push(LK_LEFT); break;
        case SDLK_RIGHT: push(LK_RIGHT); break;
        case SDLK_DOWN: push(LK_DOWN); break;
        case SDLK_HOME: push(LK_HOME); break;
        case SDLK_END: push(LK_END); break;
        case SDLK_V:
            if (ev->key.mod & SDL_KMOD_CTRL) {
                char* t = SDL_GetClipboardText();
                if (t) { push_text(t); SDL_free(t); }
            }
            break;
        }
    }
}

/* Test aids: RECVX_LOBBY_KEYS="frame:text,..." types text into the field being edited at that
   presented frame; '|' = Enter, '`' = Escape, '<' = Backspace (none of them is allowed in a field).
   RECVX_CLIPBOARD_TEST="text" puts text on the clipboard at the start. */
static void scripted(void)
{
    static const char* p;
    static int checked;
    if (!checked++) {
        const char* c = SDL_getenv("RECVX_CLIPBOARD_TEST");
        if (c) SDL_SetClipboardText(c);
        p = SDL_getenv("RECVX_LOBBY_KEYS");
    }
    while (p && *p && strtoul(p, NULL, 10) <= gs_frame_count()) {
        char* e;
        strtoul(p, &e, 10);
        if (*e++ != ':') { p = NULL; break; }
        for (; *e && *e != ','; e++)
            push(*e == '|' ? LK_ENTER : *e == '`' ? LK_ESC : *e == '<' ? LK_BACK : *e);
        p = *e == ',' ? e + 1 : e;
    }
}

/* the file dialog's answer (SDL may call it on another thread) */
static void SDLCALL file_picked(void* ud, const char* const* files, int filter)
{
    (void)ud; (void)filter;
    if (files && files[0]) SDL_snprintf(g_lobby_io.file, sizeof(g_lobby_io.file), "%s", files[0]);
    __atomic_store_n(&g_lobby_io.file_req, files && files[0] ? 3 : 4, __ATOMIC_RELEASE);
}

#ifdef RECVX_MOBILE
/* the soft keyboard for a field of kind (TGK_* + 1; 0 plain text, SDL's default), or text input without it (the grid) */
static void ime_start(SDL_Window* w, int kind, int keyboard)
{
    /* Android's EditorInfo.inputType: class TEXT 1 / NUMBER 2; variations URI 0x10, PERSON_NAME 0x60, PASSWORD 0x80; CAP_CHARACTERS 0x1000;
       NO_SUGGESTIONS 0x80000 (no composing: what the IME types is what the field gets, the characters it refuses included) */
    static const int type[] = { 0x80061 /* NAME */, 0x81001 /* JOIN: room codes in capitals */, 0x80011 /* SERVER */, 0x80081 /* PW */, 0x2 /* DIGITS */ };
    SDL_PropertiesID p = 0;
    bool ok;
    if (kind > 0 && kind <= 5) { p = SDL_CreateProperties(); SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER, type[kind - 1]); }
#ifdef RECVX_IOS   /* (SDL's own properties) */
    {
        static const int ios[] = { SDL_TEXTINPUT_TYPE_TEXT_NAME, SDL_TEXTINPUT_TYPE_TEXT, SDL_TEXTINPUT_TYPE_TEXT, SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE, SDL_TEXTINPUT_TYPE_NUMBER };
        if (!p) p = SDL_CreateProperties();
        if (kind > 0 && kind <= 5) SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_TYPE_NUMBER, ios[kind - 1]);
        SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, kind == 2 ? SDL_CAPITALIZE_LETTERS : SDL_CAPITALIZE_NONE);
        SDL_SetBooleanProperty(p, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
        SDL_SetBooleanProperty(p, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, false);
    }
#endif
    SDL_StopTextInput(w);
    if (!keyboard) SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    ok = SDL_StartTextInputWithProperties(w, p);
    SDL_ResetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD);
    if (p) SDL_DestroyProperties(p);
    g_lobby_io.ime_state = ok ? keyboard : -1;
}
#endif

void lobby_io_frame(void* window)
{
    static int started;
    int on = g_lobby_io.text_on;
#ifdef RECVX_MOBILE
    int req = on == started && on ? __atomic_exchange_n(&g_lobby_io.ime_req, 0, __ATOMIC_ACQ_REL) : 0;
    if (on != started || req) {
        if (on) ime_start((SDL_Window*)window, g_lobby_io.text_kind, req != 2); else SDL_StopTextInput((SDL_Window*)window);
        started = on;
    } else if (on && g_lobby_io.ime_state == 1 && !SDL_TextInputActive((SDL_Window*)window)) g_lobby_io.ime_state = 0;   /* Back closed it (SDL stopped text input) */
#else
    if (on != started) {
        if (on) SDL_StartTextInput((SDL_Window*)window); else SDL_StopTextInput((SDL_Window*)window);
        started = on;
    }
#endif
    if (__atomic_load_n(&g_lobby_io.clip_req, __ATOMIC_ACQUIRE)) {
        SDL_SetClipboardText(g_lobby_io.clip);
        g_lobby_io.clip_req = 0;
    }
    if (__atomic_load_n(&g_lobby_io.paste_req, __ATOMIC_ACQUIRE) == 1) {   /* (a longer text is cut; its reader then reports the wrong length) */
        char* t = SDL_GetClipboardText();
        SDL_snprintf(g_lobby_io.paste, sizeof(g_lobby_io.paste), "%s", t ? t : "");
        SDL_free(t);
        __atomic_store_n(&g_lobby_io.paste_req, 2, __ATOMIC_RELEASE);
    }
    if (__atomic_load_n(&g_lobby_io.file_req, __ATOMIC_ACQUIRE) == 1) {   /* a disc image (the IMPORT screen) */
        static SDL_DialogFileFilter filters[2] = { { NULL, NULL }, { "All files", "*" } };
        const char* test = SDL_getenv("RECVX_FILE_DIALOG_TEST");   /* test aid: this file is chosen, no dialog */
        g_lobby_io.file_req = 2;
        filters[0].name = import_filter_name(g_lobby_io.file_src);
        filters[0].pattern = import_filter_pattern(g_lobby_io.file_src);
#ifdef RECVX_MOBILE
        if (g_lobby_io.file_src == LOBBY_FILE_ZIP) filters[0].name = "BioRand pack (*.zip)", filters[0].pattern = "zip";   /* (Import BioRand Pack) */
#endif
        if (test) { const char* f[2] = { test, NULL }; file_picked(NULL, test[0] ? f : NULL, 0); }
        else SDL_ShowOpenFileDialog(file_picked, NULL, (SDL_Window*)window, filters, 2, g_lobby_io.file[0] ? g_lobby_io.file : NULL, false);
    }
    scripted();
}

/* ---------------------------------------------------------------- saves (lobby.h) */
int save_native(void) { return g_config.save_system == 0; }

const char* save_native_dir(void)
{
    static char dir[1100];
    if (!dir[0]) {
        snprintf(dir, sizeof(dir), "%s/saves", g_config.save_dir);
        if (!SDL_GetPathInfo(dir, NULL)) {   /* the first native start: the memory card's saves come along (copies) */
            int n;
            SDL_CreateDirectory(dir);
            n = savestore_import_card(g_config.save_dir, dir);
            if (n) host_log("saves: native save files in %s; copied %d memory card save%s (card0 keeps them)\n", dir, n, n == 1 ? "" : "s");
            else host_log("saves: native save files in %s\n", dir);
        }
    }
    return dir;
}

int save_import_card(void)
{
    const char* dir = save_native_dir();
    int n = savestore_import_card(g_config.save_dir, dir);
    host_log("saves: imported %d memory card save%s into %s (the card keeps them)\n", n, n == 1 ? "" : "s", dir);
    return n;
}

/* the cards' slots: card 1's 0..14, card 2's 15..29 (lobby.h) */
#define CARD_SLOTS 30
static void card_path(char* p, int n, int slot) { SDL_snprintf(p, n, "%s/card%d/BASLUS-20184/SAVEDATA-%02d", g_config.save_dir, slot / 15, slot % 15); }

/* native: the file of save number slot + 1 */
static int native_path(char* p, int n, int slot)
{
    char file[256];
    if (slot < 0 || slot >= 999999999 || !savestore_find(save_native_dir(), slot + 1, file, sizeof(file))) return 0;
    SDL_snprintf(p, n, "%s/%s", save_native_dir(), file);
    return 1;
}

int lobby_save_list(LobbySave** out)
{
    LobbySave* l;
    int i, n;
    *out = NULL;
    if (save_native()) {
        SaveEntry* e;
        n = savestore_list(save_native_dir(), &e);   /* sorted, at most SAVESTORE_MAX */
        int k = 0;
        if (n && (l = malloc(sizeof(*l) * n))) {
            for (i = 0; i < n; i++)
                if (!k || l[k - 1].slot != e[i].number - 1) {   /* two files of one number: the first */
                    l[k].slot = e[i].number - 1;
                    memcpy(l[k].file, e[i].file, sizeof(l[k].file));
                    k++;
                }
            *out = l;
        }
        free(e);
        return k;
    }
    if (!(l = malloc(sizeof(*l) * CARD_SLOTS))) return 0;
    for (i = 0; i < CARD_SLOTS; i++) { l[i].slot = i; l[i].file[0] = 0; }   /* lobby_read_listed reads the slot */
    *out = l;
    return CARD_SLOTS;
}

static int loadable(int ok, const unsigned char* region)
{
    const char* bad = ok ? coop_save_valid(region) : NULL;
    if (bad) host_log("saves: a save refused: %s\n", bad);
    return ok && !bad;
}

int lobby_read_listed(const LobbySave* s, unsigned char* out)
{
    char p[1400];
    if (!save_native()) return lobby_read_save(s->slot, out);
    SDL_snprintf(p, sizeof(p), "%s/%s", save_native_dir(), s->file);
    return loadable(savestore_read(p, out), out);
}

int lobby_read_save(int slot, unsigned char* out)
{
    char p[1200];
    FILE* f;
    unsigned int sum = 0, ck;
    int i, n;
    if (save_native()) return loadable(native_path(p, sizeof(p), slot) && savestore_read(p, out), out);   /* a folder scan: lists read lobby_read_listed */
    if (slot < 0 || slot >= CARD_SLOTS) return 0;
    card_path(p, sizeof(p), slot);
    if (!(f = pc_fopen(p, "rb"))) return 0;
    n = (int)fread(out, 1, LOBBY_SAVE_BYTES, f);
    fclose(f);
    if (n != LOBBY_SAVE_BYTES) return 0;
    for (i = 0; i < LOBBY_SAVE_BYTES - 4; i++) sum += out[i];   /* MemoryCardGetSum */
    memcpy(&ck, out + LOBBY_SAVE_BYTES - 4, 4);
    return loadable(ck == sum && (out[0] | out[1] | out[2] | out[3]), out);   /* an empty slot is all zero */
}

int lobby_write_save(int slot, const void* region, int size)
{
    unsigned char b[LOBBY_SAVE_BYTES] = { 0 };
    unsigned int sum = 0;
    char p[1200];
    FILE* f;
    int i, ok;
    if (slot < 0 || slot > (save_native() ? 999999998 : CARD_SLOTS - 1) || size != LOBBY_SAVE_BYTES - 4) return 0;
    memcpy(b, region, size);
    for (i = 0; i < size; i++) sum += b[i];
    memcpy(b + size, &sum, 4);
    if (save_native()) {
        char file[256];
        return savestore_write(save_native_dir(), slot + 1, b, savestore_find(save_native_dir(), slot + 1, file, sizeof(file)) ? file : NULL) != 0;
    }
    SDL_snprintf(p, sizeof(p), "%s/card%d/BASLUS-20184", g_config.save_dir, slot / 15);
    SDL_CreateDirectory(p);
    card_path(p, sizeof(p), slot);
    if (!(f = pc_fopen(p, "wb"))) return 0;
    ok = fwrite(b, 1, sizeof(b), f) == sizeof(b);
    fclose(f);
    return ok;
}

/* co-op: the partners' saved items that go with save `slot` (docs/COOP.md "Saved partner
   inventories"): <save_dir>/coop-partners-nn.bin (nn the slot, card 2's 15..29), outside the card directories (the game lists them);
   native: <save_dir>/saves/NNN.coop-partners.bin */
static int partners_path(char* p, int n, int slot)
{
    if (save_native()) {
        if (slot < 0 || slot >= 999999999) return 0;
        SDL_snprintf(p, n, "%s/" SAVE_PARTNERS_FMT, save_native_dir(), slot + 1);
        return 1;
    }
    if (slot < 0 || slot >= CARD_SLOTS) return 0;
    SDL_snprintf(p, n, "%s/coop-partners-%02d.bin", g_config.save_dir, slot);
    return 1;
}

int lobby_read_partners(int slot, void* buf, int cap)
{
    char p[1200];
    FILE* f;
    int n;
    if (!partners_path(p, sizeof(p), slot)) return 0;
    if (!(f = pc_fopen(p, "rb"))) return 0;
    n = (int)fread(buf, 1, cap, f);
    fclose(f);
    return n;
}

typedef struct { const void* b; int n; } Blob;
static int put_blob(FILE* f, void* ud) { const Blob* x = ud; return fwrite(x->b, 1, x->n, f) == (size_t)x->n ? 0 : -1; }

int lobby_write_partners(int slot, const void* buf, int n)
{
    char p[1200];
    Blob x = { buf, n };
    if (!partners_path(p, sizeof(p), slot)) return 0;
    if (n <= 0) { SDL_RemovePath(p); return 1; }   /* none: no stale file next to a new save */
    return pc_save_file(p, "wb", put_blob, &x) == 0;
}

void lobby_settings_changed(void) { settings_save_later(); }   /* the main thread writes recvx.ini */

const char* coop_shown(const char* text)
{
    static __thread char ring[4][512];
    static __thread int k;
    char join[sizeof(g_coop.join)], srv[sizeof(g_coop.server)];
    const char* hosts[] = { join, NULL };
    const char* keep[] = { srv, NULL };   /* the co-op server's name is public: never masked (a numeric one is) */
    if (!g_coop.hide_ip || !text) return text;
    memcpy(join, (const void*)g_coop.join, sizeof(join));   /* another thread may be editing them: bounded copies */
    memcpy(srv, (const void*)g_coop.server, sizeof(srv));
    join[sizeof(join) - 1] = srv[sizeof(srv) - 1] = 0;
    k = (k + 1) & 3;
    return net_mask_addrs(text, hosts, keep, ring[k], sizeof(ring[k]));
}
