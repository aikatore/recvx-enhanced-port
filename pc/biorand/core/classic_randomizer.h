// The generation pipeline (plan §1.1 classic_randomizer, after CS/ClassicRandomizer.cs:716-757): the stages in their
// dependency order - inventory, doors, locks, keys, items - then the seeds of the game's own randomizers (enemies,
// cast, voices, looks; plan §5.5). Each stage reads the configuration and the map, draws only from its decisions' own
// streams (rng.h, by stable name) and records what it decided in the ModBuilder and the GenLog. Disc-free: room bytes
// are the mod writer's (cvx/), so the golden test runs the whole pipeline without a disc.
// A stage that can fail runs in Attempts: a failed attempt (StageFailure) is logged with its reason and retried with
// the next attempt number (which goes into its streams' names, plan §3.5), up to MaxAttempts; then the run fails
// (GenFailure). The cancel flag is checked between stages and attempts (Cancelled).
// Milestone M5: the start inventory and the items are real (core/items.cpp); doors, locks and keys are still stubs that
// keep the game as it is ("vanilla") and say so; the seeds are real.
// The key stage (M6) gets its route from FindRoute: the softlock solver's step budget decides (out of steps, the
// attempt fails and the next attempt's streams are tried), a wall-clock cap only ever aborts the run.
#pragma once

#include "../routing/route.h"
#include "brn_config.h"
#include "gen_log.h"
#include "mod_builder.h"

#include <cstdint>
#include <stdexcept>
#include <string>

namespace brn
{
    struct GenInput
    {
        uint32_t Seed = 0;
        const BrnDef* Def = nullptr;    // the option definition
        const int* Values = nullptr;    // the configuration (step indices, brn_config.h)
        const BjNode* Map = nullptr;    // data/cvx_map.json, parsed
        uint64_t SolverSteps = biorand::routing::RouteSolver::DefaultStepBudget;   // per softlock check: decides
        uint64_t SolverWallMs = 15000;  // per softlock check: a safety cap that aborts the run, never changes it
    };

    struct GenHooks
    {
        uint64_t (*NowMs)() = nullptr;               // timings for the log, the solver's wall-clock cap (capi.cpp); nullptr: none
        const volatile int* Cancel = nullptr;        // set (any thread): stop at the next check
        void (*Progress)(void* ud, int stage) = nullptr;   // a stage (capi.h BRN_ST_*) begins
        void* Ud = nullptr;
    };

    struct Cancelled
    {
    };
    struct StageFailure : std::runtime_error   // one attempt of a stage failed: it is retried
    {
        using std::runtime_error::runtime_error;
    };
    struct GenFailure : std::runtime_error   // the run failed (the reason is shown to the player and logged)
    {
        using std::runtime_error::runtime_error;
    };

    class ClassicRandomizer
    {
    public:
        static constexpr int MaxAttempts = 20;

        ClassicRandomizer(const GenInput& in, GenLog& log, ModBuilder& mod, const GenHooks& hooks)
            : _in(in), _log(log), _mod(mod), _hooks(hooks)
        {
        }
        void Run();

        // f(attempt) until it returns without a StageFailure; each failure logged; GenFailure after MaxAttempts
        template <class F> void Attempts(const char* stage, F f)
        {
            for (int a = 0;; a++)
            {
                CheckCancel();
                try
                {
                    f(a);
                    return;
                }
                catch (const StageFailure& e)
                {
                    _log.Retry(stage, a, e.what());
                    if (a + 1 >= MaxAttempts)
                        throw GenFailure(std::string(stage) + ": " + e.what() + " (" + std::to_string(MaxAttempts) + " attempts)");
                }
            }
        }

        // The route finder (biorand_routing) for one attempt of stage, logging each softlock check's steps. Out of solver
        // steps: StageFailure (Attempts tries the next attempt). Past SolverWallMs in one check: GenFailure ("too slow",
        // never another route). Cancelled: Cancelled.
        biorand::routing::Route FindRoute(const char* stage, uint64_t seed, biorand::routing::GraphPtr graph);

    private:
        void CheckCancel() const;
        int Option(const char* id) const;   // the item's value index, -1 when the definition has no such item
        // the item's value at scale (switch and dropdown: the index), dflt when the definition has no such item
        int Value(const char* id, int scale, int dflt) const;
        bool Switch(const std::string& id) const { return Value(id.c_str(), 1, 0) != 0; }
        void Stage(int stage, const char* name, void (ClassicRandomizer::*fn)());
        void Vanilla(const char* decision, const char* why);
        void Inventory();
        void Doors();
        void Locks();
        void Keys();
        void Items();
        void Seeds();

        const GenInput& _in;
        GenLog& _log;
        ModBuilder& _mod;
        const GenHooks& _hooks;
    };
}
