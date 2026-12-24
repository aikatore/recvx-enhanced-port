#include "classic_randomizer.h"

#include "../capi.h"
#include "rng.h"

#include <cstring>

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
        // the doors, the locks, then the keys routed through them (plan §3.5: a downstream failure retries its own stage
        // first): when no attempt of the key stage finds a route, the lock randomizer moves to its next layout (its
        // streams' names carry the attempt), up to MaxAttempts; when that fails too, door rando moves to its next layout
        const bool lockRando = Switch("locks/random") && Switch("items/random");
        for (_doorAttempt = 0;;)
        {
            Stage(BRN_ST_DOORS, "doors", &ClassicRandomizer::Doors);
            try
            {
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
                        if (!lockRando || _lockAttempt + 1 >= MaxAttempts)
                            throw AttemptsExhausted(!lockRando ? std::string(e.what())
                                                               : std::string(e.what()) + ", with each of " + std::to_string(MaxAttempts) + " lock layouts");
                        _log.Retry("locks", _lockAttempt, e.what());
                        _mod.Erase("locks");
                        _mod.LockLines.clear();
                        _doorRequires.clear();
                    }
                }
                break;
            }
            catch (const AttemptsExhausted& e)
            {
                if (!DoorRando() || _doorAttempt + 1 >= MaxAttempts)
                    throw GenFailure(!DoorRando() ? std::string(e.what())
                                                  : std::string(e.what()) + ", with each of " + std::to_string(MaxAttempts) + " door layouts");
                _log.Retry("doors", _doorAttempt, e.what());
                _doorAttempt++;
                _mod.Erase("locks");
                _mod.LockLines.clear();
                _doorRequires.clear();
            }
        }
        Stage(BRN_ST_ITEMS, "items", &ClassicRandomizer::Items);
        Stage(BRN_ST_SEEDS, "seeds", &ClassicRandomizer::Seeds);
    }

    // (the door stage, CS/DoorRandomizer.cs: doors.cpp)

    // (the lock stage, CS/LockRandomizer.cs: locks.cpp)

    // (the key stage, CS/KeyRandomizer.cs over biorand_routing: keys.cpp)

    biorand::routing::Route ClassicRandomizer::FindRoute(const char* stage, uint64_t seed, biorand::routing::GraphPtr graph)
    {
        namespace rt = biorand::routing;
        rt::RouteFinderOptions o;
        int checks = 0, deadends = 0;
        std::string firstDeadEnd;
        o.DebugDeadendCallback = [&](const rt::DeadEndInfo& info) {   // (CS/KeyRandomizer.cs: 1000 dead ends, then it gives up)
            CheckCancel();   // (an attempt of many dead ends takes seconds)
            if (firstDeadEnd.empty())
                firstDeadEnd = info.ToString();
            // a dead end no key is missing at (every stuck edge waits for a room or flag the route cannot reach, and no key
            // is short): no placement of the keys gets further, so the stage's other attempts would fail the same way -
            // the stage before it (the locks, then the doors) moves at once (ours: the plan's retry order, §3.5)
            bool keyless = info.KeyShortages.empty() && !info.StuckEdges.empty();
            for (const auto& e : info.StuckEdges)
                keyless &= e.MissingKeys.empty();
            if (keyless)
            {
                _log.Linef("%s: the first dead end: %s", stage, firstDeadEnd.substr(0, 2000).c_str());
                throw AttemptsExhausted(std::string(stage) + ": no placement of the keys reaches every room (a dead end no key opens)");
            }
            if (++deadends >= 1000)
            {
                _log.Linef("%s: the first dead end: %s", stage, firstDeadEnd.substr(0, 2000).c_str());
                throw StageFailure("failed to find a route, possibly a lack of slots to place keys (1000 dead ends)");
            }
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

    // who looks like whom (brn_looks.h): the IDs for the whole game; with a new draw per room the game draws (LookLines)
    void ClassicRandomizer::Looks(uint32_t seed)
    {
        BrnLooks o;
        int each = 0;
        int empty = _in.Def ? brn_cfg_looks(_in.Def, _in.Values, seed, &o, &each) : -1;
        if (empty < 0 || (!brn_looks_any(&o) && !empty))
            return;
        short num[BRN_ROLES];
        brn_looks_draw(&o, 0, num);
        for (int r = 0; r < BRN_ROLES; r++)
        {
            if (empty >> r & 1)
                _log.Linef("looks/%s: no model left to draw from (are the games ticked?): as without the option", brn_role_name[r]);
            if (!num[r])
                continue;
            bool room = each && r != BRN_ROLE_PLAYER && o.role[r].num == BRN_DRAW_POOL;
            std::string t = room ? "new in every room" : num[r] > 0 ? brn_look_id(num[r]) : "original";
            _mod.SetText(std::string("looks/") + brn_role_name[r], t);
            _log.Linef("looks/%s: %s", brn_role_name[r], t.c_str());
        }
        char ini[2048];
        if (brn_looks_ini(&o, each, ini, sizeof(ini)) > 0)
            _mod.LookLines = ini;
    }

    // the seeds of the game's own randomizers (plan §5.5): one stream each, so changing one option moves no other
    void ClassicRandomizer::Seeds()
    {
        static const char* const what[] = {"appearance", "cast", "enemies", "looks", "voices"};
        uint32_t looks = 0;
        for (const char* w : what)
        {
            uint32_t s = (uint32_t)(Rng(_in.Seed, {"seeds", w}).Next64() >> 33);   // 0..2^31-1 (an int's range)
            _mod.SetNumber(std::string("seeds/") + w, s);
            if (!strcmp(w, "looks"))
            {
                looks = s;
                _log.Linef("seeds/looks: %u", s);
                continue;
            }
            _log.Linef("seeds/%s: %u (%s/random %s)", w, s, w, Option((std::string(w) + "/random").c_str()) == 1 ? "on" : "off");
        }
        Looks(looks);
    }
}
