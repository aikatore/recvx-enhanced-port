// ctest biorand_keys: the key stage (core/keys.cpp, docs/BIORAND_INGAME.md "M6") on many seeds, disc-free:
//  - every seed generates (no failure after the retries); the softlock checks' steps and the attempts are counted (the
//    worst seed reported: the plan's "max steps logged");
//  - an independent reachability check of each run's decisions: a plain walk over the map (not the route finder) with
//    "has the key" requirements, Claire's and Chris's inventories apart (the player switches at the no-return door of
//    segmentOrder 2), no-return doors crossed only when nothing else is left: every room the story reaches is reached,
//    every slot holding a key is picked up, and the end room is reached.
//  - a room's noItems (the Hemostatic in 1000) is in none of its slots.
//  - with "locks" (M7): the lock randomizer on (locks/random; RATIO in 1/10000, default the definition's 0.4), and
//    the walk needs a lock's key in hand at both of its doors (the attempts count the key stage's over every lock layout).
//  - with "doors" (M8): door rando on ("doors,locks": both). The walk runs on a map rebuilt from run.json alone (not the
//    door stage's map): the doors' targets (doors/<room>:<id>), the sealed doors shut, door rando's own locks (the
//    "unlock" side opens, the "locked" side only once opened from there: never used by the walk, which is stricter),
//    the removed rooms gone, the map's doorRando filter, Claire only (door rando keeps her from becoming Chris), a key's
//    amount needed at once only when one entry names it. Also, every seed: no stale exit (every in-game door of a used
//    room is moved by a decision, sealed, or a door never moved whose target is used), no door into its own room, no
//    room with doors into both visits of one place (twin rooms 7070 / A070), every connection named from both sides,
//    and the sealed doors with no trigger to lock (script exits only) are counted.
//  - with "doors,presets": the ready-made profiles (data/cvx_presets.json) in turn, a seed each.
// Usage: test_biorand_keys [SEEDS [FIRST [REACH [locks|doors|doors,locks|doors,presets [RATIO]]]]] (default 60 seeds from 1, all
// re-checked; the proof: 10000, 1000). Debug aids: BRN_DUMP=1 prints a failing seed's log and the doors the walk stopped
// at, BRN_LOG=1 every seed's log.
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
static const char kPresets[] = {
#include "brn_presets.inc"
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
    bool g_doors = false;   // door rando (the map entries' doorRando filter, one character)
    bool InGame(const BjNode* e) { return brn::SlotInGame(e, g_doors); }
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
        for (const brn::Slot& s : brn::ReadSlots(map, cat, g_doors))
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
        std::map<int, int> uses;   // (door rando: the entries naming each item)
        for (const BjNode* r = rooms->kid; r; r = r->next)
            for (const char* what : {"", "doors", "items"})
                for (const BjNode* e = *what ? Kids(r, what) : r; e; e = *what ? e->next : nullptr)
                {
                    if (*what && !InGame(e))
                        continue;
                    for (const BjNode* q = Kids(e, "requires2"); q; q = q->next)
                        if (bj_str(q) && !strncmp(bj_str(q), "item(", 5))
                            uses[atoi(bj_str(q) + 5)]++;
                }
        auto need = [&](int id) {
            int amount = Int(bj_get(bj_get(map, "items"), std::to_string(id).c_str()), "amount", 1);
            if (g_doors)
                return uses[id] == 1 ? std::max(1, amount) : 1;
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
                    todo.push_back({Room(Str(d, "target")), !g_doors && nr && Int(d, "segmentOrder", 0) >= 2 ? 1 : c});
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
            if (!g_doors && Int(next, "segmentOrder", 0) >= 2)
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
        {
            auto d = decisions.find(name);   // (door rando: a key the run's map no longer requires stays where it was)
            if (g_doors && d != decisions.end() && d->second.find("\"keep\":\"a key nothing requires\"") != std::string::npos)
                continue;
            if (!brn::ItemOf(cat, item).Kind.compare(0, 4, "key/") && !picked.count(name))
                miss += " " + name + " (" + brn::ItemOf(cat, item).Name + ")";
        }
        return miss;
    }
}

