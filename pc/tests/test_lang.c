/* ctest "lang": every translation of our own texts (src/host/tr_table.inc) shows with its language's game font
   (src/host/glyphs.c): no letter the font lacks (the Japanese font has the kana and only the kanji the game uses,
   the Russian one the Cyrillic letters, the European one its accents, the Arabic one the letters' joined forms, the
   Korean one the Hangul syllables its fan translation uses).
   Lists the texts and letters otherwise. Arabic (in display order, lang_shape): the printf placeholders are filled
   left to right on screen, so they must come out in the English order; the other languages' formats (an English text
   with a placeholder) too, as printf takes them in order: the whole placeholder but its flags and width (a "%.4s" or
   "%lu" read as "%s" or "%u" would read the wrong argument). The co-op messages formatted into fixed buffers
   (coop.h COOP_MSG_MAX), and the menus' texts formatted into TR_TEXT_MAX buffers (lang.h), fit in every language with their
   longest arguments; tr_snprintf cuts at a whole character. */
#include "../src/host/lang.h"
#include "../src/host/coop.h"
#include <stdio.h>
#include <string.h>

typedef struct TrRow { const char* en; const char* t[LANG_COUNT - 1]; } TrRow;
static const TrRow rows[] = {
#include "../src/host/tr_table.inc"
};

static const char* const codes[LANG_COUNT] = { "en", "fr", "de", "es", "ja", "ru", "tr", "pt-BR", "ar", "ko", "it" };
int g_lang;                                        /* (lang_glue.c) */
int lang_installed(int l) { return l >= 0 && l < LANG_COUNT; }

/* the printf placeholders of s, in order, without their flags and width ("%d", "%-5.4s", "%*lu": "d.4s*lu"; %% not) */
static void conversions(const char* s, char* out, int n)
{
    int k = 0;
    for (; *s && k < n - 8; s++) {
        int k0 = k;
        if (*s != '%') continue;
        s++;
        while (*s && strchr("-+ #0", *s)) s++;
        while (*s && strchr("0123456789*", *s)) { if (*s == '*') out[k++] = '*'; s++; }   /* (width: a '*' takes an argument) */
        if (*s == '.') do out[k++] = *s++; while (*s && strchr("0123456789*", *s) && k < n - 8);
        while (*s && strchr("hlLqjzt", *s) && k < n - 4) out[k++] = *s++;
        if (*s && strchr("diouxXeEfFgGaAcspn", *s)) out[k++] = *s;   /* (a "%" in a sentence, "100% keeps": none) */
        else k = k0;
        if (!*s) break;
    }
    out[k] = 0;
}

/* the longest translation of en (bytes, as tr() gives it: Arabic shaped) */
static size_t longest(const char* en)
{
    size_t m = 0;
    for (g_lang = 0; g_lang < LANG_COUNT; g_lang++) if (strlen(tr(en)) > m) m = strlen(tr(en));
    g_lang = 0;
    return m;
}

static int check(const char* got, const char* want, const char* what)
{
    if (!strcmp(got, want)) return 0;
    printf("%s: \"%s\", expected \"%s\"\n", what, got, want);
    return 1;
}

