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
    CHECK(parse("[run]\nrooms_size = 8589934592\n", &m) == 0 && m.rooms_size == 8589934592ull);
    CHECK(parse("[run]\nrooms_size = -1\nrooms_size = 5x\nrooms_size =\n", &m) == 3 && m.rooms_size == 0);
    /* M9: the run's seeds and options of the port's randomizers */
    CHECK(parse("[run]\nseed = 5\n", &m) == 0 && m.have_seed == 0 && m.opt[RUN_ENEMIES] == -1 && m.opt[RUN_EXTRA] == -1);
    CHECK(parse("[run]\nappearance_seed = 1\ncast_seed = 2\nenemies_seed = 2147483647\nvoices_seed = 4\nenemies = 1\ncast = 0\n"
                "voices = 1\nappearance = 1\nenemies_selection = custom\nenemies_extra = 8\n", &m) == 0);
    CHECK(m.have_seed == 15 && m.seed_of[RUN_APPEARANCE] == 1 && m.seed_of[RUN_CAST] == 2 && m.seed_of[RUN_ENEMIES] == 0x7FFFFFFF && m.seed_of[RUN_VOICES] == 4);
    CHECK(m.opt[RUN_ENEMIES] == 1 && m.opt[RUN_CAST] == 0 && m.opt[RUN_VOICES] == 1 && m.opt[RUN_APPEARANCE] == 1 && m.opt[RUN_SELECTION] == 2 && m.opt[RUN_EXTRA] == 8);
    CHECK(parse("[run]\nenemies_selection = MILD\n", &m) == 0 && m.opt[RUN_SELECTION] == 0);
    CHECK(parse("[run]\ncast_seed = 2147483648\nenemies_seed = -1\nvoices_seed =\nenemies = 2\nenemies_selection = odd\nenemies_extra = 9\n", &m) == 6);
    CHECK(m.have_seed == 0 && m.opt[RUN_ENEMIES] == -1 && m.opt[RUN_SELECTION] == -1 && m.opt[RUN_EXTRA] == -1);
    CHECK(parse("[run]\nlook_seed = 3\n", &m) == 0 && m.have_seed == 0);   /* (an unknown seed: skipped as newer) */
    /* who looks like whom (biorand/core/brn_looks.h; the game's brn.c brn_look) */
    CHECK(!brn_looks_any(&m.looks) && !m.look[BRN_ROLE_PLAYER] && !m.look[BRN_ROLE_WESKER]);
    CHECK(parse("[run]\nseed = 7\nlooks_seed = 9\nlooks_each = 1\nlook_player = umbrella/jill-stars\nlook_steve = original\n", &m) == 0);
    CHECK(m.seed == 7 && m.looks.seed == 9 && m.looks_each == 1 && brn_looks_any(&m.looks));
    CHECK(m.look[BRN_ROLE_PLAYER] == brn_look_num("umbrella/jill-stars") && m.look[BRN_ROLE_STEVE] == BRN_DRAW_ORIGINAL &&
          m.look[BRN_ROLE_WESKER] == BRN_DRAW_DEFAULT);
    CHECK(parse("[run]\nlook_player = umbrella/nobody\nlook_steve =\npool_wesker = xyz\nlooks_unique = 7\n", &m) == 4 &&
          !m.look[BRN_ROLE_PLAYER] && !m.look[BRN_ROLE_STEVE] && !m.look[BRN_ROLE_WESKER]);
    /* the enemies: whether the run says how they look, and the "Custom" rates */
    CHECK(m.opt[RUN_MONSTERS] == -1 && !m.enemy_rates[0]);
    CHECK(parse("[run]\ncast_monsters = 0\nenemy_rates = 1:5 5.0:2 v1:1\nlook_zombie = cvx/steve\n", &m) == 0 && m.opt[RUN_MONSTERS] == 0 &&
          !strcmp(m.enemy_rates, "1:5 5.0:2 v1:1") && m.look[BRN_ROLE_ENEMY] == brn_look_num("cvx/steve"));
    CHECK(parse("[run]\ncast_monsters = 2\nenemy_rates = 1:5 %n\n", &m) == 2 && m.opt[RUN_MONSTERS] == -1 && !m.enemy_rates[0]);
    /* [locks] (native BioRand M7: pc/glue/doorlock_glue.c): the four kinds, hex rooms, bad lines counted and skipped */
    CHECK(m.nlocks == 0);
    CHECK(parse("[locks]\n1000:3 = side 470\n10E0:12 = key 84 463 717\n7050:0 = unlock 470\nA1F0:254 = blocked\n1040:1 = key 67 464 0\n", &m) == 0);
    CHECK(m.nlocks == 5 && m.locks[0].rdt == 0x1000 && m.locks[0].trig == 3 && m.locks[0].kind == LK_SIDE && m.locks[0].flag == 470);
    CHECK(m.locks[1].rdt == 0x10E0 && m.locks[1].trig == 12 && m.locks[1].kind == LK_KEY && m.locks[1].item == 84 && m.locks[1].flag == 463 &&
          m.locks[1].hold == 717);
    CHECK(m.locks[2].kind == LK_UNLOCK && m.locks[3].rdt == 0xA1F0 && m.locks[3].trig == 254 && m.locks[3].kind == LK_BLOCKED && m.locks[4].hold == 0);
    CHECK(parse("[locks]\n1000 = side 470\n100:3 = side 470\n1000:255 = side 470\n1000:3 = side 0\n1000:3 = side 1024\n1000:3 = side\n"
                "1000:3 = blocked 5\n1000:3 = key 0 463 0\n1000:3 = key 84 463\n1000:3 = key 84 463 0 1\n1000:3 = open 470\n0FFF:3 = side 470\n"
                "1000:-3 = side 470\n1000:3 = side +5\n1000:3 = side 4x\n1000:3 = side 470\n", &m) == 15 && m.nlocks == 1);
    {
        static char t[PACK_LOCKS * 24 + 64];
        size_t n = (size_t)snprintf(t, sizeof(t), "[locks]\n");
        for (int i = 0; i <= PACK_LOCKS; i++) n += (size_t)snprintf(t + n, sizeof(t) - n, "%04X:1 = side 500\n", 0x1000 + i);
        CHECK(parse(t, &m) == 1 && m.nlocks == PACK_LOCKS && m.locks[PACK_LOCKS - 1].rdt == 0x1000 + PACK_LOCKS - 1);
    }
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
