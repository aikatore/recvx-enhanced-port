// ctest biorand_keys: the key stage (core/keys.cpp, docs/BIORAND_INGAME.md "M6") on many seeds, disc-free:
//  - every seed generates (no failure after the retries); the softlock checks' steps and the attempts are counted (the
//    worst seed reported: the plan's "max steps logged");
//  - an independent reachability check of each run's decisions: a plain walk over the map (not the route finder) with
//    "has the key" requirements, Claire's and Chris's inventories apart (the player switches at the no-return door of
//    segmentOrder 2), no-return doors crossed only when nothing else is left: every room the story reaches is reached,
//    every slot holding a key is picked up, and the end room is reached.
//  - with "locks" (M7): the lock randomizer on (locks/random; RATIO in 1/10000, default the definition's 0.4), and
//    the walk needs a lock's key in hand at both of its doors (the attempts count the key stage's over every lock layout).
// Usage: test_biorand_keys [SEEDS [FIRST [REACH [locks [RATIO]]]]] (default 60 seeds from 1, all re-checked; the
// proof: 10000, 1000). Debug aids: BRN_DUMP=1 prints a failing seed's log and the doors the walk stopped at, BRN_LOG=1
// every seed's log.
#include "../capi.h"
#include "../core/classic_randomizer.h"
#include "../core/items.h"
#include "../core/rng.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

static const char kDefinition[] = {
#include "brn_options.inc"
};
static const char kMap[] = {
#include "cvx_map.inc"
};

namespace
{
    std::string Str(const BjNode* o, const char* key)
    {
        const char* s = bj_str(bj_get(o, key));
        return s ? s : "";
    }
    int Int(const BjNode* o, const char* key, int dflt)
    {
        int v;
        return bj_fixed(bj_get(o, key), 1, &v) ? dflt : v;
    }
    const BjNode* Kids(const BjNode* o, const char* key) { return bj_get(o, key) ? bj_get(o, key)->kid : nullptr; }
    bool InGame(const BjNode* e) { return brn::SlotInGame(e, false); }
    std::string Room(const std::string& t) { return t.substr(0, t.find(':')); }
    int Id(const std::string& t) { return t.find(':') == std::string::npos ? -1 : atoi(t.c_str() + t.find(':') + 1); }

    // the item a decision gives ({"amount":n,"item":m,...})
    int GivenItem(const std::string& v)
    {
        size_t p = v.find("\"item\":");
        return p == std::string::npos ? -1 : atoi(v.c_str() + p + 7);
    }

