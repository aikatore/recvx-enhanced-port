/* ctest "modpack": mod packs (src/host/modpack.c). mod.ini parsing: sections, behaviours, [mod] and [run] fields, case,
   comments, a BOM, CRLF, malformed lines (counted and skipped), overlong values cut; the BioRand legacy defaults. Then a
   pack folder in a temp dir: no folder, a folder without mod.ini (the defaults), a hand-made mod.ini with [behaviours]
   only; behaviours only while the game plays the pack; the ignore list. Argument: a writable temp dir. */
#include "../src/host/modpack.h"
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void host_log(const char* fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); }

static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)

static int on;
static int playing(void) { return on; }

static int parse(const char* t, ModIni* m) { return modini_parse(t, strlen(t), m); }

static void write_file(const char* path, const char* text)
{
    FILE* f = fopen(path, "wb");
    if (!f) { printf("FAIL: cannot write %s\n", path); bad++; return; }
    fputs(text, f);
    fclose(f);
}

int main(int argc, char** argv)
{
    ModIni m;
    /* the plan's example (docs/modding/README.md "Mod packs") */
    CHECK(parse("\xEF\xBB\xBF[mod]\r\nname = BioRand 1234567\r\nkind = biorand            ; informational only\r\n"
                "disc = SLUS-20184 6c2f\r\n\r\n[behaviours]               ; all default 0\r\nrifle_ammo_stack = 1\r\n"
                "nosferatu_cure = 1\r\nbox_key_items = 1\r\nscript_weapon_skip = 1\r\nstart_kit = 1\r\n\r\n"
                "[run]\r\ngenerator = 1.0.0+abc1234\r\nseed = 1234567\r\nid = 9f3a0c1d22e4b7aa\r\nconfig = run.json\r\n"
                "[locks]\r\n1000:3 = side 470\r\n", &m) == 0);
    CHECK(m.behaviours == (BH_RIFLE_STACK | BH_NOSFERATU | BH_BOX_KEYS | BH_ARMS_SKIP | BH_START_KIT));
    CHECK(!strcmp(m.name, "BioRand 1234567") && !strcmp(m.kind, "biorand") && !strcmp(m.disc, "SLUS-20184 6c2f"));
    CHECK(!strcmp(m.generator, "1.0.0+abc1234") && !strcmp(m.config, "run.json"));
    CHECK(m.run && m.seed == 1234567u && m.id == 0x9f3a0c1d22e4b7aaull);
    /* defaults 0, case, a later 0 clears, unknown sections and keys skipped, '#' comments */
    CHECK(parse("# a comment\n[BEHAVIOURS]\nRifle_Ammo_Stack=1\nbox_key_items = 1\nbox_key_items = 0\nfuture_patch = 1\n[future]\nx = y\n", &m) == 0);
    CHECK(m.behaviours == BH_RIFLE_STACK && !m.run && !m.name[0]);
    /* malformed: a line before any section, no '=', no key, a bad value, a broken section header (its lines skipped),
       a bad seed and id; the good lines still count */
    CHECK(parse("loose = 1\n[behaviours]\nnosferatu_cure\n= 1\nstart_kit = yes\nstart_kit = 1\n[mod\nname = x\n"
                "[run]\nseed = -1\nseed = 12x\nseed = 4294967296\nid = zz\nid = 00000000000000001\n", &m) == 10);
    CHECK(m.behaviours == BH_START_KIT && !m.name[0] && !m.run);
    CHECK(parse("[run]\nseed = 4294967295\nid = FFFFFFFFFFFFFFFF\n", &m) == 0 && m.seed == 4294967295u && m.id == ~0ull);
    /* the Gold Lugers' rounds (native BioRand M6): 1..255, else malformed and 0 */
    CHECK(parse("[run]\ngold_lugers = 14\n", &m) == 0 && m.gold_lugers == 14);
    CHECK(parse("[run]\ngold_lugers = 0\ngold_lugers = 256\ngold_lugers = x\n", &m) == 3 && m.gold_lugers == 0);
    /* an overlong line is malformed; an overlong value is cut */
    {
        static char t[2048];
        char v[600];
        memset(v, 'a', sizeof(v) - 1);
        v[sizeof(v) - 1] = 0;
        snprintf(t, sizeof(t), "[mod]\nname = %.400s\nkind = %s\n[behaviours]\nstart_kit = 1", v, v);
        CHECK(parse(t, &m) == 1 && strlen(m.name) == sizeof(m.name) - 1 && m.behaviours == BH_START_KIT);
    }
    CHECK(modini_parse("", 0, &m) == 0 && !m.behaviours);
    CHECK(modini_parse("[behaviours]\nstart_kit = 1\0garbage", sizeof("[behaviours]\nstart_kit = 1\0garbage") - 1, &m) == 0 && m.behaviours == BH_START_KIT);

    /* the folder */
    if (argc > 1) {
        char dir[1024], path[1100];
        snprintf(dir, sizeof(dir), "%s/pack", argv[1]);
        SDL_CreateDirectory(argv[1]);
        SDL_CreateDirectory(dir);
        snprintf(path, sizeof(path), "%s/mod.ini", dir);
        SDL_RemovePath(path);
        pack_select(NULL, NULL, NULL);
        CHECK(!pack_path() && !pack_dir() && !pack_behaviour(BH_RIFLE_STACK) && pack_serves("ADV.AFS/2"));
        /* no mod.ini: the defaults (BioRand's legacy ones as in biorand.c) */
        pack_select(dir, "[mod]\nignore = ADV.AFS/2\n[behaviours]\nrifle_ammo_stack = 1\nnosferatu_cure = 1\nbox_key_items = 1\n"
                         "script_weapon_skip = 1\nstart_kit = 1\n", playing);
        on = 0;
        CHECK(pack_path() && !strcmp(pack_path(), dir) && !pack_dir() && !pack_behaviour(BH_RIFLE_STACK));
        on = 1;
        CHECK(pack_dir() && pack_behaviour(BH_RIFLE_STACK) && pack_behaviour(BH_NOSFERATU) && pack_behaviour(BH_BOX_KEYS) &&
              pack_behaviour(BH_ARMS_SKIP) && pack_behaviour(BH_START_KIT));
        CHECK(!pack_serves("ADV.AFS/2") && !pack_serves("adv.afs/2") && pack_serves("ADV.AFS/20") && pack_serves("SYSTEM.AFS/10"));
        /* a hand-made pack with [behaviours] only: its own, not the defaults; the title picture served */
        write_file(path, "[behaviours]\nbox_key_items = 1\nstart_kit = 1\n");
        pack_select(dir, "[behaviours]\nrifle_ammo_stack = 1\n", playing);
        CHECK(pack_behaviour(BH_BOX_KEYS) && pack_behaviour(BH_START_KIT) && !pack_behaviour(BH_RIFLE_STACK) &&
              !pack_behaviour(BH_NOSFERATU) && !pack_behaviour(BH_ARMS_SKIP) && pack_serves("ADV.AFS/2"));
        on = 0;
        CHECK(!pack_behaviour(BH_BOX_KEYS));
        /* an ignore list */
        write_file(path, "[mod]\nname = test\nignore = ADV.AFS/2, RM_1000.RDX\tSYSTEM.AFS/11\n");
        pack_select(dir, NULL, playing);
        CHECK(!strcmp(pack_ini()->name, "test") && !pack_serves("rm_1000.rdx") && !pack_serves("SYSTEM.AFS/11") &&
              !pack_serves("ADV.AFS/2") && pack_serves("SYSTEM.AFS/1") && pack_serves("RM_1000.RD"));
        SDL_RemovePath(path);
        SDL_RemovePath(dir);
    }
    printf("%s\n", bad ? "FAILED" : "modpack: all checks passed");
    return bad != 0;
}
