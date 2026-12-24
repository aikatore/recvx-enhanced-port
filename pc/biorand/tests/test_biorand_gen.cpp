// ctest biorand_golden: native BioRand's generator without a disc (docs/BIORAND_INGAME.md "Native BioRand").
//  - golden: seed + configuration -> run.json, digested; the same digest on every platform CI builds proves the same
//    decisions everywhere (plan §3.6). A deliberate change of any decision changes it: bump the generator version
//    (capi.cpp kVersion) and the digest below in the same commit, and say so.
//  - configurations normalize to one canonical text; the run id follows seed, config and version
//  - a failing stage is retried with its reason logged, and fails the run after MaxAttempts
//  - the route finder under the generator: each softlock check's steps logged; out of steps a failed attempt (retried),
//    never an accepted route; no time limit (a slow clock changes nothing), a cancel cancels
//  - brn_generate over a made-up disc (its room archive holds one room, a small room 0/0; the runs keep the items as they
//    are, so only the start inventory changes a room): the folder (mod.ini with its behaviours, run.json = brn_decisions,
//    generation.log, RM_0000.RDX with the start inventory's block at its entry script's head and every offset behind it
//    moved), "already generated", cancel (nothing left), a wrong disc (failed-<id>/generation.log), pruning
#include "../capi.h"
#include "../core/classic_randomizer.h"
#include "../core/rng.h"
#include "../cvx/disc.h"
#include "../cvx/rooms.h"
#include "pc_parse.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
static int fails;
#define CHECK(c) ((c) ? (void)0 : (void)(fails++, printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c)))

static const uint64_t kGolden = 0x63541ff3447b6f1bull;   // all cases' run.json, digested in order (printed on a mismatch)

