// recvx-biorand: native BioRand without the game (docs/BIORAND_INGAME.md "Native BioRand"). The same generator the game
// loads (capi.h), over the same disc reader (pc_disc_*: an ISO or a CHD):
//   recvx-biorand --iso IMAGE --seed N [--config FILE] --out RUNS_DIR
// writes the run into RUNS_DIR/<run id>/ (the game's is <mods>/biorand-runs) and prints that folder.
//   recvx-biorand --export-profile FILE [--config FILE] [--name TEXT] [--description TEXT] [--seed N]
// writes the options as a profile (brn_config.h brn_profile_write; the game's own export) and prints its size, and with a
// seed that run's code. --config takes a profile, too.
// Exit codes: 0 generated (or already there), 2 usage, 3 the config, 4 the disc, 5 generation failed, 6 cannot write.
// A failure's generation.log is in RUNS_DIR/failed-<run id>/.
#include "../capi.h"
#include "../core/brn_config.h"
#include "../../src/host/fileio.h"
#include "../../src/import/chd.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

static const char kDefinition[] = {
#include "brn_options.inc"
};

static int64_t Read(void* ctx, const char* name, int64_t off, void* buf, int64_t n)
{
    return pc_disc_file((FILE*)ctx, name, off, buf, n);
}

static int Usage()
{
    fprintf(stderr, "usage: recvx-biorand --iso IMAGE --seed N [--config FILE] --out RUNS_DIR\n"
                    "       recvx-biorand --export-profile FILE [--config FILE] [--name TEXT] [--description TEXT] [--seed N]\n"
                    "  IMAGE: the NTSC-U disc (SLUS-20184) as .iso or .chd; FILE: a profile or a JSON options object (default: all defaults)\n");
    return 2;
}

static int Export(const std::string& cfg, const char* path, const char* name, const char* desc, const char* seed_s, uint32_t seed)
{
    auto d = std::make_unique<BrnDef>();
    char err[160], n0[BRN_NAME_MAX], d0[BRN_DESC_MAX], code[BRN_CODE_MAX];
    int v[BRN_ITEMS];
    BrnCounts got{};
    if (brn_def_load(d.get(), kDefinition, sizeof(kDefinition) - 1, err, sizeof(err))
        || brn_profile_read(d.get(), cfg.data(), cfg.size(), v, n0, sizeof(n0), d0, sizeof(d0), &got, err, sizeof(err)))
    {
        fprintf(stderr, "recvx-biorand: the options are not readable: %s\n", err);
        return 3;
    }
    std::string out(BRN_PROFILE_MAX, '\0');
    int len = brn_profile_write(d.get(), v, name ? name : n0, desc ? desc : d0, &out[0], out.size());
    FILE* f = len > 0 ? pc_fopen(path, "wb") : nullptr;
    bool ok = f && fwrite(out.data(), 1, (size_t)len, f) == (size_t)len;
    if (f && fclose(f))
        ok = false;
    if (!ok)
        fprintf(stderr, "recvx-biorand: cannot write %s\n", path);
    else
        printf("%s: %d bytes (read: %d ignored, %d missing)\n", path, len, got.ignored, got.missing);
    if (ok && seed_s && brn_code_write(d.get(), seed, v, brn_generator_version(), code, sizeof(code)) > 0)
        printf("run code (%d letters): %s\n", (int)strlen(code), code);
    brn_def_free(d.get());
    return ok ? 0 : 6;
}

int main(int argc, char** argv)
{
    argv = pc_utf8_argv(argc, argv);   // (Windows: UTF-8 paths)
    const char *iso = nullptr, *seed_s = nullptr, *cfg_path = nullptr, *out = nullptr, *profile = nullptr, *name = nullptr, *desc = nullptr;
    for (int i = 1; i + 1 < argc; i += 2)
    {
        if (!strcmp(argv[i], "--iso")) iso = argv[i + 1];
        else if (!strcmp(argv[i], "--seed")) seed_s = argv[i + 1];
        else if (!strcmp(argv[i], "--config")) cfg_path = argv[i + 1];
        else if (!strcmp(argv[i], "--out")) out = argv[i + 1];
        else if (!strcmp(argv[i], "--export-profile")) profile = argv[i + 1];
        else if (!strcmp(argv[i], "--name")) name = argv[i + 1];
        else if (!strcmp(argv[i], "--description")) desc = argv[i + 1];
        else return Usage();
    }
    char* end = nullptr;
    unsigned long long seed = seed_s ? strtoull(seed_s, &end, 10) : 0;
    if (argc < 2 || argc % 2 == 0 || (profile ? iso || out : !iso || !seed_s || !out || name || desc)
        || (seed_s && (!*seed_s || *end || *seed_s == '-' || seed > 0xFFFFFFFFull)))
        return Usage();

    std::string cfg = "{}";
    if (cfg_path)
    {
        FILE* f = pc_fopen(cfg_path, "rb");
        if (!f)
        {
            fprintf(stderr, "recvx-biorand: cannot read %s\n", cfg_path);
            return 3;
        }
        cfg.clear();
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && cfg.size() < (1 << 20))
            cfg.append(buf, n);
        fclose(f);
    }

    if (profile)
        return Export(cfg, profile, name, desc, seed_s, (uint32_t)seed);

    char err[256] = "";
    FILE* disc = pc_disc_open(iso, err, sizeof(err));   // (NULL: generation fails at the disc check, with its log)
    if (!disc)
        fprintf(stderr, "recvx-biorand: %s: %s\n", iso, err);
    BrnProgress p{};
    int r = brn_generate((uint32_t)seed, cfg.c_str(), Read, disc, out, &p, nullptr);
    if (disc)
        pc_disc_close(disc);
    if (r == BRN_OK || r == BRN_EXISTS)
    {
        printf("%s%s\n", p.msg, r == BRN_EXISTS ? " (already generated)" : "");
        return 0;
    }
    fprintf(stderr, "recvx-biorand: %s\n", p.msg);
    return r == BRN_ERR_CONFIG ? 3 : r == BRN_ERR_DISC ? 4 : r == BRN_ERR_WRITE ? 6 : 5;
}
