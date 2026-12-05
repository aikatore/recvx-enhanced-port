/* Resident Evil: The Darkside Chronicles: its voice lines for "Randomize Voice Lines" (docs/IMPORT_DARKSIDE.md "Voice lines"; the
   game side as Umbrella Chronicles': host/voices.c, glue/cast_glue.c). The same engine and formats as Umbrella Chronicles: read by
   uc_voice.c (wii_voice_extract) from the user's RVZ image at import time, written to <import dir>/darkside/: voice/<n>.adx,
   voices.txt, voices_text.txt (the user's own disc data, never in the repository).

   The lines: the stream sounds VO_... of Data/sound/bsrsound.brsar (3533, 3529 of them on the disc; 385 as vo_... in lower case),
   DSP-ADPCM mono. The grunts: the waves of the banks CV01 .. CV05 (sequenced sounds CV1xx .. CV5xx, a bank each) and the people's
   NP06, NP08. Who says a line is in its id: VO_<story>0<chapter><speaker><nnn>, the speaker a digit per story (1 Leon, 2 Claire;
   2 Claire, 3 Steve, 4 Chris; 0 Leon, 5 Krauser; 6 the chapter's companion; 7 others, 8 announcements). Checked on the disc's
   English subtitles: no line of a speaker digit calls its own speaker by name, and the Japanese subtitles' sentence endings
   (female, male) never contradict it. The others (7) are a suggestion by the chapter's cast and the Japanese ending ("weak": not
   used in the game until checked in the voice tool). */
#include "import.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

static const char* const banks[] = { "CV01", "CV02", "CV03", "CV04", "CV05", "NP06", "NP08", NULL };
/* the banks' speakers: in the chapters of whose sound groups they are (CV01: the first and third story's, Leon's; CV02: the first
   and second's, Claire's; CV03 the second's but its last, Steve's; CV04 only its last, Chris's; CV05 the third's, Krauser's); the
   people's banks a suggestion (NP06 the first story's chapters with Sherry; NP08 the third's with Manuela) */
static const char* const bank_who[] = { "Leon", "Claire", "Steve", "Chris", "Krauser", "Sherry", "Manuela" };

/* the speaker digit's, by story ('1'..'3'), chapter and digit; NULL another (7, 8, ...) */
static const char* digit_who(char s, char c, char k)
{
    if (s == '1') return k == '1' ? "Leon" : k == '2' ? "Claire" : k == '6' ? (c == '4' ? "Ada" : "Sherry") : NULL;
    if (s == '2') return k == '2' ? "Claire" : k == '3' ? "Steve" : k == '4' ? "Chris" : NULL;
    if (s == '3') return k == '0' ? "Leon" : k == '5' ? "Krauser" : k == '6' ? "Manuela" : NULL;
    return NULL;
}
/* the others (digit 7) who speak in a chapter (story, chapter), the likeliest first; none: the radio, announcements, people
   without a voice of their own here */
static const struct { char ch[4]; const char* who[3]; } others[] = {
    { "102", { "Marvin" } }, { "103", { "Sherry", "Annette" } }, { "105", { "Annette" } }, { "106", { "Annette" } },
    { "202", { "Alfred" } }, { "203", { "Alfred", "Alexia" } }, { "204", { "Alfred", "Alexia", "Wesker" } }, { "205", { "Alfred" } },
    { "206", { "Alfred" } }, { "207", { "Alexia" } }, { "302", { "Javier" } }, { "303", { "Javier" } }, { "304", { "Javier" } },
    { "305", { "Javier" } },
};
static int female(const char* nm)
{
    static const char* const f[] = { "Claire", "Ada", "Sherry", "Annette", "Alexia", "Manuela" };
    for (int i = 0; i < 6; i++) if (!strcmp(nm, f[i])) return 1;
    return 0;
}
/* the Japanese subtitle's speaker: 1 a woman's sentence ending (wa, wa yo, wa ne, no yo, kashira, atashi), 2 a man's (ze, zo, ore,
   boku), 0 neither or both (Leon's and Claire's lines on the disc: never the other's) */
static int jp_sex(const char* t)
{
#define WA "\xE3\x82\x8F"
#define NOYO "\xE3\x81\xAE\xE3\x82\x88"
    static const char* const f[] = { WA "\xEF\xBC\x81", WA "\xEF\xBC\x9F", WA "\xE2\x80\xA6", WA "\xE3\x80\x82", WA "\xE3\x82\x88", WA "\xE3\x81\xAD",
        NOYO "\xEF\xBC\x81", NOYO "\xE3\x80\x82", NOYO "\xE3\x81\xAD", "\xE3\x81\x8B\xE3\x81\x97\xE3\x82\x89", "\xE3\x81\x82\xE3\x81\x9F\xE3\x81\x97" };   /* (wa!,
        wa?, wa..., wa., wa yo, wa ne, no yo!, no yo., no yo ne, kashira, atashi; not "no you": "it seems") */
    static const char* const m[] = { "\xE3\x81\x9C", "\xE3\x81\x9E", "\xE4\xBF\xBA", "\xE3\x82\xAA\xE3\x83\xAC", "\xE5\x83\x95" };   /* (ze, zo, ore, ore, boku) */
    size_t n = strlen(t);
    int a = (n >= 3 && !memcmp(t + n - 3, WA, 3)) || (n >= 6 && !memcmp(t + n - 6, NOYO, 6)), b = 0;   /* (wa, no yo at the end) */
    for (int i = 0; i < (int)(sizeof f / sizeof f[0]); i++) a |= strstr(t, f[i]) != NULL;
    for (int i = 0; i < (int)(sizeof m / sizeof m[0]); i++) b |= strstr(t, m[i]) != NULL;
    return a == b ? 0 : a ? 1 : 2;
#undef WA
#undef NOYO
}
/* a public address: the Japanese in its polite form (kudasai; masu, mashita at the end), which the people here don't speak in */
static int jp_polite(const char* t)
{
    size_t n = strlen(t);
    while (n >= 3 && (!memcmp(t + n - 3, "\xE3\x80\x82", 3) || !memcmp(t + n - 3, "\xEF\xBC\x81", 3) || t[n - 1] == ' ')) n -= t[n - 1] == ' ' ? 1 : 3;   /* (. ! ) */
    return strstr(t, "\xE3\x81\x8F\xE3\x81\xA0\xE3\x81\x95\xE3\x81\x84") || (n >= 6 && !memcmp(t + n - 6, "\xE3\x81\xBE\xE3\x81\x99", 6)) ||
           (n >= 9 && !memcmp(t + n - 9, "\xE3\x81\xBE\xE3\x81\x97\xE3\x81\x9F", 9));
}
static int has_letter(const char* t) { for (; *t; t++) if ((*t >= 'A' && *t <= 'Z') || (*t >= 'a' && *t <= 'z')) return 1; return 0; }