static std::string Slurp(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static std::string Decisions(uint32_t seed, const char* cfg)
{
    std::vector<char> out(1 << 17);
    int n = brn_decisions(seed, cfg, out.data(), (int)out.size());
    return n < 0 ? std::string() : std::string(out.data(), (size_t)n);
}

static std::string Value(const std::string& json, const char* key)   // a decision's value as written
{
    size_t a = json.find(std::string("\"") + key + "\":");
    return a == std::string::npos ? "?" : json.substr(a, json.find_first_of(",}", a) - a);
}

static std::string Canon(const char* cfg)
{
    std::vector<char> out(BRN_CFG_MAX);
    return brn_config_normalize(cfg, out.data(), (int)out.size()) < 0 ? std::string() : std::string(out.data());
}

// a made-up disc: SLUS_201.84 (or not) and an RDX_LNK.AFS of the 205 room files, all empty but room 0/0: a header, an
// empty room block, one model, the motion table, an entry script (scd0) and a frame script (scd1), one texture list
static uint32_t Rd32(const std::string& d, size_t o) { return pc_rd32((const uint8_t*)d.data() + o); }
struct FakeDisc
{
    bool exe = true;
    std::string slus = std::string(1000, 'x'), afs, room0;
    explicit FakeDisc(size_t at = 0, uint32_t bad = 0)   // (bad: a damaged word of the room file)
    {
        room0.assign(0x500, 0);
        auto put = [&](size_t o, uint32_t v) {
            for (int k = 0; k < 4; k++)
                room0[o + (size_t)k] = (char)(v >> (8 * k));
        };
        put(0, 0x41200000);   // 10.0
        put(0x10, 0x80), put(0x14, 0x470), put(0x18, 0x480), put(0x1C, 0x490), put(0x20, 0x4C0);
        put(0x470, 0x4D0);                     // the room model
        put(0x488, 0x4E0);                     // the room's motion set (no enemy records: 3 entries)
        put(0x490, 8), put(0x494, 12);         // scd0 at 0x498, scd1 at 0x49C: End each
        put(0x4C0, 1), put(0x4C4, 0x4F0);      // one texture list
        for (size_t i = 0x4D0; i < 0x500; i++)
            room0[i] = (char)i;
        if (at)
            put(at, bad);
        std::vector<uint8_t> packed(PC_PRS_PACKED(room0.size()));
        packed.resize(pc_prs_pack_literals((const uint8_t*)room0.data(), (uint32_t)room0.size(), packed.data()));
        std::string h(8 + 205 * 8, '\0');
        h[0] = 'A', h[1] = 'F', h[2] = 'S', h[4] = (char)205;
        uint32_t end = 2048 + (uint32_t)packed.size();
        for (int i = 0; i < 205; i++)
            for (int k = 0; k < 4; k++)
            {
                h[8 + (size_t)i * 8 + (size_t)k] = (char)((i ? end : 2048) >> (8 * k));
                h[12 + (size_t)i * 8 + (size_t)k] = (char)((i ? 0 : (uint32_t)packed.size()) >> (8 * k));
            }
        afs = h + std::string(2048 - h.size(), '\0') + std::string(packed.begin(), packed.end());
    }
};
static int64_t FakeRead(void* ctx, const char* name, int64_t off, void* buf, int64_t n)
{
    const FakeDisc* d = (const FakeDisc*)ctx;
    const std::string* f = !strcmp(name, "SLUS_201.84") && d->exe ? &d->slus : !strcmp(name, "RDX_LNK.AFS") ? &d->afs : nullptr;
    if (!f)
        return -1;
    if (!buf)
        return (int64_t)f->size();
    if (off < 0 || n < 0 || off + n > (int64_t)f->size())
        return -1;
    memcpy(buf, f->data() + off, (size_t)n);
    return n;
}

int main(int argc, char** argv)
{
    // golden decisions
    static const uint32_t seeds[] = {1, 2, 3, 42, 123456};
    static const char* const cfgs[] = {"{}", "{\"doors/random\":false}", "{\"locks/random\":true,\"locks/ratio\":0.5}",
                                       "{\"items/distribution/ammo/handgun\":1,\"items/distribution/health/g\":0,\"enemies/random\":true,"
                                       "\"inventory/weapons/count\":\"2\",\"inventory/max\":2}",
                                       "{\"items/random\":false,\"inventory/weapon/knife\":\"Random\"}"};
    uint64_t h = 0xCBF29CE484222325ull;
    std::string all;
    for (const char* c : cfgs)
        for (uint32_t s : seeds)
        {
            std::string j = Decisions(s, c);
            CHECK(!j.empty());
            CHECK(j == Decisions(s, c));   // (no hidden state between calls)
            h = brn::Hash64(j.data(), j.size(), h);
            char hex[20];
            snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)brn::Mix64(brn::Hash64(j.data(), j.size())));
            all += "  seed " + std::to_string(s) + " " + c + ": " + hex + "\n";
        }
    h = brn::Mix64(h);
    if (h != kGolden)
    {
        printf("FAIL golden run.json digest %016llx, expected %016llx; per case:\n%s", (unsigned long long)h, (unsigned long long)kGolden, all.c_str());
        printf("seed 1 {}: %s", Decisions(1, "{}").c_str());
        fails++;
    }

    // configurations and run ids
    std::string d = Canon("{}");
    CHECK(!d.empty() && d == Canon(d.c_str()));
    CHECK(d == Canon("\xEF\xBB\xBF{ // a user's file\n \"unknown/option\": 3, }"));
    CHECK(Canon("[1") .empty() && Canon("{\"doors/random\":false}") != d);
    CHECK(brn_run_id(1, d.c_str()) == brn_run_id(1, d.c_str()) && brn_run_id(1, d.c_str()) != brn_run_id(2, d.c_str()));
    CHECK(brn_run_id(1, d.c_str()) != brn_run_id(1, Canon("{\"doors/random\":false}").c_str()));
    CHECK(Decisions(1, "{}") == Decisions(1, d.c_str()));   // (a config and its canonical form are one run)
    CHECK(Decisions(1, "{}").find("\"seeds/enemies\":") != std::string::npos && Decisions(1, "{\"doors/random\":false}").find("\"doors\":\"vanilla\"") != std::string::npos);
    CHECK(Value(Decisions(1, "{}"), "seeds/enemies") == Value(Decisions(1, "{\"enemies/random\":true,\"doors/random\":true}"), "seeds/enemies"));   // (independent)

    // Starting Weapons: a number gives exactly that many different ones, too few ticks fewer; Random may leave either slot empty
    {
        auto two = [&](uint32_t s, const std::string& cfg) {
            std::string j = Decisions(s, cfg.c_str());
            auto item = [&](const char* slot) {
                size_t a = j.find(std::string("\"inventory/") + slot + "\":{"), p = j.find("\"item\":", a);
                return a == std::string::npos || p > j.find('}', a) ? 0 : atoi(j.c_str() + p + 7);
            };
            return std::make_pair(item("primary"), item("secondary"));
        };
        std::string none = "{", smg;
        for (const char* w : {"handgun", "glock17", "shotgun", "bowgun", "grenadelauncher", "magnum", "sniperrifle", "assaultrifle", "smg", "m1p", "rocketlauncher", "linearlauncher"})
            none += std::string("\"inventory/weapons/pool/") + w + "\":false,";
        smg = none + "\"inventory/weapons/pool/smg\":true,";   // (the last of a doubled key counts)
        int seen = 0;
        for (uint32_t s = 1; s <= 120; s++)
        {
            for (int want = 0; want < 3; want++)
            {
                std::string count = "\"inventory/weapons/count\":\"" + std::to_string(want) + "\"}";
                auto [a, b] = two(s, "{" + count);
                CHECK((a > 0) == (want > 0) && (b > 0) == (want > 1) && (!a || a != b));
                CHECK(two(s, none + count) == std::make_pair(0, 0));
                CHECK(two(s, smg + count) == std::make_pair(want ? 34 : 0, 0));
            }
            auto [a, b] = two(s, "{}");
            seen |= 1 << ((a > 0) + 2 * (b > 0));
            CHECK(!a || a != b);
        }
        CHECK(seen == 15);
        CHECK(Decisions(5, "{\"inventory/primary/none\":false,\"inventory/secondary/none\":false,\"items/hidden/keys\":true}") == Decisions(5, "{\"inventory/weapons/count\":\"2\"}"));
    }
    // every starting weapon comes loaded at the default 100% and more (the M-100P's full load was missing in the map: 0%)
    for (uint32_t s = 1; s <= 300; s++)
    {
        std::string j = Decisions(s, "{\"inventory/weapons/count\":\"2\"}");
        for (const char* slot : {"\"inventory/primary\":{", "\"inventory/secondary\":{"})
        {
            size_t a = j.find(slot), p = j.find("\"load\":", a);
            CHECK(a != std::string::npos && p < j.find('}', a) && atoi(j.c_str() + p + 7) > 0);
        }
    }
    // door rando without the item randomizer: the doors stay (no key route proves the layout finishable)
    CHECK(Value(Decisions(1, "{\"items/random\":false,\"doors/random\":true}"), "doors") == "\"doors\":\"vanilla\"");
    // a stack is never above the item's own maximum (the BOW Gas Rounds': 6), whatever the least one asked for
    {
        std::string j = Decisions(1, "{\"items/stack/min/ammo/grenadelauncher\":12}");
        CHECK(j.find("\"amount\":6,\"item\":37}") != std::string::npos && j.find("\"amount\":12,\"item\":37}") == std::string::npos);
    }

    // retries: a failed attempt is logged and retried; MaxAttempts failures fail the run
    {
        brn::GenLog log;
        brn::ModBuilder mod;
        brn::GenInput in;
        brn::GenHooks hooks;
        brn::ClassicRandomizer cr(in, log, mod, hooks);
        int calls = 0;
        cr.Attempts("test", [&](int a) {
            calls++;
            if (a < 2)
                throw brn::StageFailure("dead end " + std::to_string(a));
        });
        CHECK(calls == 3 && log.Text().find("retry: test attempt 1 failed: dead end 1\n") != std::string::npos);
        bool failed = false;
        try
        {
            cr.Attempts("never", [](int) { throw brn::StageFailure("no"); });
        }
        catch (const brn::GenFailure& e)
        {
            failed = strstr(e.what(), "never: no (20 attempts)") != nullptr;
        }
        CHECK(failed);
    }

    // the route finder: n coin doors off the start room, n coin slots in it (the final check proves every order safe)
    {
        namespace rt = biorand::routing;
        auto doors = [](int n) {
            rt::GraphBuilder b;
            auto coin = b.Key("COIN", 1, rt::KeyKind::Consumable);
            auto start = b.Room("START");
            for (int i = 0; i < n; i++)
            {
                auto room = b.Room("ROOM " + std::to_string(i));
                b.Item("SLOT " + std::to_string(i), 1, start);
                b.Item("PRIZE " + std::to_string(i), 1, room);
                b.BlockedDoor(start, room, coin);
            }
            return b.ToGraph();
        };
        brn::GenInput in;
        brn::GenHooks hooks;
        brn::GenLog log;
        brn::ModBuilder mod;
        brn::ClassicRandomizer cr(in, log, mod, hooks);
        auto route = cr.FindRoute("keys", 1, doors(6));
        CHECK(route.AllNodesVisited && log.Text().find("keys: softlock check 1: ") != std::string::npos
              && log.Text().find(" of 2000000 steps, ok\n") != std::string::npos);

        in.SolverSteps = 50;   // out of steps: this attempt fails (no accepted route), Attempts tries the next
        bool retried = false;
        try
        {
            cr.FindRoute("keys", 1, doors(6));
        }
        catch (const brn::StageFailure& e)
        {
            retried = strstr(e.what(), "ran out of its 50 steps") && log.Text().find("50 of 50 steps, out of steps") != std::string::npos;
        }
        CHECK(retried);

        static uint64_t clock;   // a made-up clock: 6 s a call
        hooks.NowMs = [] { return clock += 6000; };
        in.SolverSteps = 2000000;
        std::string why;
        try
        {
            cr.FindRoute("keys", 1, doors(14));
        }
        catch (const brn::GenFailure& e)
        {
            why = e.what();
        }
        CHECK(why.empty());   // however slow the clock, steps alone decide

        hooks.NowMs = nullptr;
        volatile int stop = 1;
        hooks.Cancel = &stop;
        bool cancelled = false;
        try
        {
            cr.FindRoute("keys", 1, doors(14));
        }
        catch (const brn::Cancelled&)
        {
            cancelled = true;
        }
        CHECK(cancelled);
    }

    // the folder from a made-up disc
    fs::path dir = argc > 1 ? fs::path(argv[1]) : fs::temp_directory_path() / "brn_gen_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    std::string runs = dir.u8string();
    FakeDisc disc;
    BrnProgress p{};
    const char* fc = "{\"items/random\":false,\"doors/random\":false}";   // (the made-up disc has no rooms but 0/0)
    std::string f = Canon(fc);
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)brn_run_id(7, f.c_str()));
    CHECK(brn_generate(7, fc, FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_OK && p.done && p.result == BRN_OK);
    fs::path run = dir / hex;
    CHECK(fs::path(p.msg) == run);
    CHECK(Slurp(run / "run.json") == Decisions(7, fc));
    std::string ini = Slurp(run / "mod.ini"), log = Slurp(run / "generation.log");
    CHECK(ini.find(std::string("\nid = ") + hex + "\n") != std::string::npos && ini.find("\nseed = 7\n") != std::string::npos);
    CHECK(ini.find("[behaviours]\nrifle_ammo_stack = 1\nnosferatu_cure = 1\nbox_key_items = 1\nscript_weapon_skip = 1\nstart_kit = 1\n[run]\n") != std::string::npos);
    CHECK(log.find("== doors ==") != std::string::npos && log.find("result: ok") != std::string::npos);
    CHECK(log.find("== inventory ==") < log.find("== doors ==") && log.find("== doors ==") < log.find("== locks ==")
          && log.find("== locks ==") < log.find("== keys ==") && log.find("== keys ==") < log.find("== items =="));
    CHECK(!fs::exists(dir / (std::string(".tmp-") + hex)));
    {
        int n = 0;
        for (auto& e : fs::directory_iterator(run))
            n += e.path().extension() == ".RDX";
        CHECK(n == 1);   // (room 0/0 only: the start inventory)
        std::string packed = Slurp(run / "RM_0000.RDX"), r(4096, '\0');
        int32_t len = pc_prs_decode((const uint8_t*)packed.data(), (uint32_t)packed.size(), (uint8_t*)&r[0], (uint32_t)r.size());
        CHECK(len > 0x500 && (len - 0x500) % 64 == 0);
        r.resize(len > 0 ? (size_t)len : 0);
        uint32_t n0 = (uint32_t)r.size() - 0x500, at[64];
        int words = 0;
        for (size_t k = 0; (k = Slurp(run / "run.json").find("],[", k)) != std::string::npos; k++)
            words++;
        CHECK(r.size() > 0x500 && Rd32(r, 0x20) == 0x4C0 + n0 && Rd32(r, 0x470) == 0x4D0 + n0 && Rd32(r, 0x488) == 0x4E0 + n0 &&
              Rd32(r, 0x4C4 + n0) == 0x4F0 + n0 && Rd32(r, 0x490) == 8 && Rd32(r, 0x494) == 12 + n0 && r.compare(0x4D0 + n0, 0x30, disc.room0, 0x4D0, 0x30) == 0);
        int ops = pc_startkit_scan((const uint8_t*)r.data(), (uint32_t)r.size(), at, 64, [](const uint8_t* q) { return brn::InsnLen(q); });
        CHECK(r.size() > 0x500 && (uint8_t)r[0x498] == 0x01 && (uint8_t)r[0x49A] == 0x04 && ops == 2 * (words + 1));
    }
    CHECK(brn_generate(7, f.c_str(), FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_EXISTS);

    volatile int cancel = 1;
    CHECK(brn_generate(8, fc, FakeRead, &disc, runs.c_str(), &p, &cancel) == BRN_CANCELLED);
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)brn_run_id(8, f.c_str()));
    CHECK(!fs::exists(dir / hex) && !fs::exists(dir / (std::string(".tmp-") + hex)) && !fs::exists(dir / (std::string("failed-") + hex)));

    // a damaged room file: an error or a run, never a write or a loop outside it (offsets that wrap in 32 bits)
    uint32_t bseed = 100;
    for (size_t at : {0x10, 0x14, 0x18, 0x1C, 0x20, 0x80, 0x84, 0x88, 0x8C, 0x488, 0x490, 0x494, 0x4C0, 0x4C4})
        for (uint32_t bad : {0xFFFFFFFFu, 0xFFFFFFF8u, 0xFFFFFF00u, 0x7FFFFFFFu, 0x4FCu})
        {
            FakeDisc broken(at, bad);
            int got = brn_generate(bseed++, fc, FakeRead, &broken, (dir / "broken").string().c_str(), &p, nullptr);
            CHECK(p.done && (got == BRN_OK || got == BRN_ERR_DISC || got == BRN_ERR_GEN));
        }

    disc.exe = false;
    CHECK(brn_generate(9, fc, FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_ERR_DISC && strstr(p.msg, "NTSC-U"));
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)brn_run_id(9, f.c_str()));
    CHECK(!fs::exists(dir / hex) && Slurp(dir / (std::string("failed-") + hex) / "generation.log").find("result: failed: This is not") != std::string::npos);
    CHECK(brn_generate(9, "nope", FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_ERR_CONFIG);
    disc.exe = true;

    // pruning: the newest five (keep_id among them), the rest deleted
    for (uint32_t s = 10; s < 16; s++)
        CHECK(brn_generate(s, fc, FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_OK);
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)brn_run_id(7, f.c_str()));
    CHECK(brn_prune_runs(runs.c_str(), 5, hex) == 2);
    int left = 0;
    for (auto& e : fs::directory_iterator(dir))
        left += e.path().filename().u8string().size() == 16;
    CHECK(left == 5 && fs::exists(dir / hex));
    // a list of runs to keep: the current one and an older one a save needs
    char other[24];
    snprintf(other, sizeof(other), "%016llx", (unsigned long long)brn_run_id(14, f.c_str()));
    CHECK(brn_prune_runs(runs.c_str(), 1, (std::string(hex) + " " + other).c_str()) == 3 && fs::exists(dir / hex) && fs::exists(dir / other));

    fs::remove_all(dir, ec);
    printf("%s (%d failed)\n", fails ? "FAIL" : "ok", fails);
    return fails ? 1 : 0;
}
