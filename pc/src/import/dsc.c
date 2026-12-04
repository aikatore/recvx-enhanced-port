/* Resident Evil: The Darkside Chronicles (Wii, SBDE08; docs/IMPORT_DARKSIDE.md): the user's RVZ disc image. The same
   engine and formats as The Umbrella Chronicles (rvz.c, uc.c): Data/chara/<KEY>.arc is a U8 archive with <KEY>.brres
   (MDL0 version 11), the sounds are Data/sound/bsrsound.brsar and its streams. Here what differs: the disc, its
   characters and their table. */
#include "import.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

/* the characters: Data/chara/<KEY>.arc (P*: players and cast; <KEY>RE.arc are the rail view's arms, not listed) */
static const UcChar chars[] = {
    { "PCL1", "Claire Redfield", "Costume 1", 1 }, { "PCL2", "Claire Redfield", "Costume 2", 1 }, { "PCL3", "Claire Redfield", "Costume 3", 1 },
    { "PCL4", "Claire Redfield", "Costume 4", 1 }, { "PCL5", "Claire Redfield", "Costume 5", 1 },
    { "PLO1", "Leon S. Kennedy", "Costume 1", 0 }, { "PLO2", "Leon S. Kennedy", "Costume 2", 0 }, { "PLO3", "Leon S. Kennedy", "Costume 3", 0 },
    { "PLO4", "Leon S. Kennedy", "Costume 4", 0 }, { "PLO5", "Leon S. Kennedy", "Costume 5", 0 }, { "PLO6", "Leon S. Kennedy", "Costume 6", 0 },
    { "PCR1", "Chris Redfield", "Costume 1", 0 }, { "PCR2", "Chris Redfield", "Costume 2", 0 }, { "PCR3", "Chris Redfield", "Costume 3", 0 },
    { "PKR1", "Jack Krauser", "Costume 1", 0 }, { "PKR2", "Jack Krauser", "Costume 2", 0 }, { "PKR3", "Jack Krauser", "Costume 3", 0 },
    { "PKR4", "Jack Krauser", "Costume 4", 0 },
    { "PST1", "Steve Burnside", "Costume 1", 0 }, { "PST2", "Steve Burnside", "Costume 2", 0 },
    { "PSH1", "Sherry Birkin", "Costume 1", 1 }, { "PSH2", "Sherry Birkin", "Costume 2", 1 },
    { "PAF1", "Alfred Ashford", "", 0 }, { "PAX1", "Alexia Ashford", "", 1 }, { "PAN1", "Annette Birkin", "", 1 }, { "PAD1", "Ada Wong", "", 1 },
    { "PMA1", "Manuela Hidalgo", "Costume 1", 1 }, { "PMA2", "Manuela Hidalgo", "Costume 2", 1 },
    { "PBE1", "Ben Bertolucci", "", 0 }, { "PMB1", "Marvin Branagh", "", 0 }, { "PRK1", "Robert Kendo", "", 0 }, { "PJT1", "Civilian", "", 0 },
    /* the monsters and others (IMPORT_GROUP_NPCS): humanoid, on a known skeleton (the zombies and Hunters on UC's family A, the
       Lickers on C2, G and Alexia on D). Left out: the spiders, bats, moths, plants and other shapes, EGZ1 (a tail for legs), EPR1
       (its arms reach up 6 m), EZ00 (EZA1 again); on skeletons of their own (docs/IMPORT_DARKSIDE.md "Next steps"): EHT3, EIV1,
       ETY2, ETY3, EMS1, EMS3, EBS1 */
    { "EZ01", "Zombie", "1", 0 }, { "EZA1", "Zombie", "2", 0 }, { "EZB1", "Zombie", "3", 0 }, { "EZC1", "Zombie", "4", 0 }, { "EZD1", "Zombie", "5", 0 },
    { "EZE1", "Zombie", "6", 0 }, { "EZF1", "Zombie", "7", 0 }, { "EZG1", "Zombie", "8", 0 }, { "EZH1", "Zombie", "9", 0 }, { "EZI1", "Zombie", "10", 0 },
    { "EZJ1", "Zombie", "11", 0 }, { "EZK1", "Zombie", "12", 0 }, { "EZL1", "Zombie", "13", 0 }, { "EZM1", "Zombie", "14", 0 }, { "EZN1", "Zombie", "15", 0 },
    { "EZO1", "Zombie", "16", 0 }, { "EZP1", "Zombie", "17", 0 }, { "EZQ1", "Zombie", "18", 0 }, { "EZR1", "Zombie", "19", 0 }, { "EZS1", "Zombie", "20", 0 },
    { "EZT1", "Zombie", "21", 0 }, { "EZU1", "Zombie", "22", 0 }, { "EZV1", "Zombie", "23", 0 }, { "EZW1", "Zombie", "24", 0 }, { "EZX1", "Zombie", "25", 0 },
    { "EZY1", "Zombie", "26", 0 }, { "EZZ1", "Zombie", "27", 0 }, { "EFZ1", "Zombie", "28", 0 }, { "EMZ1", "Marvin Branagh", "Zombie", 0 },
    { "EHT1", "Hunter", "1", 0 }, { "EHT2", "Hunter", "2", 0 }, { "ELK1", "Licker", "1", 0 }, { "ELK2", "Licker", "2", 0 },
    { "EIV3", "Ivy", "", 0 }, { "ETY1", "Tyrant", "", 0 }, { "EGF1", "G", "1", 0 }, { "EGF2", "G", "2", 0 }, { "EGF3", "G", "3", 0 },
    { "EAX1", "Alexia Ashford", "Transformed", 1 },
};
/* the weapons in the hands (uc.c: on a hand's bones and flat, by their textures): the handguns WHG*, the rifle WRF0 and Alfred's
   (PAF1_WEPON, _SCOPE, _LASER), Krauser's SOCOM, the knives (blades also by their length), Ada's and Annette's pistols */
