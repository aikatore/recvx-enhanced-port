#include "classic_randomizer.h"

#include "../capi.h"
#include "rng.h"

namespace brn
{
    void ClassicRandomizer::CheckCancel() const
    {
        if (_hooks.Cancel && __atomic_load_n(_hooks.Cancel, __ATOMIC_ACQUIRE))
            throw Cancelled();
    }

    int ClassicRandomizer::Option(const char* id) const
    {
        int i = _in.Def ? brn_def_find(_in.Def, id) : -1;
        return i >= 0 ? _in.Values[i] : -1;
    }

    void ClassicRandomizer::Stage(int stage, const char* name, void (ClassicRandomizer::*fn)())
    {
        CheckCancel();
        if (_hooks.Progress)
            _hooks.Progress(_hooks.Ud, stage);
        _log.Section(name);
        uint64_t t0 = _hooks.NowMs ? _hooks.NowMs() : 0;
        (this->*fn)();
        if (_hooks.NowMs)
            _log.Timing(name, _hooks.NowMs() - t0);
    }

    // a stage that does not exist yet: the game keeps what the disc has, and run.json says so
    void ClassicRandomizer::Vanilla(const char* decision, const char* why)
    {
        _log.Linef("%s: vanilla (%s)", decision, why);
        _mod.SetText(decision, "vanilla");
    }

    void ClassicRandomizer::Run()
    {
        Stage(BRN_ST_INVENTORY, "inventory", &ClassicRandomizer::Inventory);
        Stage(BRN_ST_DOORS, "doors", &ClassicRandomizer::Doors);
        Stage(BRN_ST_LOCKS, "locks", &ClassicRandomizer::Locks);
        Stage(BRN_ST_KEYS, "keys", &ClassicRandomizer::Keys);
        Stage(BRN_ST_ITEMS, "items", &ClassicRandomizer::Items);
        Stage(BRN_ST_SEEDS, "seeds", &ClassicRandomizer::Seeds);
    }

    // CS/InventoryRandomizer.cs (milestone M5)
    void ClassicRandomizer::Inventory() { Vanilla("inventory", "the start inventory is not randomized yet"); }

    // CS/DoorRandomizer.cs (M8): per segment, attempts with "doors/<seg>/a<attempt>/..." streams
    void ClassicRandomizer::Doors()
    {
        Attempts("doors", [&](int) { Vanilla("doors", Option("doors/random") == 1 ? "asked for, not implemented yet" : "off"); });
    }

    // CS/LockRandomizer.cs (M7)
    void ClassicRandomizer::Locks()
    {
        Vanilla("locks", Option("locks/random") == 1 ? "asked for, not implemented yet" : "off");
    }

    // CS/KeyRandomizer.cs over biorand_routing (M6): attempts with "keys/a<attempt>" streams
    void ClassicRandomizer::Keys()
    {
        Attempts("keys", [&](int) { Vanilla("keys", "key items stay where the disc has them"); });
    }

    biorand::routing::Route ClassicRandomizer::FindRoute(const char* stage, uint64_t seed, biorand::routing::GraphPtr graph)
    {
        namespace rt = biorand::routing;
        rt::RouteFinderOptions o;
        uint64_t t0 = 0, last = 0;
        int checks = 0;
        o.SolverStepBudget = _in.SolverSteps;
        o.AcceptOutOfSteps = false;   // (the plan's choice: retry; IntelOrca's accept stays an option of the library)
        o.Interrupt = [&](uint64_t steps) {
            if (_hooks.Cancel && __atomic_load_n(_hooks.Cancel, __ATOMIC_ACQUIRE))
                return true;
            if (!_hooks.NowMs)
                return false;
            last = _hooks.NowMs();
            if (!steps)
                t0 = last;
            return last - t0 > _in.SolverWallMs;
        };
        o.OnSolverCheck = [&](uint64_t steps, rt::RouteSolverResult r) {
            _log.Linef("%s: softlock check %d: %llu of %llu steps, %s", stage, ++checks, (unsigned long long)steps,
                       (unsigned long long)_in.SolverSteps,
                       rt::HasFlag(r, rt::RouteSolverResult::OutOfSteps) ? "out of steps"
                       : rt::HasFlag(r, rt::RouteSolverResult::PotentialSoftlock) ? "softlock" : "ok");
        };
        try
        {
            return rt::RouteFinder(seed, o).Find(graph);
        }
        catch (const rt::RouteOutOfSteps& e)
        {
            throw StageFailure("a softlock check ran out of its " + std::to_string(_in.SolverSteps) + " steps");
        }
        catch (const rt::RouteInterrupted& e)
        {
            _log.Linef("%s: softlock check %d interrupted after %llu steps, %llu ms", stage, checks + 1, (unsigned long long)e.Steps,
                       (unsigned long long)(last - t0));
            CheckCancel();
            throw GenFailure("This device is too slow for this configuration: a softlock check took more than " +
                             std::to_string(_in.SolverWallMs / 1000) + " s (" + std::to_string(e.Steps) + " of " +
                             std::to_string(_in.SolverSteps) + " steps). See generation.log.");
        }
    }

    // CS/ItemRandomizer.cs (M5)
    void ClassicRandomizer::Items()
    {
        Vanilla("items", Option("items/random") == 1 ? "asked for, not implemented yet" : "off");
    }

    // the seeds of the game's own randomizers (plan §5.5): one stream each, so changing one option moves no other
    void ClassicRandomizer::Seeds()
    {
        static const char* const what[] = {"appearance", "cast", "enemies", "voices"};
        for (const char* w : what)
        {
            uint32_t s = (uint32_t)(Rng(_in.Seed, {"seeds", w}).Next64() >> 33);   // 0..2^31-1 (an int's range)
            _mod.SetNumber(std::string("seeds/") + w, s);
            _log.Linef("seeds/%s: %u (%s/random %s)", w, s, w, Option((std::string(w) + "/random").c_str()) == 1 ? "on" : "off");
        }
    }
}
