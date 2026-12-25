/* ctest "recommend": which recvx.ini keys a first start's detection may set (src/host/recommend.c, the marker rules) and
   the recommendation model.
   - An existing install: a file the game wrote (window_w, fixed_cam_version, coop_player_id or defaults_version in it),
     with every combination of the five touched keys present or absent: nothing may be set (it keeps exactly what it had,
     an absent key its built-in default, as before).
   - A launcher's partial file (no game-only key): exactly the touched keys it leaves out.
   - No file: all of them.
   - The model: the reference iGPU at 1080p60 gets SMAA, at 1440p144 FXAA; a weak GPU Dynamic Resolution and Adaptive
     Smoother Motion, a very weak one also no HD textures; a strong one SMAA and Display Rate; no measurement
     changes nothing; the safety nets are never taken away. Banding Reduction (`dithering`) is no touched key: it stays off
     until the player turns it on; Deband turned on is counted, so nothing else gets its share. */
#include "../src/host/recommend.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int mask_of_text(const char* text)
{
    unsigned seen = 0;
    char line[256];
    for (const char* p = text; *p;) {
        size_t n = strcspn(p, "\n");
        snprintf(line, sizeof(line), "%.*s\n", (int)n, p);
        rec_ini_line(line, &seen);
        p += n + (p[n] == '\n');
    }
    return rec_mask_of(1, seen);
}

int main(void)
{
    static const char* const ours[] = { "window_w = 1280", "fixed_cam_version = 1", "coop_player_id = 00ff", "defaults_version = 1", NULL };
    char ini[2048];
    CHECK(rec_mask_of(0, 0) == RK_ALL, "no file: every key");
    for (int combo = 0; combo < (1 << RK_N); combo++) {
        int at = snprintf(ini, sizeof(ini), "vsync = 1\nscale = 0\n");
        for (int k = 0; k < RK_N; k++) if (combo >> k & 1) at += snprintf(ini + at, sizeof(ini) - (size_t)at, "%s = %d\n", rec_keys[k], k & 1);
        CHECK(mask_of_text(ini) == (RK_ALL & ~combo), "partial file, keys %#x: mask %#x", combo, mask_of_text(ini));
        for (int o = 0; ours[o]; o++) {   /* the game's own file (an existing install): never */
            snprintf(ini + at, sizeof(ini) - (size_t)at, "%s\n", ours[o]);
            CHECK(mask_of_text(ini) == 0, "game's file (%s), keys %#x: mask %#x", ours[o], combo, mask_of_text(ini));
            ini[at] = 0;
        }
    }
    /* key names: whole keys only (anti_aliasing_x is not anti_aliasing), spaces around '=' as config.c reads them */
    CHECK(mask_of_text("anti_aliasing_x = 1\n") == RK_ALL, "a longer key is another key");
    CHECK(mask_of_text("  dyn_res=1\n") == (RK_ALL & ~RK_DYNRES), "spaces");
    for (int k = 0; k < RK_N; k++) CHECK(strcmp(rec_keys[k], "dithering"), "Banding Reduction is never recommended");
    CHECK(mask_of_text("# window_w = 1\n") == RK_ALL, "a comment is no key");

    {   /* the model */
        RecVals def = { 0, 0, 0, 0, 1 }, r;
        RecInput igpu1080 = { 0.51, 2, 60, 0, 1 }, igpu1440 = { 0.51, 3, 144, 0, 1 }, weak = { 4.0, 2, 60, 0, 1 },
                 vweak = { 40.0, 2, 60, 0, 1 }, strong = { 0.0073, 3, 144, 0, 1 }, none = { -1, 2, 60, 0, 1 };
        char why[160];
        rec_decide(&igpu1080, &def, &r, why, sizeof(why));
        CHECK(r.aa == 2 && !r.dyn_res && r.hd, "iGPU 1080p60: SMAA (%s)", why);
        rec_decide(&igpu1440, &def, &r, why, sizeof(why));
        CHECK(r.aa == 1 && !r.rate, "iGPU 1440p144: FXAA, 60 FPS rate (%s)", why);
        rec_decide(&weak, &def, &r, why, sizeof(why));
        CHECK(r.dyn_res && r.adapt && !r.aa && r.hd, "weak: dynamic resolution, adaptive (%s)", why);
        rec_decide(&vweak, &def, &r, why, sizeof(why));
        CHECK(r.dyn_res && r.adapt && !r.hd, "very weak: also no HD textures (%s)", why);
        rec_decide(&strong, &def, &r, why, sizeof(why));
        CHECK(r.aa == 2 && r.rate == 1, "strong: SMAA, Display Rate (%s)", why);
        rec_decide(&none, &def, &r, why, sizeof(why));
        CHECK(!memcmp(&r, &def, sizeof(r)), "no measurement: unchanged");
        {
            RecVals nets = { 2, 1, 1, 1, 0 };   /* safety nets on, HD off: kept */
            rec_decide(&strong, &nets, &r, NULL, 0);
            CHECK(r.adapt && r.dyn_res && !r.hd, "safety nets and HD off kept");
        }
        {
            RecInput deband = igpu1440;   /* Deband turned on by the player: its cost counts */
            deband.deband = 1;
            rec_decide(&deband, &def, &r, why, sizeof(why));
            CHECK(!r.aa, "iGPU 1440p144 with Deband: no room for FXAA (%s)", why);
        }
        {
            RecInput capped = { 0.0073, 2, 120, 60, 1 };   /* Android's first start: a 60 FPS limit on a 120 Hz display */
            rec_decide(&capped, &def, &r, NULL, 0);
            CHECK(!r.rate, "a 60 FPS limit: no Display Rate");
        }
        CHECK(rec_load(1.0, 2, 0, 0, 1, 0, 60, 0) < rec_load(1.0, 2, 2, 0, 1, 0, 60, 0), "SMAA costs");
        CHECK(rec_load(1.0, 2, 0, 0, 1, 1, 144, 0) > rec_load(1.0, 2, 0, 0, 1, 1, 144, 60), "a frame rate limit saves");
    }
    printf("%d failures\n", fails);
    return fails != 0;
}
