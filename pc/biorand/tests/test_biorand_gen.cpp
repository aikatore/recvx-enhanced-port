// ctest biorand_golden: native BioRand's generator without a disc (docs/BIORAND_INGAME.md "Native BioRand").
//  - golden: seed + configuration -> run.json, digested; the same digest on every platform CI builds proves the same
//    decisions everywhere (plan §3.6). A deliberate change of any decision changes it: bump the generator version
//    (capi.cpp kVersion) and the digest below in the same commit, and say so.
//  - configurations normalize to one canonical text; the run id follows seed, config and version
//  - a failing stage is retried with its reason logged, and fails the run after MaxAttempts
//  - the route finder under the generator: each softlock check's steps logged; out of steps a failed attempt (retried),
//    never an accepted route; a check past the wall-clock cap aborts the run ("too slow"), a cancel cancels
//  - brn_generate over a made-up disc: the folder (mod.ini, run.json = brn_decisions, generation.log), "already
//    generated", cancel (nothing left), a wrong disc (failed-<id>/generation.log), pruning to the newest runs
#include "../capi.h"
#include "../core/classic_randomizer.h"
#include "../core/rng.h"
#include "../cvx/disc.h"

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

static const uint64_t kGolden = 0x34886203768a52d1ull;   // all cases' run.json, digested in order (printed on a mismatch)

static std::string Slurp(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static std::string Decisions(uint32_t seed, const char* cfg)
{
    std::vector<char> out(1 << 16);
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
    char out[8192];
    return brn_config_normalize(cfg, out, sizeof(out)) < 0 ? std::string() : std::string(out);
}

// a made-up disc: SLUS_201.84 (or not) and an RDX_LNK.AFS of three entries
struct FakeDisc
{
    bool exe = true;
    std::string slus = std::string(1000, 'x'), afs;
    FakeDisc()
    {
        unsigned char h[8 + 3 * 8 + 24] = {'A', 'F', 'S', 0, 3};
        for (int i = 0; i < 3; i++)
            h[8 + i * 8] = (unsigned char)(32 + i * 8), h[8 + i * 8 + 4] = 8;
        afs.assign((const char*)h, sizeof(h));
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
    static const char* const cfgs[] = {"{}", "{\"doors/random\":true}", "{\"locks/random\":true,\"locks/ratio\":1}",
                                       "{\"items/distribution/ammo\":1,\"items/distribution/health\":1,\"enemies/random\":true}"};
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
    CHECK(Canon("[1") .empty() && Canon("{\"doors/random\":true}") != d);
    CHECK(brn_run_id(1, d.c_str()) == brn_run_id(1, d.c_str()) && brn_run_id(1, d.c_str()) != brn_run_id(2, d.c_str()));
    CHECK(brn_run_id(1, d.c_str()) != brn_run_id(1, Canon("{\"doors/random\":true}").c_str()));
    CHECK(Decisions(1, "{}") == Decisions(1, d.c_str()));   // (a config and its canonical form are one run)
    CHECK(Decisions(1, "{}").find("\"seeds/enemies\":") != std::string::npos && Decisions(1, "{}").find("\"doors\":\"vanilla\"") != std::string::npos);
    CHECK(Value(Decisions(1, "{}"), "seeds/enemies") == Value(Decisions(1, "{\"enemies/random\":true,\"doors/random\":true}"), "seeds/enemies"));   // (independent)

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
        CHECK(why.find("too slow for this configuration") != std::string::npos && why.find("12288 of 2000000 steps") != std::string::npos);
        CHECK(log.Text().find("keys: softlock check 1 interrupted after 12288 steps, 18000 ms") != std::string::npos);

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
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)brn_run_id(7, d.c_str()));
    CHECK(brn_generate(7, "{}", FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_OK && p.done && p.result == BRN_OK);
    fs::path run = dir / hex;
    CHECK(fs::path(p.msg) == run);
    CHECK(Slurp(run / "run.json") == Decisions(7, "{}"));
    std::string ini = Slurp(run / "mod.ini"), log = Slurp(run / "generation.log");
    CHECK(ini.find(std::string("\nid = ") + hex + "\n") != std::string::npos && ini.find("\nseed = 7\n") != std::string::npos);
    CHECK(ini.find("[behaviours]\n[run]\n") != std::string::npos);   // (none yet: a vanilla-equivalent mod)
    CHECK(log.find("== doors ==") != std::string::npos && log.find("result: ok") != std::string::npos);
    CHECK(log.find("== inventory ==") < log.find("== doors ==") && log.find("== doors ==") < log.find("== locks ==")
          && log.find("== locks ==") < log.find("== keys ==") && log.find("== keys ==") < log.find("== items =="));
    CHECK(!fs::exists(dir / (std::string(".tmp-") + hex)));
    {
        int n = 0;
        for (auto& e : fs::directory_iterator(run))
            n += e.path().extension() == ".RDX";
        CHECK(n == 0);   // (nothing changed: no room files)
    }
    CHECK(brn_generate(7, "{ }", FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_EXISTS);

    volatile int cancel = 1;
    CHECK(brn_generate(8, "{}", FakeRead, &disc, runs.c_str(), &p, &cancel) == BRN_CANCELLED);
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)brn_run_id(8, d.c_str()));
    CHECK(!fs::exists(dir / hex) && !fs::exists(dir / (std::string(".tmp-") + hex)) && !fs::exists(dir / (std::string("failed-") + hex)));

    disc.exe = false;
    CHECK(brn_generate(9, "{}", FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_ERR_DISC && strstr(p.msg, "NTSC-U"));
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)brn_run_id(9, d.c_str()));
    CHECK(!fs::exists(dir / hex) && Slurp(dir / (std::string("failed-") + hex) / "generation.log").find("result: failed: This is not") != std::string::npos);
    CHECK(brn_generate(9, "nope", FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_ERR_CONFIG);
    disc.exe = true;

    // pruning: the newest five (keep_id among them), the rest deleted
    for (uint32_t s = 10; s < 16; s++)
        CHECK(brn_generate(s, "{}", FakeRead, &disc, runs.c_str(), &p, nullptr) == BRN_OK);
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)brn_run_id(7, d.c_str()));
    CHECK(brn_prune_runs(runs.c_str(), 5, hex) == 2);
    int left = 0;
    for (auto& e : fs::directory_iterator(dir))
        left += e.path().filename().u8string().size() == 16;
    CHECK(left == 5 && fs::exists(dir / hex));

    fs::remove_all(dir, ec);
    printf("%s (%d failed)\n", fails ? "FAIL" : "ok", fails);
    return fails ? 1 : 0;
}
