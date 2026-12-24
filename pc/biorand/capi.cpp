// capi.h: the module's entry points over the core (core/) and the CVX layer (cvx/). Every C++ exception stops here.
// The only clock of the generator is here (the log's timings); decision code never sees one (ctest biorand_lint).
#include "capi.h"

#include "core/brn_config.h"
#include "core/classic_randomizer.h"
#include "core/rng.h"
#include "cvx/disc.h"
#include "cvx/mod_writer.h"
#include "cvx/rooms.h"
#include "cvx/spoiler.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

#ifndef RECVX_VERSION
#define RECVX_VERSION "?"
#endif

namespace
{
    const char kVersion[] = BRN_GENERATOR_VERSION;   // (capi.h: bumped whenever any decision or file of a run can change)

    const char kDefinition[] = {
#include "brn_options.inc"
    };
    const char kMap[] = {
#include "cvx_map.inc"
    };

    struct Def   // the option definition, loaded per call (small; no state shared between threads)
    {
        BrnDef d{};
        bool ok = false;
        Def()
        {
            char err[160];
            ok = !brn_def_load(&d, kDefinition, sizeof(kDefinition) - 1, err, sizeof(err));
        }
        ~Def() { brn_def_free(&d); }
    };

    struct Tree
    {
        BjNode* n = nullptr;
        ~Tree() { bj_free(n); }
    };