void dsc_voice_guess(UcVoiceLine* l, int n, int vo)
{
    for (int i = 0; i < n; i++) {
        UcVoiceLine* v = &l[i];
        const char* id = v->id;
        int k;
        v->who = "-"; v->conf = "none"; v->kind = "line"; v->pair = -1; snprintf(v->scen, sizeof v->scen, "-");
        if (i >= vo) {   /* the grunts: by their bank */
            v->who = bank_who[v->bank - 1]; v->conf = v->bank <= 5 ? "sure" : "weak"; v->kind = "grunt";
            snprintf(v->scen, sizeof v->scen, "%s", banks[v->bank - 1]);
            continue;
        }
        for (k = 3; k < 10 && id[k] >= '0' && id[k] <= '9'; k++);
        if (SDL_strncasecmp(id, "VO_", 3) || k < 10) continue;
        snprintf(v->scen, sizeof v->scen, "%.3s", id + 3);
        if (!has_letter(v->text)) v->kind = "grunt";   /* (no subtitle, "?", "-": a shout, a gasp) */
        if ((v->who = digit_who(id[3], id[5], id[6]))) { v->conf = id[6] == '6' ? "pair" : "sure"; continue; }
        v->who = "-";
        if ((id[3] == '2' && id[6] == '8') || (id[6] == '7' && jp_polite(v->alt))) { v->kind = "radio"; continue; }   /* (the island's
            announcements; the labs', the news) */
        if (id[6] != '7') continue;
        for (k = 0; k < (int)(sizeof others / sizeof others[0]); k++)
            if (!strcmp(others[k].ch, v->scen)) {   /* the chapter's first of the sex the Japanese says, else its first */
                int s = jp_sex(v->alt), j;
                for (j = 0; s && j < 3 && others[k].who[j] && female(others[k].who[j]) != (s == 1); j++);
                v->who = others[k].who[s && j < 3 && others[k].who[j] ? j : 0]; v->conf = "weak";
                break;
            }
    }
}

/* the monsters and their banks: the sounds named in each model's motion data (Data/chara/<key>.arc's <key>_SOUND.seq, the
   Tyrant's ETY1S1.arc; the zombies' EZ0S_SEQM.arc, the women's EZ0S_SEQW.arc: main.dol's enemy table gives each its own, EZD1,
   EZU1, EZU2 and EZZ1 the women's moans) and the bank of each sound in the brsar (EM73.. and EM74.. are bank EM72's) */
#define MEN "EM0111 EM0113 EM0141 EM0142 EM0161 EM0161A EM0161B"
#define WOMEN "EM0112 EM0114 EM0145 EM0146 EM0162 EM0162A EM0162B"
static const WiiMonster monsters[] = {
    { "EZD1", "EM01", MEN }, { "EZU", "EM01", MEN }, { "EZZ1", "EM01", MEN }, { "EZ", "EM01", WOMEN }, { "EFZ", "EM01", WOMEN },
    { "EMZ", "EM01", WOMEN }, { "EGZ", "EM01", WOMEN }, { "EHT", "EM05", NULL }, { "ELK", "EM08", NULL }, { "EIV", "EM09", NULL },
    { "ETY1", "EM40", NULL }, { "EGF1", "EM63", NULL }, { "EGF2", "EM64", NULL }, { "EGF3", "EM64 EM65 EM66", NULL },
    { "EAX1", "EM72", NULL }, { NULL, NULL, NULL } };

int dsc_voice_extract(RvzDisc* disc, const char* outdir)
{
    static const WiiVoices dsc = { "darkside", "Data/sound/bsrsound.brsar", "Data/message/mes_us.txtres", "Data/message/mes_jp.txtres",
        "# recvx Darkside Chronicles voice lines 1: n | source id | speaker guess | sure/pair/guess/weak/none | ms | line/grunt/radio/npc | scenario",
        banks, 200, dsc_voice_guess, monsters, "# recvx Darkside Chronicles monster sounds 1: n | sound | idle/attack/pain/threat | ms; model | key | files" };
    return wii_voice_extract(disc, outdir, &dsc);
}