    // the walk; "" when everything is reached, else what is not
    std::string Reach(const BjNode* map, const brn::Catalogue& cat, const std::map<std::string, std::string>& decisions)
    {
        const BjNode* rooms = bj_get(map, "rooms");
        std::string start, end;
        for (const BjNode* be = Kids(map, "beginEndRooms"); be; be = be->next)
            if (InGame(be) && start.empty())
                start = Str(be, "start"), end = Str(be, "end");
        // slot of each item entry, and what it gives now
        std::map<const BjNode*, std::string> slotOf;
        std::map<std::string, int> gives;
        for (const brn::Slot& s : brn::ReadSlots(map, cat))
        {
            for (const auto& [place, e] : s.Entries)
                slotOf[e] = s.Name;
            auto d = decisions.find(s.Name);
            gives[s.Name] = d == decisions.end() ? s.Item : GivenItem(d->second);
        }
        // the run's locks (locks/<pair>: {"doors":["R:d","R:d"],...,"key":k}): each side needs the key (M7)
        std::map<std::string, int> lockKey;   // "room:door" -> key
        for (const auto& [name, v] : decisions)
        {
            size_t d = v.find("\"doors\":[\""), k = v.find("\"key\":");
            if (name.compare(0, 6, "locks/") || d == std::string::npos || k == std::string::npos)
                continue;
            size_t a0 = d + 10, b0 = v.find('"', v.find(',', a0)) + 1;
            std::string a = v.substr(a0, v.find('"', a0) - a0), b = v.substr(b0, v.find('"', b0) - b0);
            lockKey[a] = lockKey[b] = atoi(v.c_str() + k + 6);
        }
        auto lockOf = [&](const std::string& room, const BjNode* door) {
            auto l = lockKey.find(room + ":" + std::to_string(Int(door, "id", -1)));
            return l == lockKey.end() ? -1 : l->second;
        };
        // the characters naming each item in a requirement (a key only one needs is needed `amount` times at once)
        std::map<int, int> byChars;
        int ch = 0;
        std::set<std::string> reached, active, picked;
        std::vector<std::multiset<int>> inv(2);
        std::map<std::string, int> roomChar;   // (the character who first reached the room: its requirements' copies)
        auto need = [&](int id) {
            int amount = Int(bj_get(bj_get(map, "items"), std::to_string(id).c_str()), "amount", 1);
            return byChars[id] == 3 ? 1 : std::max(1, amount);
        };
        auto ok = [&](const BjNode* e) {
            for (const BjNode* q = Kids(e, "requires2"); q; q = q->next)
            {
                std::string r = bj_str(q) ? bj_str(q) : "";
                std::string arg = r.substr(r.find('(') + 1, r.size() - r.find('(') - 2);
                if (!r.compare(0, 5, "item(") && (int)inv[(size_t)ch].count(atoi(arg.c_str())) < need(atoi(arg.c_str())))
                    return false;
                if (!r.compare(0, 5, "room(") && !reached.count(arg))
                    return false;
            }
            return true;
        };
        // byChars, by a first walk ignoring requirements (as keys.cpp's segments): which character's rooms name what
        {
            std::map<std::string, int> seg;
            std::vector<std::pair<std::string, int>> todo = {{start, 0}};
            while (!todo.empty())
            {
                auto [r, c] = todo.back();
                todo.pop_back();
                if (seg.count(r) || !bj_get(rooms, r.c_str()))
                    continue;
                seg[r] = c;
                const BjNode* rn = bj_get(rooms, r.c_str());
                auto mark = [&](const BjNode* e) {
                    for (const BjNode* q = Kids(e, "requires2"); q; q = q->next)
                        if (bj_str(q) && !strncmp(bj_str(q), "item(", 5))
                            byChars[atoi(bj_str(q) + 5)] |= 1 << c;
                };
                mark(rn);
                for (const BjNode* e = Kids(rn, "items"); e; e = e->next)
                    if (InGame(e))
                        mark(e);
                for (const BjNode* d = Kids(rn, "doors"); d; d = d->next)
                {
                    if (!InGame(d) || Str(d, "kind") == "blocked" || Str(d, "target").empty())
                        continue;
                    mark(d);
                    if (lockOf(r, d) >= 0)
                        byChars[lockOf(r, d)] |= 1 << c;
                    bool nr = Str(d, "kind") == "noreturn";
                    todo.push_back({Room(Str(d, "target")), nr && Int(d, "segmentOrder", 0) >= 2 ? 1 : c});
                }
            }
            roomChar = seg;
        }
        auto otherKind = [&](const BjNode* d) {
            for (const BjNode* o = Kids(bj_get(rooms, Room(Str(d, "target")).c_str()), "doors"); o; o = o->next)
                if (InGame(o) && Int(o, "id", -2) == Id(Str(d, "target")))
                    return Str(o, "kind");
            return std::string();
        };
        reached.insert(start), active.insert(start);
        for (;;)
        {
            bool more = true;
            while (more)
            {
                more = false;
                for (const std::string& r : std::vector<std::string>(active.begin(), active.end()))
                {
                    const BjNode* rn = bj_get(rooms, r.c_str());
                    for (const BjNode* e = Kids(rn, "items"); e; e = e->next)
                        if (InGame(e) && slotOf.count(e) && !picked.count(slotOf[e]) && ok(e))
                        {
                            picked.insert(slotOf[e]);
                            inv[(size_t)ch].insert(gives[slotOf[e]]);
                            more = true;
                        }
                    for (const BjNode* d = Kids(rn, "doors"); d; d = d->next)
                    {
                        std::string kind = Str(d, "kind"), t = Room(Str(d, "target")), ok2 = otherKind(d);
                        if (!InGame(d) || t.empty() || kind == "blocked" || kind == "locked" || kind == "noreturn" || ok2 == "noreturn" ||
                            active.count(t) || !bj_get(rooms, t.c_str()))
                            continue;
                        if (ok2 == "unblock" && kind != "unblock" && !reached.count(t))
                            continue;   // (opened from the other side only)
                        if ((ok2 != "unblock" || kind == "unblock") && ok2 != "unblock" && !ok(d))
                            continue;
                        if (lockOf(r, d) >= 0 && !inv[(size_t)ch].count(lockOf(r, d)))
                            continue;   // (a lock of the run: its key in hand)
                        reached.insert(t), active.insert(t);
                        more = true;
                    }
                }
                // a door whose target names a room only ("80E0"): the other room's own exit is not in the map (a story
                // room's, tag exclude), so it is two-way, as staging's GraphBuilder.Door (80E0 -> 80F0: trigger 1 on
                // the disc; a lock of the run on 80F0's side made the walk depend on it)
                for (const BjNode* r = rooms->kid; r; r = r->next)
                    for (const BjNode* d = Kids(r, "doors"); d; d = d->next)
                    {
                        std::string kind = Str(d, "kind"), t = Str(d, "target");
                        if (!InGame(d) || t.find(':') != std::string::npos || !active.count(t) || active.count(r->key) || !kind.empty() ||
                            !ok(d) || (lockOf(r->key, d) >= 0 && !inv[(size_t)ch].count(lockOf(r->key, d))))
                            continue;
                        reached.insert(r->key), active.insert(r->key);
                        more = true;
                    }
            }
            // nothing else: through a no-return door
            const BjNode* next = nullptr;
            for (const std::string& r : active)
                for (const BjNode* d = Kids(bj_get(rooms, r.c_str()), "doors"); d && !next; d = d->next)
                    if (InGame(d) && Str(d, "kind") == "noreturn" && !reached.count(Room(Str(d, "target"))) && ok(d))
                        next = d;
            if (!next)
                break;
            if (Int(next, "segmentOrder", 0) >= 2)
                ch = 1;
            active = {Room(Str(next, "target"))};
            reached.insert(Room(Str(next, "target")));
        }
        std::string miss;
        if (getenv("BRN_DUMP"))   // (the debug aid: the doors out of what the walk reached)
            for (const std::string& r : reached)
                for (const BjNode* d = Kids(bj_get(rooms, r.c_str()), "doors"); d; d = d->next)
                    if (InGame(d) && !reached.count(Room(Str(d, "target"))))
                    {
                        std::string rq;
                        for (const BjNode* q = Kids(d, "requires2"); q; q = q->next)
                            rq += std::string(" ") + bj_str(q);
                        printf("  stuck %s:%d -> %s kind %s other %s lock %d req%s\n", r.c_str(), Int(d, "id", -1), Str(d, "target").c_str(),
                               Str(d, "kind").c_str(), otherKind(d).c_str(), lockOf(r, d), rq.c_str());
                    }
        for (const auto& [r, c] : roomChar)
            if (!reached.count(r))
                miss += " room " + r;
        if (!reached.count(end))
            miss += " the end " + end;
        for (const auto& [name, item] : gives)
            if (!brn::ItemOf(cat, item).Kind.compare(0, 4, "key/") && !picked.count(name))
                miss += " " + name + " (" + brn::ItemOf(cat, item).Name + ")";
        return miss;
    }
}

