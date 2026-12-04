/* Resident Evil: The Darkside Chronicles (Wii, SBDE08; docs/IMPORT_DARKSIDE.md): the user's RVZ disc image. The same
   engine and formats as The Umbrella Chronicles (rvz.c, uc.c): Data/chara/<KEY>.arc is a U8 archive with <KEY>.brres
   (MDL0 version 11), the sounds are Data/sound/bsrsound.brsar and its streams. Here what differs: the disc, its
   characters and their table. */
#include "import.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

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