int main(void)
{
    static char sh[4096];
    int bad = 0;
    for (int l = 1; l < LANG_COUNT; l++)
        for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
            char miss[256], a[128], b[128];
            const char* t = rows[i].t[l - 1];
            if (!t || !*t) continue;
            lang_missing(l, t, miss, sizeof(miss));
            if (miss[0]) { printf("%s: [%s] %s\n    (%s)\n", codes[l], miss, t, rows[i].en); bad++; }
            conversions(rows[i].en, a, sizeof(a));   /* (printf takes them in order: every language's for a format;
                                                        Arabic's for every text, as before) */
            if (l != LANG_AR && !a[0]) continue;
            conversions(l == LANG_AR ? lang_shape(t, sh, sizeof(sh)) : t, b, sizeof(b));
            if (strcmp(a, b)) { printf("%s: placeholders %s, the English %s: %s\n    (%s)\n", codes[l], b, a, t, rows[i].en); bad++; }
        }
    if (bad) printf("%d translations use letters their game font lacks or other placeholders: reword them (docs/LANGUAGES.md \"Letters\")\n", bad);
    {
        char c[32];
        conversions("%-5.4s %*lu %% 100% keeps %03d", c, sizeof(c));
        bad += check(c, ".4s*lud", "conversions()");
    }
    /* the shaping and the display order (glyphs.c lang_shape): joined forms, lam-alef, the line reversed, Latin and
       placeholders left to right, brackets mirrored, lines kept in order */
    bad += check(lang_shape("\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9", sh, sizeof(sh)),   /* العربية (lang.c lang_names) */
                 "\xEF\xBA\x94\xEF\xBB\xB4\xEF\xBA\x91\xEF\xBA\xAE\xEF\xBB\x8C\xEF\xBB\x9F\xEF\xBA\x8D", "lang_shape(al-arabiyya)");
    bad += check(lang_shape("\xD9\x84\xD8\xA7 F1 (%d)", sh, sizeof(sh)), "F1 (%d) \xEF\xBB\xBB", "lang_shape(la F1 (%d))");   /* لا */
    bad += check(lang_shape("\xD9\x85\xD9\x86 %d x %d\n\xD9\x84\xD8\xA7", sh, sizeof(sh)), "%d x %d \xEF\xBB\xA6\xEF\xBB\xA3\n\xEF\xBB\xBB", "lang_shape(two lines)");   /* من, لا */
    bad += check(lang_shape("English (%s) stays", sh, sizeof(sh)), "English (%s) stays", "lang_shape(no Arabic)");
    {   /* Korean: the Hangul cells (한국어, lang.c lang_names), the look-alikes of the US codes (A, ?, the choice cursor),
           a US code without one (/: the US font's, cell -1); Italian: its accents in the European font */
        static const struct { int l; const char* s; int code, cell; unsigned ch; } g[] = {
            { LANG_KO, "\xED\x95\x9C", LANG_JA_BASE + 499, 499, 0xD55C },   /* 한 */
            { LANG_KO, "\xEC\x96\xB4", LANG_JA_BASE + 258, 258, 0xC5B4 },     /* 어 */
            { LANG_KO, "A", 33, 0, 'A' }, { LANG_KO, "?", 31, 227, '?' }, { LANG_KO, "/", 15, -1, '/' },
            { LANG_JA, "/", 15, 215, '/' }, { LANG_IT, "\xC3\xAC", 125, 125, 0xEC }, { LANG_IT, "\xC3\xB2", 129, 129, 0xF2 },
        };
        char m[64];
        for (size_t i = 0; i < sizeof(g) / sizeof(g[0]); i++) {
            const char* s = g[i].s;
            int c = lang_glyph(g[i].l, &s);
            if (c != g[i].code || lang_cell(g[i].l, c) != g[i].cell || lang_char(g[i].l, c) != g[i].ch) {
                printf("%s \"%s\": code %d cell %d char %X, expected %d %d %X\n", codes[g[i].l], g[i].s, c, lang_cell(g[i].l, c),
                       lang_char(g[i].l, c), g[i].code, g[i].cell, g[i].ch);
                bad++;
            }
        }
        lang_missing(LANG_KO, "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4", m, sizeof(m));
        bad += check(m, "", "Korean letters of the language's name");
        lang_missing(LANG_IT, "Italiano \xC3\xA0\xC3\xA8\xC3\xA9\xC3\xAC\xC3\xB2\xC3\xB9\xC3\x88", m, sizeof(m));
        bad += check(m, "", "Italian letters");
    }
    {   /* European subtitles over a movie, played as bhControlMessage does (a page is set, then counted down each game
           frame, kept to the movie by lang_frame): every page ends within a frame of its European time, also when game
           frames are lost (every 9th; two seconds at once in the longest page), and nothing adds up */
        static const int wait[] = { 120, 48, 603, 17, 2, 2, 5, 1, 13, 2090, 7, 25 };
        for (int lost = 0; lost < 2; lost++) {
            int now = 3, eu = 0;
            for (size_t i = 0; i < sizeof(wait) / sizeof(wait[0]); i++) {
                int tim, k = 0;
                double end;
                eu += wait[i] + 1;
                tim = lang_eu_wait(3, eu, now);
                for (;; k++) {   /* game frames until the next page is set */
                    int over = tim == 0;
                    if (!over) tim--;
                    now += lost && k == 500 ? 60 : lost && now % 9 == 0 ? 2 : 1;
                    if (over) break;
                    if (tim > 1) tim = lang_eu_wait(3, eu, now);
                }
                end = (now - 3) * 1001 / 30000.0 - eu / 25.0;
                if (end < -0.034 || end > (lost ? 0.1 : 0.034)) { printf("subtitle page %d%s ends %.3f s off\n", (int)i, lost ? " (lost frames)" : "", end); bad++; }
            }
        }
    }
    /* wrapping Japanese: after a kana or kanji, not before a closing mark; never in Latin or Hangul words */
    bad += check(lang_cjk_break(0xE3, "\xE3\x81\x82") ? "1" : "0", "1", "lang_cjk_break(kana, kana)");                 /* あ */
    bad += check(lang_cjk_break(0xE3, "\xE3\x80\x82") ? "1" : "0", "0", "lang_cjk_break(kana, full stop)");           /* 。 */
    bad += check(lang_cjk_break('a', "b") || lang_cjk_break(0xEA, "\xEA\xB0\x80") ? "1" : "0", "0", "lang_cjk_break(Latin, Hangul)");
    /* tr() reads the table from the executable's copy of the file (src/host/tr.c): the same rows as compiled here */
    tr_init();
    for (g_lang = 1; g_lang < LANG_COUNT; g_lang++)
        for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
            const char* t = rows[i].t[g_lang - 1];
            const char* want = t && *t ? t : rows[i].en;
            if (g_lang == LANG_AR && t && *t) want = lang_shape(t, sh, sizeof(sh));
            if (strcmp(tr(rows[i].en), want)) { printf("%s: tr(\"%s\") is \"%s\", the table says \"%s\"\n", codes[g_lang], rows[i].en, tr(rows[i].en), want); bad++; }
        }
    /* the co-op messages (coop_glue.c) in COOP_MSG_MAX with their longest arguments: a seed %u (10 digits), a name
       (COOP_NAME_MAX - 1 bytes or "Your partner"), the join address (127), the translated reasons */
    {
        static const char* const bad_state[] = { "incompatible save data", "room unavailable", "invalid weapon data",
                                                 "invalid item data", "invalid event item data" };   /* (coop_glue.c blob_valid) */
        size_t name = longest("Your partner"), reason = 0;
        for (size_t i = 0; i < sizeof(bad_state) / sizeof(bad_state[0]); i++) if (longest(bad_state[i]) > reason) reason = longest(bad_state[i]);
        if (name < COOP_NAME_MAX - 1) name = COOP_NAME_MAX - 1;
        const struct { const char* en; size_t args; } msg[] = {
            { "Generate the host's BioRand seed %u on a PC and import it here (Import BioRand Pack), or ask them to turn BioRand off.", 10 },
            { "BioRand games do not match. Generate the host's seed and options, or ask them to turn BioRand off.", 0 },
            { "BioRand seed %u differs. Match the host's options and BioRand version, or ask them to turn BioRand off.", 10 },
            { "Generate the host's BioRand seed %u, or ask them to turn BioRand off.", 10 },
            { "The host plays BioRand seed %u, which Android cannot generate. Make the pack on a PC "
              "(COPY THE HOST'S SEED), import it here (Import BioRand Pack) and join again.", 10 },
            { "%s plays on Android and cannot generate BioRand packs. Generate the pack on a PC and import it on the "
              "Android device (Import BioRand Pack), seed %u.", name + 10 },
            { "Cannot find host %s%s. Check the address and connection.", 127 + longest(" (lookup timed out)") },
            { "Cannot load the host's game (%s). Disconnected.", reason },
        };
        for (size_t i = 0; i < sizeof(msg) / sizeof(msg[0]); i++) {
            int found = 0;
            for (size_t r = 0; r < sizeof(rows) / sizeof(rows[0]); r++) found |= !strcmp(rows[r].en, msg[i].en);
            if (!found) { printf("no row \"%s\" (keep this list as coop_glue.c has it)\n", msg[i].en); bad++; }
            if (longest(msg[i].en) + msg[i].args >= COOP_MSG_MAX) {
                printf("\"%s\": %zu bytes with its arguments in some language, its buffer COOP_MSG_MAX %d\n", msg[i].en,
                       longest(msg[i].en) + msg[i].args, COOP_MSG_MAX);
                bad++;
            }
        }
    }
    {   /* texts formatted into TR_TEXT_MAX buffers (lang.h) with their longest arguments: a number %d 11 bytes, %.1f 24,
           a co-op name COOP_NAME_MAX - 1, a path 260; keep this list as the sources have it */
        static const char* const back[] = { "withdraw the request", "take back the offer", "decline the request", "leave" };   /* (trade_glue.c) */
        size_t bw = 0;
        for (size_t i = 0; i < sizeof(back) / sizeof(back[0]); i++) if (longest(back[i]) > bw) bw = longest(back[i]);
        const struct { const char* en; size_t args; } txt[] = {
            { "Size %d%%. Drag to move, pinch to resize.", 11 },                                                          /* touch_glue.c */
            { "Confirm: offer item, then ready. On %s's side: request item. Cancel: %s", COOP_NAME_MAX - 1 + bw },          /* trade_glue.c */
            { "Not enough disk space to generate. BioRand needs about %d GB free in the mods folder while it runs; "
              "%.1f GB are free.", 11 + 24 },                                                                             /* biorand_menu.c */
            { "Disk space is low: %.1f GB free in the mods folder. BioRand needs about %d GB while it runs. "
              "Generate anyway?", 24 + 11 },
            { "Cannot read the disc image: it must be an RVZ image (Dolphin): %s", 260 },                                  /* rvz.c */
        };
        for (size_t i = 0; i < sizeof(txt) / sizeof(txt[0]); i++) {
            int found = 0;
            for (size_t r = 0; r < sizeof(rows) / sizeof(rows[0]); r++) found |= !strcmp(rows[r].en, txt[i].en);
            if (!found) { printf("no row \"%s\"\n", txt[i].en); bad++; }
            if (longest(txt[i].en) + txt[i].args >= TR_TEXT_MAX) {
                printf("\"%s\": %zu bytes with its arguments in some language, its buffer TR_TEXT_MAX %d\n", txt[i].en,
                       longest(txt[i].en) + txt[i].args, TR_TEXT_MAX);
                bad++;
            }
        }
    }
    {   /* a cut text ends at a whole character */
        char b[8];
        tr_snprintf(b, 6, "%s", "ab\xE3\x81\x82\xE3\x81\x82");   /* abあ + あ cut whole */
        bad += check(b, "ab\xE3\x81\x82", "tr_snprintf(6, ab + 2 kana)");
        tr_snprintf(b, 5, "%s", "ab\xE3\x81\x82");   /* あ cut in two: gone */
        bad += check(b, "ab", "tr_snprintf(5, ab + kana)");
        tr_snprintf(b, 4, "%s", "a\xD0\x96\xD0\x96");   /* aЖ fits exactly */
        bad += check(b, "a\xD0\x96", "tr_snprintf(4, a + 2 Cyrillic)");
        tr_snprintf(b, 8, "%u", 42u);
        bad += check(b, "42", "tr_snprintf(no cut)");
    }
    return bad != 0;
}