namespace
{
    void Json(const BjNode* n, std::string& o)
    {
        switch (n->type)
        {
        case BJ_NULL: o += "null"; break;
        case BJ_BOOL: o += n->b ? "true" : "false"; break;
        case BJ_NUM: o += n->s; break;
        case BJ_STR: o += brn::JsonString(n->s); break;
        default:
            o += n->type == BJ_ARR ? '[' : '{';
            for (const BjNode* k = n->kid; k; k = k->next)
            {
                if (k != n->kid)
                    o += ',';
                if (n->type == BJ_OBJ)
                    o += brn::JsonString(k->key) + ":";
                Json(k, o);
            }
            o += n->type == BJ_ARR ? ']' : '}';
        }
    }
    std::string Field(const std::string& v, const char* key)   // a decision's string field ("" none)
    {
        size_t p = v.find(std::string("\"") + key + "\":\"");
        if (p == std::string::npos)
            return "";
        p += strlen(key) + 4;
        return v.substr(p, v.find('"', p) - p);
    }

    // the map as run.json's door decisions make it (plain code over the map and the decisions, not the door stage), and
    // the door checks; issues appended to why
    BjNode* DoorMap(const BjNode* map, const std::map<std::string, std::string>& decisions, std::string& why)
    {
        std::set<std::string> removed;
        auto rm = decisions.find("doors/removed");
        for (size_t p = rm == decisions.end() ? std::string::npos : 0; p != std::string::npos && (p = rm->second.find('"', p)) != std::string::npos;)
        {
            size_t e = rm->second.find('"', p + 1);
            removed.insert(rm->second.substr(p + 1, e - p - 1));
            p = e + 1;
        }
        const BjNode* rooms = bj_get(map, "rooms");
        auto twin = [&](const std::string& r) { return Str(bj_get(rooms, r.c_str()), "twin"); };
        std::map<std::string, std::set<std::string>> into;   // room -> the rooms its doors lead into
        std::string o = "{";
        for (const BjNode* m = map->kid; m; m = m->next)
        {
            o += (m == map->kid ? "" : ",") + brn::JsonString(m->key) + ":";
            if (strcmp(m->key, "rooms"))
            {
                Json(m, o);
                continue;
            }
            o += "{";
            bool firstRoom = true;
            for (const BjNode* r = m->kid; r; r = r->next)
            {
                if (removed.count(r->key))
                    continue;
                o += (firstRoom ? "" : ",") + brn::JsonString(r->key) + ":{";
                firstRoom = false;
                for (const BjNode* x = r->kid; x; x = x->next)
                {
                    o += (x == r->kid ? "" : ",") + brn::JsonString(x->key) + ":";
                    if (strcmp(x->key, "doors"))
                    {
                        Json(x, o);
                        continue;
                    }
                    o += "[";
                    for (const BjNode* d = x->kid; d; d = d->next)
                    {
                        if (d != x->kid)
                            o += ",";
                        std::string id = std::string(r->key) + ":" + std::to_string(Int(d, "id", -1));
                        auto dec = decisions.find("doors/" + id);
                        if (!InGame(d) || dec == decisions.end())
                        {
                            if (InGame(d) && !Str(d, "target").empty())   // (a door never moved: its target is in the run)
                            {
                                std::string t = Room(Str(d, "target"));
                                if (removed.count(t))
                                    why += " stale exit " + id + " -> " + Str(d, "target") + " (removed)";
                                into[r->key].insert(t);
                            }
                            Json(d, o);
                            continue;
                        }
                        // a moved door: everything but target, kind, requires2 as the map; those from the decision
                        o += "{";
                        for (const BjNode* y = d->kid; y; y = y->next)
                            if (strcmp(y->key, "target") && strcmp(y->key, "kind") && (dec->second != "\"sealed\"" || strcmp(y->key, "requires2")))
                            {
                                o += brn::JsonString(y->key) + ":";
                                Json(y, o);
                                o += ",";
                            }
                        if (dec->second == "\"sealed\"")
                        {
                            o += "\"kind\":\"blocked\"}";
                            if (Int(d, "id", -1) >= 255)
                                why += " ~script-only sealed " + id;
                            continue;
                        }
                        std::string t = Field(dec->second, "target"), kind = Field(dec->second, "kind");
                        if (!kind.empty())
                            o += "\"kind\":" + brn::JsonString(kind) + ",";
                        o += "\"target\":" + brn::JsonString(t) + "}";
                        if (Room(t) == r->key)
                            why += " self-loop " + id;
                        if (removed.count(Room(t)) || !bj_get(rooms, Room(t).c_str()))
                            why += " stale exit " + id + " -> " + t;
                        auto back = decisions.find("doors/" + t);
                        if (back == decisions.end() || Field(back->second, "target") != id)
                            why += " one-sided " + id + " -> " + t;
                        into[r->key].insert(Room(t));
                    }
                    o += "]";
                }
                o += "}";
            }
            o += "}";
        }
        o += "}";
        for (const auto& [r, ts] : into)
            for (const std::string& t : ts)
                if (!twin(t).empty() && ts.count(twin(t)) && t < twin(t))
                    why += " two visits " + r + " -> " + t + " and " + twin(t);
        char err[160];
        BjNode* n = bj_parse(o.c_str(), o.size(), err, sizeof(err));
        if (!n)
            why += std::string(" the door map does not parse: ") + err;
        return n;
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
    const bool doors = argc > 4 && strstr(argv[4], "doors");   // (M8: door rando on; "doors,locks" both)
    v[(size_t)brn_def_find(&def, "doors/random")] = doors;
    if (argc > 4 && strstr(argv[4], "locks"))
    {
        v[(size_t)brn_def_find(&def, "locks/random")] = 1;
        if (argc > 5)   // (a percent's value is its step index)
        {
            const BrnItem& it = def.item[brn_def_find(&def, "locks/ratio")];
            v[(size_t)brn_def_find(&def, "locks/ratio")] = (atoi(argv[5]) - it.min) / it.step;
        }
    }
    BjNode* presets = argc > 4 && strstr(argv[4], "presets") ? bj_parse(kPresets, sizeof(kPresets) - 1, err, sizeof(err)) : nullptr;
    int fails = 0, unreached = 0, worstAttempts = 0, worstSeed = 0, doorFails = 0, scriptSealed = 0, doorAttempts = 0, maxLines = 0;
    g_doors = doors;
    unsigned long long maxSteps = 0, checks = 0, stepsSum = 0;
    int maxStepsSeed = 0, barChecks = 0;   // (barChecks: the noItems slots looked at)
    std::map<int, int> attemptsHist;
    for (int s = first; s < first + seeds; s++)
    {
        if (presets)
        {
            const BjNode* p = bj_at(presets, (s - first) % presets->n);
            BrnCounts c = brn_cfg_read(&def, bj_get(p, "config"), v.data());
            if (c.ignored || v[(size_t)brn_def_find(&def, "doors/random")] != doors)   // (the walk goes by the mode's doors)
                printf("FAIL the preset %s: %d values not known, or not with random doors\n", bj_str(bj_get(p, "name")), c.ignored), fails++;
        }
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
        if (getenv("BRN_DECISIONS"))   // (debug: run.json's decisions, one a line)
            for (const auto& [name, val] : mod.Decisions())
                printf("decision %s = %s\n", name.c_str(), val.c_str());
        for (size_t p = 0; (p = t.find('\n', p)) != std::string::npos; p++)
        {
            const char* l = t.c_str() + p + 1;
            unsigned long long st;
            if (!strncmp(l, "retry: keys", 11))
                attempts++;
            else if (!strncmp(l, "retry: doors", 12))
                doorAttempts++;
            else if (sscanf(l, "keys: softlock check %*d: %llu of", &st) == 1)
            {
                checks++, stepsSum += st;
                if (st > maxSteps)
                    maxSteps = st, maxStepsSeed = s;
            }
        }
        attemptsHist[attempts]++;
        // no key in a room whose script starts something with it at once (the map's noItems)
        for (const brn::Slot& x : brn::ReadSlots(map, cat, doors))
        {
            auto dec = mod.Decisions().find(x.Name);
            for (const auto& [place, e] : x.Entries)
                for (const BjNode* b = Kids(bj_get(bj_get(map, "rooms"), place.c_str()), "noItems"); b; b = b->next)
                {
                    int id;
                    if (bj_fixed(b, 1, &id) || dec == mod.Decisions().end())
                        continue;
                    barChecks++;
                    if (GivenItem(dec->second) == id)
                    {
                        printf("FAIL seed %d: item %d in %s, a room whose noItems has it\n", s, id, x.Name.c_str());
                        fails++;
                    }
                }
        }
        int n = 0;
        for (const auto& [name, val] : mod.Decisions())
            n += !name.compare(0, 6, "locks/");
        nlocks += n, lockedSeeds += n > 0;
        if (attempts > worstAttempts)
            worstAttempts = attempts, worstSeed = s;
        maxLines = std::max(maxLines, (int)mod.LockLines.size());
        if (mod.LockLines.size() > 1024)   // (host/modpack.h PACK_LOCKS: the game reads no more)
        {
            printf("FAIL seed %d: %d [locks] lines, the game reads 1024\n", s, (int)mod.LockLines.size());
            doorFails++;
        }
        if (doors)
        {
            std::string why;
            BjNode* dm = DoorMap(map, mod.Decisions(), why);
            std::string hard;
            for (size_t p = 0; p < why.size();)   // (the "~" items are counts, not failures)
            {
                size_t e = why.find(' ', p + 1);
                std::string item = why.substr(p, e == std::string::npos ? std::string::npos : e - p);
                if (item.find('~') != std::string::npos)
                    scriptSealed++;
                p = e == std::string::npos ? why.size() : e;
            }
            for (const char* bad : {" stale exit", " self-loop", " one-sided", " two visits", " the door map"})
                if (why.find(bad) != std::string::npos)
                    hard = why;
            std::set<std::string> kept;   // (a key kept in a slot the run's map does not have: a given up layout's)
            for (const brn::Slot& x : dm ? brn::ReadSlots(dm, brn::ReadCatalogue(dm), true) : std::vector<brn::Slot>())
                kept.insert(x.Name);
            for (const auto& [name, val] : mod.Decisions())
                if (dm && val.find("a key nothing requires") != std::string::npos && !kept.count(name))
                    hard += " stale " + name;
            if (!hard.empty())
            {
                printf("FAIL seed %d: doors:%s\n", s, hard.c_str());
                doorFails++;
            }
            if (dm && s - first < reach)
            {
                std::string miss = Reach(dm, brn::ReadCatalogue(dm), mod.Decisions());
                if (!miss.empty())
                {
                    printf("FAIL seed %d: the walk does not reach:%s\n", s, miss.c_str());
                    if (getenv("BRN_DUMP"))
                        printf("%s\n", log.Text().c_str());
                    unreached++;
                }
            }
            bj_free(dm);
        }
        else if (s - first < reach)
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
    printf("\nnoItems: %d slots looked at\n", barChecks);
    if (argc > 4)
        printf("locks: %d in all, %d seeds with locks\n", nlocks, lockedSeeds);
    if (doors)
        printf("doors: %d seeds failed the door checks (stale exit, self-loop, one-sided, two visits); door layouts retried %d times; "
               "sealed script-only doors %d; [locks] lines at most %d\n", doorFails, doorAttempts, scriptSealed, maxLines);
    bj_free(map);
    return fails || unreached || doorFails || !barChecks ? 1 : 0;
}
