// The generation pipeline (plan §1.1 classic_randomizer, after CS/ClassicRandomizer.cs:716-757): the stages in their
// dependency order - inventory, doors, locks, keys, items - then the seeds of the game's own randomizers (enemies,
// cast, voices, looks; plan §5.5). Each stage reads the configuration and the map, draws only from its decisions' own
// streams (rng.h, by stable name) and records what it decided in the ModBuilder and the GenLog. Disc-free: room bytes
// are the mod writer's (cvx/), so the golden test runs the whole pipeline without a disc.
// A stage that can fail runs in Attempts: a failed attempt (StageFailure) is logged with its reason and retried with
// the next attempt number (which goes into its streams' names, plan §3.5), up to MaxAttempts; then the run fails
// (GenFailure). The cancel flag is checked between stages and attempts (Cancelled).
// Milestone M8: every stage is real - the start inventory (core/items.cpp), the doors (core/doors.cpp: with door rando
// the later stages read its map, Map()), the locks (core/locks.cpp), the key items (core/keys.cpp), the items
// (core/items.cpp) and the seeds. The lock stage hands the key stage the doors' new requirements (Requires) and the mod
// its [locks] lines.
// The key stage gets its route from FindRoute: the softlock solver's step budget decides (out of steps, the
// attempt fails and the next attempt's streams are tried). No time limit: steps only (IntelOrca), so every machine
// gets the same run; a slow one just takes longer.
#pragma once

#include "../routing/route.h"
#include "brn_config.h"
#include "gen_log.h"
#include "mod_builder.h"

#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace brn
{
    struct GenInput
    {
        uint32_t Seed = 0;
        const BrnDef* Def = nullptr;    // the option definition
        const int* Values = nullptr;    // the configuration (step indices, brn_config.h)
        const BjNode* Map = nullptr;    // data/cvx_map.json, parsed
        uint64_t SolverSteps = biorand::routing::RouteSolver::DefaultStepBudget;   // per softlock check: decides
    };

    struct GenHooks
    {
        uint64_t (*NowMs)() = nullptr;               // timings for the log (capi.cpp); nullptr: none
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
    struct AttemptsExhausted : GenFailure   // every attempt of a stage failed: an earlier stage may try its next attempt
    {
        using GenFailure::GenFailure;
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
                        throw AttemptsExhausted(std::string(stage) + ": " + e.what() + " (" + std::to_string(MaxAttempts) + " attempts)");
                }
            }
        }

        // The route finder (biorand_routing) for one attempt of stage, logging each softlock check's steps. Out of solver
        // steps: StageFailure (Attempts tries the next attempt). Cancelled: Cancelled.
        biorand::routing::Route FindRoute(const char* stage, uint64_t seed, biorand::routing::GraphPtr graph);

        // an entry's requirements (requires2): a door's as the lock stage left it (a lock's key), else the map's
        std::vector<std::string> Requires(const BjNode* e) const;

        // the map the stages after the doors read: the door stage's (core/doors.cpp: the new targets, its locks and
        // seals, the unused rooms gone) when doors are randomized, else the input's
        const BjNode* Map() const { return _doorMap ? _doorMap.get() : _in.Map; }
        bool DoorRando() const { return _doorMap != nullptr; }   // (the map entries' doorRando filter)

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
        void Looks(uint32_t seed);

        const GenInput& _in;
        GenLog& _log;
        ModBuilder& _mod;
        const GenHooks& _hooks;
        std::map<const BjNode*, std::vector<std::string>> _doorRequires;   // the lock stage's (CS/LockRandomizer.cs AssignDoorLock)
        int _lockAttempt = 0;   // the lock stage's attempt: the key stage failing every attempt moves the locks (plan §3.5)
        int _doorAttempt = 0;   // the door stage's next attempt: the locks and keys failing every attempt move the doors
        struct FreeTree
        {
            void operator()(BjNode* n) const { bj_free(n); }
        };
        std::unique_ptr<BjNode, FreeTree> _doorMap;
    };
}