int main(int argc, char** argv)
{
    int seeds = argc > 1 ? atoi(argv[1]) : 60, first = argc > 2 ? atoi(argv[2]) : 1, reach = argc > 3 ? atoi(argv[3]) : seeds;
    BrnDef def;
    char err[160];
    if (brn_def_load(&def, kDefinition, sizeof(kDefinition) - 1, err, sizeof(err)))
        return printf("FAIL the definition: %s\n", err), 1;
    BjNode* map = bj_parse(kMap, sizeof(kMap) - 1, err, sizeof(err));
    if (!map)
        return printf("FAIL the map: %s\n", err), 1;
    const brn::Catalogue cat = brn::ReadCatalogue(map);
    std::vector<int> v(BRN_ITEMS);
    brn_cfg_defaults(&def, v.data());
    int nlocks = 0, lockedSeeds = 0;
    if (argc > 4 && !strcmp(argv[4], "locks"))
    {
        v[(size_t)brn_def_find(&def, "locks/random")] = 1;
        if (argc > 5)   // (a percent's value is its step index)
        {
            const BrnItem& it = def.item[brn_def_find(&def, "locks/ratio")];
            v[(size_t)brn_def_find(&def, "locks/ratio")] = (atoi(argv[5]) - it.min) / it.step;
        }
    }
    int fails = 0, unreached = 0, worstAttempts = 0, worstSeed = 0;
    unsigned long long maxSteps = 0, checks = 0, stepsSum = 0;
    int maxStepsSeed = 0;
    std::map<int, int> attemptsHist;
    for (int s = first; s < first + seeds; s++)
    {
        brn::GenLog log;
        brn::ModBuilder mod;
        brn::GenHooks hooks;
        brn::GenInput in;
        in.Seed = (uint32_t)s, in.Def = &def, in.Values = v.data(), in.Map = map;
        try
        {
            brn::ClassicRandomizer(in, log, mod, hooks).Run();
        }
        catch (const std::exception& e)
        {
            printf("FAIL seed %d: %s\n%s", s, e.what(), getenv("BRN_DUMP") ? log.Text().c_str() : "");
            fails++;
            continue;
        }
        int attempts = 1;
        const std::string& t = log.Text();
        if (getenv("BRN_LOG"))
            printf("%s\n", t.c_str());
        for (size_t p = 0; (p = t.find('\n', p)) != std::string::npos; p++)
        {
            const char* l = t.c_str() + p + 1;
            unsigned long long st;
            if (!strncmp(l, "retry: keys", 11))
                attempts++;
            else if (sscanf(l, "keys: softlock check %*d: %llu of", &st) == 1)
            {
                checks++, stepsSum += st;
                if (st > maxSteps)
                    maxSteps = st, maxStepsSeed = s;
            }
        }
        attemptsHist[attempts]++;
        int n = 0;
        for (const auto& [name, val] : mod.Decisions())
            n += !name.compare(0, 6, "locks/");
        nlocks += n, lockedSeeds += n > 0;
        if (attempts > worstAttempts)
            worstAttempts = attempts, worstSeed = s;
        if (s - first < reach)
        {
            std::string miss = Reach(map, cat, mod.Decisions());
            if (!miss.empty())
            {
                printf("FAIL seed %d: the walk does not reach:%s\n", s, miss.c_str());
                if (getenv("BRN_DUMP"))
                    printf("%s\n", log.Text().c_str());
                unreached++;
            }
        }
    }
    printf("seeds %d..%d: %d failed; reachability re-checked on %d: %d not reached\n", first, first + seeds - 1, fails, std::min(reach, seeds),
           unreached);
    printf("softlock checks %llu, steps max %llu (seed %d), mean %llu; attempts worst %d (seed %d); attempts:", checks, maxSteps, maxStepsSeed,
           checks ? stepsSum / checks : 0, worstAttempts, worstSeed);
    for (const auto& [a, n] : attemptsHist)
        printf(" %dx%d", a, n);
    printf("\n");
    if (argc > 4)
        printf("locks: %d in all, %d seeds with locks\n", nlocks, lockedSeeds);
    bj_free(map);
    return fails || unreached ? 1 : 0;
}
