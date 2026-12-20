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

    int ClassicRandomizer::Value(const char* id, int scale, int dflt) const
    {
        int i = _in.Def ? brn_def_find(_in.Def, id) : -1;
        if (i < 0)
            return dflt;
        const BrnItem& it = _in.Def->item[i];
        if (it.type == BRN_SWITCH || it.type == BRN_DROPDOWN)
            return _in.Values[i];
        long long v = (long long)(it.min + _in.Values[i] * it.step) * scale;
        return (int)(v >= 0 ? (v + it.scale / 2) / it.scale : -((-v + it.scale / 2) / it.scale));   // (half away from zero)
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
        // the locks, then the keys routed through them; when no attempt of the key stage finds a route, the locks move
        // to their next attempt (their streams' names carry it), up to MaxAttempts (plan §3.5: a downstream failure
        // retries its own stage first)
        for (_lockAttempt = 0;; _lockAttempt++)
        {
            Stage(BRN_ST_LOCKS, "locks", &ClassicRandomizer::Locks);
            try
            {
                Stage(BRN_ST_KEYS, "keys", &ClassicRandomizer::Keys);
                break;
            }
            catch (const AttemptsExhausted& e)
            {
                if (_mod.LockLines.empty() || _lockAttempt + 1 >= MaxAttempts)
                    throw GenFailure(_mod.LockLines.empty() ? std::string(e.what())
                                                            : std::string(e.what()) + ", with each of " + std::to_string(MaxAttempts) + " lock layouts");
                _log.Retry("locks", _lockAttempt, e.what());
                _mod.Erase("locks");
                _mod.LockLines.clear();
                _doorRequires.clear();
            }
        }
        Stage(BRN_ST_ITEMS, "items", &ClassicRandomizer::Items);
        Stage(BRN_ST_SEEDS, "seeds", &ClassicRandomizer::Seeds);
    }

    // CS/DoorRandomizer.cs (M8): per segment, attempts with "doors/<seg>/a<attempt>/..." streams
    void ClassicRandomizer::Doors()
    {
        Attempts("doors", [&](int) { Vanilla("doors", Option("doors/random") == 1 ? "asked for, not implemented yet" : "off"); });
    }

    // (the lock stage, CS/LockRandomizer.cs: locks.cpp)

    // (the key stage, CS/KeyRandomizer.cs over biorand_routing: keys.cpp)

    biorand::routing::Route ClassicRandomizer::FindRoute(const char* stage, uint64_t seed, biorand::routing::GraphPtr graph)
    {
        namespace rt = biorand::routing;
        rt::RouteFinderOptions o;
        int checks = 0, deadends = 0;
        o.DebugDeadendCallback = [&](const rt::DeadEndInfo&) {   // (CS/KeyRandomizer.cs: 1000 dead ends, then it gives up)
            if (++deadends >= 1000)
                throw StageFailure("failed to find a route, possibly a lack of slots to place keys (1000 dead ends)");
        };
        o.SolverStepBudget = _in.SolverSteps;
        o.AcceptOutOfSteps = false;   // (the plan's choice: retry; IntelOrca's accept stays an option of the library)
        o.Interrupt = [&](uint64_t) {   // only a cancel: no time limit (steps alone decide, IntelOrca)
            return _hooks.Cancel && __atomic_load_n(_hooks.Cancel, __ATOMIC_ACQUIRE);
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
            _log.Linef("%s: softlock check %d cancelled after %llu steps", stage, checks + 1, (unsigned long long)e.Steps);
            throw Cancelled();
        }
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