static const char* const held[] = { "WHG", "WRF", "WSG", "WMG", "knife", "gun", "socom", "itm0", "grog", "WEPON", "SCOPE", "LASER", NULL };
static const UcGame dsc_game = { chars, (int)(sizeof(chars) / sizeof(chars[0])), 0x00C00000u, "mabuta", 30.4f, held, 1 };

int dsc_extract(const char* rvz, const char* outdir, int what, ImportItem* items, int max, int* count)
{
    *count = 0;
    RvzDisc* d = dsc_open(rvz);
    if (!d) return -1;
    int fails = uc_convert_all(&dsc_game, d, outdir, what, items, max, count);
    if (what & IMPORT_VOICES) dsc_voice_extract(d, outdir);   /* (its failures logged: not the models') */
    rvz_close(d);
    return fails;
}

RvzDisc* dsc_open(const char* rvz)
{
    return rvz_open_id(rvz, "SBDE08", "Use a US Resident Evil: The Darkside Chronicles disc image (SBDE08).");
}

/* the character archives Data/chara/<KEY>.arc (the top folder, not MotionTask/ or enemy_param/): their keys */
typedef struct Keys { char (*k)[16]; int n, max; } Keys;
static void chara_key(const char* path, uint32_t size, void* ud)
{
    Keys* s = ud;
    const char* nm = path + 11;   /* (after "Data/chara/") */
    size_t l = strlen(nm);
    (void)size;
    if (s->n < s->max && !strchr(nm, '/') && l > 4 && l - 4 < 16 && !SDL_strcasecmp(nm + l - 4, ".arc")) snprintf(s->k[s->n++], 16, "%.*s", (int)(l - 4), nm);
}
int dsc_chara_list(RvzDisc* d, char (*keys)[16], int max)
{
    Keys s = { keys, 0, max };
    rvz_list(d, "Data/chara/", chara_key, &s);
    return s.n;
}