    uint64_t NowMs()
    {
        return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // json (a configuration, or a profile holding one) -> values and canonical text; false: not JSON
    bool Normalize(const Def& def, const char* json, int* v, std::string& canon)
    {
        char err[160];
        if (!def.ok || brn_profile_read(&def.d, json, strlen(json), v, nullptr, 0, nullptr, 0, nullptr, err, sizeof(err)))
            return false;
        std::string buf(BRN_CFG_MAX, '\0');
        int n = brn_cfg_write(&def.d, v, &buf[0], buf.size());
        if (n < 0)
            return false;
        canon.assign(buf.data(), (size_t)n);
        return true;
    }

    // data/cvx_map.json, parsed (GenFailure: it does not load)
    void LoadMap(Tree& map)
    {
        char err[160];
        if (!(map.n = bj_parse(kMap, sizeof(kMap) - 1, err, sizeof(err))))
            throw brn::GenFailure(std::string("the map data does not load: ") + err);
    }

    // the pipeline on a canonical configuration: decisions into mod, everything into log
    void Decide(uint32_t seed, const Def& def, const int* v, const BjNode* map, brn::GenLog& log, brn::ModBuilder& mod, const brn::GenHooks& hooks)
    {
        const BjNode* rooms = bj_get(map, "rooms");
        int doors = 0, items = 0;
        for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
        {
            const BjNode *d = bj_get(r, "doors"), *i = bj_get(r, "items");
            doors += d ? d->n : 0;
            items += i ? i->n : 0;
        }
        log.Section("map");
        log.Linef("map: data/cvx_map.json, %d rooms, %d doors, %d item places, hash %016llx", rooms ? rooms->n : 0, doors, items,
                  (unsigned long long)brn::Mix64(brn::Hash64(kMap, sizeof(kMap) - 1)));
        brn::GenInput in;
        in.Seed = seed;
        in.Def = &def.d;
        in.Values = v;
        in.Map = map;
        brn::ClassicRandomizer(in, log, mod, hooks).Run();
    }

    // mod.ini [run]: the run's options of the port's own randomizers (host/modpack.h; brn.c enemy_opts, the cast, the
    // voices, the enemies' rates and whether the run says who looks like whom), so the game reads no run.json
    std::string RunOptions(const Def& def, const int* v)
    {
        std::string s = "cast = 0\nappearance = 0\n";   // (the player's own switches: here every character's row says it)
        static const char* const keys[][2] = {{"enemies/random", "enemies"}, {"enemies/selection", "enemies_selection"},
                                              {"enemies/extra", "enemies_extra"}, {"cast/monsters", "cast_monsters"},
                                              {"voices/random", "voices"}};
        // enemies/rate/<name> by the game's kind (glue/enemyopt_glue.c kinds[], v1: variants[])
        static const char* const rates[][2] = {{"zombie", "1"}, {"cerberus", "4"}, {"bandersnatch", "9"}, {"hunter", "5.0"},
                                               {"sweeper", "5.1"}, {"blackwidow", "3"}, {"anatomist", "26"}, {"tyrant", "19"},
                                               {"giantblackwidow", "23"}, {"bat", "7"}, {"spotter", "11"}, {"mutatedsteve", "v1"}};
        for (auto& k : keys)
        {
            int i = brn_def_find(&def.d, k[0]);
            if (i < 0)
                continue;
            const BrnItem& it = def.d.item[i];
            std::string t;
            if (it.type == BRN_SWITCH)
                t = v[i] ? "1" : "0";
            else
            {
                char b[64];
                brn_cfg_text(&it, v[i], b, sizeof(b));
                for (char* c = b; *c; c++)
                    *c = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
                t = b;
            }
            s += std::string(k[1]) + " = " + t + "\n";
        }
        int sel = brn_def_find(&def.d, "enemies/selection");
        if (sel < 0 || v[sel] != 2)   // (Custom)
            return s;
        s += "enemy_rates =";
        for (auto& k : rates)
        {
            int i = brn_def_find(&def.d, (std::string("enemies/rate/") + k[0]).c_str());
            if (i >= 0)
                s += std::string(" ") + k[1] + ":" + std::to_string(v[i]);   // (0..10 in steps of 1: the index)
        }
        return s + "\n";
    }

    void Header(brn::GenLog& log, uint32_t seed, uint64_t id, const std::string& canon)
    {
        log.Line("Native BioRand generation log (docs/BIORAND_INGAME.md \"Native BioRand\")");
        log.Linef("generator %s (recvx-enhanced-port %s)", kVersion, RECVX_VERSION);
        log.Linef("seed %u, run id %s", seed, brn::Hex64(id).c_str());
        log.Line("config " + canon);
    }

    void Progress(void* ud, int stage)
    {
        if (ud)
            __atomic_store_n(&((BrnProgress*)ud)->stage, stage, __ATOMIC_RELEASE);
    }

    int Finish(BrnProgress* p, int result, const std::string& msg)
    {
        if (p)
        {
            snprintf(p->msg, sizeof(p->msg), "%s", msg.c_str());
            __atomic_store_n(&p->result, result, __ATOMIC_RELEASE);
            __atomic_store_n(&p->done, 1, __ATOMIC_RELEASE);
        }
        return result;
    }

    // a failed run: the reason into the log, the log into failed-<id>/ (once the id is known)
    int Failed(BrnProgress* p, brn::ModWriter* w, brn::GenLog& log, int result, const std::string& why, uint64_t t0)
    {
        log.Line("result: failed: " + why);
        log.Timing("all", NowMs() - t0);
        try
        {
            if (w)
                w->Failed(log.Text());
        }
        catch (...)   // (called from a catch block: a disc that is gone must not end the game)
        {
        }
        return Finish(p, result, why);
    }
}

extern "C" {

BRN_EXPORT int brn_api_version(void) { return BRN_API_VERSION; }
BRN_EXPORT const char* brn_generator_version(void) { return kVersion; }

BRN_EXPORT int brn_config_normalize(const char* json, char* out, int cap)
{
    try
    {
        Def def;
        int v[BRN_ITEMS];
        std::string canon;
        if (!json || !Normalize(def, json, v, canon) || cap <= 0 || canon.size() >= (size_t)cap)
            return -1;
        memcpy(out, canon.c_str(), canon.size() + 1);
        return (int)canon.size();
    }
    catch (...)
    {
        return -1;
    }
}

BRN_EXPORT uint64_t brn_run_id(uint32_t seed, const char* canonical)
{
    return brn::HashName(0, {"cvx-native", kVersion, seed, canonical ? canonical : ""});
}

BRN_EXPORT int brn_decisions(uint32_t seed, const char* config, char* out, int cap)
{
    try
    {
        Def def;
        int v[BRN_ITEMS];
        std::string canon;
        if (!config || !Normalize(def, config, v, canon))
            return -1;
        brn::GenLog log;
        brn::ModBuilder mod;
        Tree map;
        LoadMap(map);
        Decide(seed, def, v, map.n, log, mod, {});
        std::string s = mod.RunJson(kVersion, seed, brn_run_id(seed, canon.c_str()), canon);
        if (cap <= 0 || s.size() >= (size_t)cap)
            return -1;
        memcpy(out, s.c_str(), s.size() + 1);
        return (int)s.size();
    }
    catch (...)
    {
        return -1;
    }
}

BRN_EXPORT int brn_generate(uint32_t seed, const char* config, BrnRead rd, void* ctx, const char* runs_dir, BrnProgress* p,
                            const volatile int* cancel)
{
    brn::GenLog log;
    std::unique_ptr<brn::ModWriter> w;
    uint64_t t0 = NowMs();
    try
    {
        Def def;
        int v[BRN_ITEMS];
        std::string canon;
        Progress(p, BRN_ST_START);
        if (!config || !runs_dir || !rd || !Normalize(def, config, v, canon))
            return Finish(p, BRN_ERR_CONFIG, "The options are not readable (not a JSON object).");
        uint64_t id = brn_run_id(seed, canon.c_str());
        Header(log, seed, id, canon);
        if (brn::ModWriter::Exists(runs_dir, id))
        {
            std::error_code ec;   // (the newest again for brn_prune_runs)
            auto ini = std::filesystem::u8path(std::string(runs_dir) + "/" + brn::Hex64(id) + "/mod.ini");
            std::filesystem::last_write_time(ini, std::filesystem::file_time_type::clock::now(), ec);
            return Finish(p, BRN_EXISTS, std::string(runs_dir) + "/" + brn::Hex64(id));
        }
        w.reset(new brn::ModWriter(runs_dir, id));

        brn::GenHooks hooks;
        hooks.NowMs = NowMs;
        hooks.Cancel = cancel;
        hooks.Progress = Progress;
        hooks.Ud = p;
        Progress(p, BRN_ST_DISC);
        log.Section("disc");
        brn::DiscId disc = brn::CheckDisc(brn::Disc{rd, ctx}, log);
        brn::ModBuilder mod;
        Tree map;
        LoadMap(map);
        Decide(seed, def, v, map.n, log, mod, hooks);

        auto check = [&] {
            if (cancel && __atomic_load_n(cancel, __ATOMIC_ACQUIRE))
                throw brn::Cancelled();
        };
        check();
        Progress(p, BRN_ST_WRITE);
        log.Section("write");
        std::string seeds;
        for (const char* k : {"appearance", "cast", "enemies", "voices"})
            seeds += std::string(k) + "_seed = " + mod.Decisions().at(std::string("seeds/") + k) + "\n";
        seeds += RunOptions(def, v) + mod.LookLines;
        w->Begin();
        uint64_t t1 = NowMs();
        brn::WriteRooms(brn::Disc{rd, ctx}, map.n, mod, log, *w, check);
        log.Timing("rooms", NowMs() - t1);
        w->File("run.json", mod.RunJson(kVersion, seed, id, canon));
        w->File("spoiler.txt", brn::SpoilerLog(mod, map.n, seed, kVersion));   // (F8 and the door map read it: spoiler.c)
        w->File("hints.html", brn::HintSheet(mod, map.n, seed, kVersion));
        if (mod.LugersRounds)   // (the Gold Lugers' rounds at their pickup: sub1.c GetItem, biorand_glue.c pc_pickup_rounds)
            seeds += "gold_lugers = " + std::to_string(mod.LugersRounds) + "\n";
        if (!mod.LockLines.empty())   // (the doors the game locks: pc/glue/doorlock_glue.c)
        {
            seeds += "[locks]\n";
            for (const std::string& l : mod.LockLines)
                seeds += l + "\n";
        }
        w->File("mod.ini", w->ModIni(seed, id, kVersion, disc, seeds));
        log.Line("into " + w->Folder());
        log.Timing("all", NowMs() - t0);
        log.Line("result: ok");
        w->File("generation.log", log.Text());
        w->Commit();
        return Finish(p, BRN_OK, w->Folder());
    }
    catch (const brn::Cancelled&)
    {
        if (w)
            w->Abort();
        return Finish(p, BRN_CANCELLED, "Cancelled.");
    }
    catch (const brn::DiscFailure& e)
    {
        return Failed(p, w.get(), log, BRN_ERR_DISC, e.what(), t0);
    }
    catch (const brn::WriteFailure& e)
    {
        return Failed(p, w.get(), log, BRN_ERR_WRITE, e.what(), t0);
    }
    catch (const std::exception& e)
    {
        return Failed(p, w.get(), log, BRN_ERR_GEN, e.what(), t0);
    }
    catch (...)
    {
        return Failed(p, w.get(), log, BRN_ERR_GEN, "Internal error.", t0);
    }
}

BRN_EXPORT int brn_prune_runs(const char* runs_dir, int keep, const char* keep_ids)
{
    try
    {
        return runs_dir ? brn::PruneRuns(runs_dir, keep, keep_ids ? keep_ids : "") : 0;
    }
    catch (...)
    {
        return 0;
    }
}
}
