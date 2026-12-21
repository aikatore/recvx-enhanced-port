// The locks: classic staging's LockRandomizer (CS/LockRandomizer.cs at 9f86215, MIT, Ted John) on the CVX map, with
// the part of staging's RE1 controller that says which doors may take which key (CS/RE1/Re1ClassicRandomizerController.cs
// GetMap, "Locks", without door rando). The random numbers are the native generator's: staging's one "lock" stream
// becomes a key per entity (Priority) - the box route chosen by its rooms, each forced-open candidate by its door, the
// order of the pairs by the pair, a pair's key by the pair and the key - so a decision depends on its own name only
// (plan §3.2-3.3). A pair is named by its lower door, locks/<room>:<door>.
//
// What the stage hands on (staging's AssignDoorLock and SetDoorLocks):
//  - the key stage: a locked door side requires its key (ClassicRandomizer::Requires), so the route places it;
//  - the game: mod.ini [locks], one line per door side and room file (host/modpack.h; pc/glue/doorlock_glue.c enforces
//    them): "<rdt>:<trigger> = key <item> <flag> <hold>" (the door opens once the player used the key on it: ev_flg
//    <flag> set; the game keeps the key in the bag while one of its locks is shut, <hold> remembering a use the game
//    made meanwhile), "side <flag>" (locked from this side until <flag>), "unlock <flag>" (using this side sets it).
//    A lock id k (1..254, staging's) has the flag LockFlag(k): the k-th ev_flg bit no retail script and no C code
//    uses (docs/modding/ROOM_FORMAT.md "Flags"), saved with the game; a key's hold flag comes after the 254.
//
// Where CVX forces something else (each listed with its reason in docs/BIORAND_INGAME.md "M7"):
//  - the generic keys (staging: the catalogue's "discard" items) are the CVX door keys marked discard in cvx_map.json:
//    classic's CVX helper names none (IsRe2ItemIdsDiscardable is false), and its unused Crest Keys have no inventory
//    icon. A CVX room script takes such a key away at its own door; the game keeps it while one of the run's locks of
//    it is shut (the hold flag), so it stays "had" as the route counts it (reusable, M6);
//  - which doors may take a lock (staging's map data, allowedLocks): the CVX map has none, so the controller allows the
//    generic keys on a plain door - an exit by its trigger (id below 255) with no kind, requirement, condition,
//    door-rando filter or randomize false, whose rooms are not story rooms (tag exclude) - and no lock elsewhere.
//    Without area tags every generic key may lock every such door (staging's door-rando branch, not RE1's areas);
//  - a vanilla lock (a key door, a door locked from one side, a puzzle door) is a room script: the lock randomizer
//    cannot take it away, so "Keep Original Locks" off keeps them too (the doors stay unlockable: allowedLocks []);
//  - the pairs are the doors whose targets name each other, as staging's GetDoorPairs; the lock limit rounds half up
//    (staging: Math.Round, half to even); a pair the game locks itself (a side with an item requirement, or locked /
//    unlock) counts towards the limit as staging's pairs with a LockId (CVX's have none: their locks are scripts);
//  - the locks need the item randomizer (staging's would lock doors with the keys left where the disc has them and no
//    route checked: a key could lie behind its own lock).
// With door rando (M8) the map is the door stage's: its locks (lockId, kind unlock / locked) are staging's LockIds, its
// segments' allowedLocks limit the generic keys a door may take, a lock taken away keeps the door's own requirements (a
// CVX door's are its room script's), and its sealed doors get "blocked" lines whether the lock randomizer runs or not.
#include "classic_randomizer.h"
#include "items.h"
#include "rng.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <set>

namespace brn
{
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
        bool InGame(const BjNode* e, bool doors) { return SlotInGame(e, doors); }
        bool HasTag(const BjNode* e, const char* tag)
        {
            for (const BjNode* t = Kids(e, "tags"); t; t = t->next)
                if (bj_str(t) && !strcmp(bj_str(t), tag))
                    return true;
            return false;
        }
        std::string TargetRoom(const std::string& t) { return t.substr(0, t.find(':')); }

        constexpr int kUnlocked = 0, kLocked = 255, kUnlock = 254;   // (CS SetDoorLocks)

        // CS DoorInfo + the door's lock state (CS MapRoomDoor LockId, LockKey, AllowedLocks, Requires2)
        struct Door
        {
            std::string Room, Identity, Target;   // "1040", "1040:1", "1050:0"
            const BjNode* Node = nullptr;
            const BjNode* RoomNode = nullptr;
            int LockId = 0, LockKey = -1;   // 0: none; -1: no key
            std::vector<int> Allowed;       // AllowedLocks ([] : never locked)
            std::vector<std::string> Req;   // Requires2
            bool ReqSet = false;            // AssignDoorLock changed Req
        };
    }

    // the ev_flg bits a lock may use: never referenced by a retail script (rdx.py census) nor by C code (grep
    // bhCkFlg(sys->ev_flg: only bits below 80), below 1024 (all saved); 498 bits
    static int FreeFlag(int n)
    {
        static const int ranges[][2] = {{463, 699}, {701, 803}, {805, 962}};
        for (const auto& r : ranges)
        {
            if (n <= r[1] - r[0])
                return r[0] + n;
            n -= r[1] - r[0] + 1;
        }
        return -1;
    }
    static int LockFlag(int lockId) { return FreeFlag(lockId - 1); }        // lock ids 1..254
    static int HoldFlag(int keyIndex) { return FreeFlag(254 + keyIndex); }   // the generic keys' (at most 244)

    std::vector<std::string> ClassicRandomizer::Requires(const BjNode* e) const
    {
        auto o = _doorRequires.find(e);
        if (o != _doorRequires.end())
            return o->second;
        std::vector<std::string> v;
        for (const BjNode* x = Kids(e, "requires2"); x; x = x->next)
            if (bj_str(x))
                v.push_back(bj_str(x));
        return v;
    }

    // CS/LockRandomizer.cs Randomise
    void ClassicRandomizer::Locks()
    {
        const Catalogue cat = ReadCatalogue(Map());
        const BjNode* rooms = bj_get(Map(), "rooms");
        const uint32_t seed = _in.Seed;
        const std::string L = _lockAttempt ? "locks/a" + std::to_string(_lockAttempt) : "locks";   // (the streams' names)
        // (with the item randomizer only: staging locks doors without it too, its keys then staying where the disc has
        // them, unrouted - a key could end up behind its own lock; the key route is what proves a locked game finishable)
        const bool random = Switch("locks/random") && Switch("items/random"), preserve = Switch("locks/preserve");

        // the generic keys (CS: map.Items where Discard), in id order
        std::vector<int> generic;
        for (const BjNode* it = Kids(Map(), "items"); it; it = it->next)
        {
            const BjNode* d = bj_get(it, "discard");
            if (d && d->type == BJ_BOOL && d->b)
                generic.push_back(atoi(it->key));
        }
        std::sort(generic.begin(), generic.end());

        // GetDoors (every in-game door with an id, rooms and doors in the map's order) and the controller's AllowedLocks
        std::vector<Door> doors;
        std::map<std::string, size_t> byId;
        for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
            for (const BjNode* d = Kids(r, "doors"); d; d = d->next)
            {
                if (!InGame(d, DoorRando()) || Int(d, "id", -1) < 0)
                    continue;
                Door x;
                x.Room = r->key, x.Node = d, x.RoomNode = r;
                x.Identity = x.Room + ":" + std::to_string(Int(d, "id", -1));
                x.Target = Str(d, "target");
                x.Req = Requires(d);
                x.LockId = Int(d, "lockId", 0);   // (a lock door rando made: doors.cpp)
                byId[x.Identity] = doors.size();
                doors.push_back(x);
            }
        auto otherSide = [&](const Door& d) -> Door* {   // (CS Map.GetOtherSide)
            auto o = d.Target.find(':') == std::string::npos ? byId.end() : byId.find(d.Target);
            return o == byId.end() ? nullptr : &doors[o->second];
        };
        if (random)
            for (Door& d : doors)
            {
                const BjNode* t = bj_get(rooms, TargetRoom(d.Target).c_str());
                bool plain = Int(d.Node, "id", 255) < 255 && d.Target.find(':') != std::string::npos && t && Str(d.Node, "kind").empty() &&
                             d.Req.empty() && !bj_get(d.Node, "condition") && !bj_get(d.Node, "doorRando") && !HasTag(d.Node, "segment-end") &&
                             !(bj_get(d.Node, "randomize") && bj_get(d.Node, "randomize")->type == BJ_BOOL && !bj_get(d.Node, "randomize")->b) &&
                             !HasTag(d.RoomNode, "exclude") && !HasTag(t, "exclude");
                if (plain)
                    d.Allowed = generic;
                // (door rando's DistributeLocks: a door may take only the keys of its segment, the map's allowedLocks)
                if (const BjNode* al = bj_get(d.Node, "allowedLocks"))
                {
                    std::vector<int> v;
                    for (int k : d.Allowed)
                        for (const BjNode* a = al->kid; a; a = a->next)
                        {
                            int x;
                            if (!bj_fixed(a, 1, &x) && x == k)
                                v.push_back(k);
                        }
                    d.Allowed = v;
                }
            }
        if (preserve)   // (CS: a door with a lock keeps it; CVX's vanilla locks are room scripts and stay anyway)
            for (Door& d : doors)
                if (d.LockId)
                    d.Allowed.clear();

        // GetDoorPairs: a door and the door its target names, when that one's target names it back (the first found)
        struct Pair
        {
            Door *A, *B;
            std::string Name;   // the lower identity: the decision's name
            std::vector<int> Allowed() const
            {
                std::vector<int> v;
                for (int k : A->Allowed)
                    if (std::find(B->Allowed.begin(), B->Allowed.end(), k) != B->Allowed.end())
                        v.push_back(k);
                return v;
            }
            bool HighPriority() const { return HasTag(A->Node, "lock-priority") || HasTag(B->Node, "lock-priority"); }
        };
        std::vector<Pair> pairs;
        {
            std::set<std::string> left;
            for (const Door& d : doors)
                left.insert(d.Identity);
            for (Door& a : doors)
            {
                if (!left.erase(a.Identity))
                    continue;
                if (left.count(a.Target))
                {
                    left.erase(a.Target);
                    Door* b = &doors[byId[a.Target]];
                    pairs.push_back({&a, b, std::min(a.Identity, b->Identity)});
                }
            }
        }
        auto assign = [&](Door& d, int id, int key) {   // CS AssignDoorLock (id 0: none)
            d.LockId = id, d.LockKey = id ? key : -1, d.ReqSet = true;
            // (staging clears the door's requirements: in RE1 they are its lock. A CVX door's own requirements are its
            // room script's lock, which stays whatever the run does - a door door rando locked keeps them, M8; the doors
            // the lock randomizer locks have none)
            d.Req.clear();
            for (const BjNode* x = Kids(d.Node, "requires2"); x; x = x->next)
                if (bj_str(x))
                    d.Req.push_back(bj_str(x));
            if (id && key != kLocked)
                d.Req.push_back("item(" + std::to_string(key) + ")");
        };

        if (random)
        {
            if (_lockAttempt)
                _log.Linef("locks: attempt %d", _lockAttempt);
            std::string start;
            for (const BjNode* be = Kids(Map(), "beginEndRooms"); be; be = be->next)
                if (InGame(be, DoorRando()) && start.empty())
                    start = Str(be, "start");

            // KeepBoxRouteClear: every keyless route from the start that ends at a box room, the most direct ones, one
            // chosen (the lowest key by its rooms), and no lock on any of its doors
            if (bj_get(rooms, start.c_str()))
            {
                auto next = [&](const std::vector<std::string>& route) {   // (KeylessRoute.Neighbours)
                    std::vector<std::pair<std::string, Door*>> v;
                    for (Door& d : doors)
                        if (d.Room == route.back() && !HasTag(d.Node, "segment-end") && d.Req.empty() && bj_get(rooms, TargetRoom(d.Target).c_str()) &&
                            std::find(route.begin(), route.end(), TargetRoom(d.Target)) == route.end())
                            v.push_back({TargetRoom(d.Target), &d});
                    return v;
                };
                std::set<std::string> together;   // (head.Together: the rooms keyless doors reach from the start)
                for (std::deque<std::string> q{start}; !q.empty(); q.pop_front())
                    for (Door& d : doors)
                        if (d.Room == q.front() && d.Req.empty() && bj_get(rooms, TargetRoom(d.Target).c_str()) && together.insert(TargetRoom(d.Target)).second)
                            q.push_back(TargetRoom(d.Target));
                struct Route
                {
                    std::vector<std::string> Rooms;
                    std::vector<Door*> Doors;
                };
                std::vector<Route> finals;
                for (std::deque<Route> q{Route{{start}, {}}}; !q.empty(); q.pop_front())
                {
                    auto n = next(q.front().Rooms);
                    if (n.empty())
                    {
                        if (HasTag(bj_get(rooms, q.front().Rooms.back().c_str()), "box"))
                            finals.push_back(q.front());
                        continue;
                    }
                    for (auto& [room, door] : n)
                    {
                        Route r = q.front();
                        r.Rooms.push_back(room), r.Doors.push_back(door);
                        q.push_back(r);
                    }
                }
                const Route* chosen = nullptr;
                uint64_t best = 0;
                int candidates = 0;
                for (const Route& r : finals)
                {
                    bool state = false, leaves = false;   // (ContainsButNotAtStart(together))
                    for (const std::string& room : r.Rooms)
                        if (together.count(room))
                            leaves |= state;
                        else
                            state = true;
                    if (leaves)
                        continue;
                    std::string label;
                    for (const std::string& room : r.Rooms)
                        label += (label.empty() ? "" : " -> ") + room;
                    uint64_t p = Priority(seed, {L + "/box-route", label});
                    candidates++;
                    if (!chosen || p < best)
                        chosen = &r, best = p;
                }
                if (chosen)
                {
                    std::string label;
                    for (Door* d : chosen->Doors)
                    {
                        label += " " + d->Identity;
                        for (Door* s : {d, otherSide(*d)})
                            if (s)
                            {
                                s->Allowed.clear();
                                if (s->LockId)
                                    assign(*s, 0, 0);
                            }
                    }
                    _log.Linef("locks: box route kept clear (one of %d):%s", candidates, label.c_str());
                }
                else
                    _log.Linef("locks: box route: none without a key from %s (%d routes end at a box room)", start.c_str(), (int)finals.size());
            }

            // KeepRouteItemful: from the start and every room behind a no-return door, a walk without keys until two item
            // spots are found; where it gets stuck, a lockable door out of the walk (the lowest key) is forced open
            if (bj_get(rooms, start.c_str()))
            {
                std::vector<std::string> starting = {start};
                for (const Door& d : doors)
                    if (Str(d.Node, "kind") == "noreturn" && bj_get(rooms, TargetRoom(d.Target).c_str()))
                        starting.push_back(TargetRoom(d.Target));
                auto countItems = [&](const std::string& room) {
                    int n = 0;
                    for (const BjNode* e = Kids(bj_get(rooms, room.c_str()), "items"); e; e = e->next)
                        if (InGame(e, DoorRando()) && !bj_get(e, "requires2") && !(bj_get(e, "optional") && bj_get(e, "optional")->b))
                            n++;
                    return n;
                };
                for (const std::string& first : starting)
                {
                    std::set<std::string> visited;
                    std::deque<std::string> queue{first};
                    std::vector<Door*> cand;
                    int spots = 0;
                    std::string forced;
                    while (!queue.empty())
                    {
                        std::string room = queue.front();
                        queue.pop_front();
                        if (visited.insert(room).second)
                        {
                            spots += countItems(room);
                            if (spots >= 2)
                                break;
                            for (Door& d : doors)
                            {
                                if (d.Room != room)
                                    continue;
                                std::string kind = Str(d.Node, "kind");
                                if (kind == "noreturn" || kind == "blocked")
                                    continue;
                                if (d.Allowed.empty())
                                {
                                    if (!d.Req.empty())
                                        continue;
                                }
                                else
                                {
                                    cand.push_back(&d);
                                    continue;
                                }
                                if (bj_get(rooms, TargetRoom(d.Target).c_str()))
                                    queue.push_back(TargetRoom(d.Target));
                            }
                        }
                        while (queue.empty() && !cand.empty())   // (staging: a random candidate)
                        {
                            auto pick = std::min_element(cand.begin(), cand.end(), [&](Door* a, Door* b) {
                                return Priority(seed, {L + "/itemful", first, a->Identity}) < Priority(seed, {L + "/itemful", first, b->Identity});
                            });
                            Door* c = *pick;
                            cand.erase(pick);
                            std::string nextRoom = TargetRoom(c->Target);
                            if (!bj_get(rooms, nextRoom.c_str()) || visited.count(nextRoom))
                                continue;
                            c->Allowed.clear();
                            if (Door* o = otherSide(*c))
                                o->Allowed.clear();
                            forced += " " + c->Identity;
                            queue.push_back(nextRoom);
                        }
                    }
                    _log.Linef("locks: items from %s: %d spot%s reached without a key; forced open:%s", first.c_str(), spots, spots == 1 ? "" : "s",
                               forced.empty() ? " none" : forced.c_str());
                }
            }

            // RandomizeLocks: the pairs in key order (the ones tagged lock-priority first) take a lock while the count is
            // under the ratio's share of all pairs; a lock's key is the lowest key among the keys both sides allow
            int ratio = Value("locks/ratio", 10000, 0);
            std::set<int> reserved;
            int numLocks = 0;
            std::vector<Pair*> order;
            auto vanillaLock = [&](const Door* d) {   // (CVX: a room script's lock, no LockId: a key door, a side lock)
                std::string kind = Str(d->Node, "kind");
                for (const std::string& r : d->Req)
                    if (!r.compare(0, 5, "item("))
                        return true;
                return kind == "locked" || kind == "unlock";
            };
            for (Pair& p : pairs)
                if (p.Allowed().empty())
                {
                    int id = p.A->LockId ? p.A->LockId : p.B->LockId;
                    if (id)
                        reserved.insert(id);
                    numLocks += id || vanillaLock(p.A) || vanillaLock(p.B);
                }
                else
                    order.push_back(&p);
            std::deque<int> available;
            for (int k = 1; k <= 254; k++)
                if (!reserved.count(k))
                    available.push_back(k);
            int limit = (int)(((long long)pairs.size() * ratio + 5000) / 10000);
            std::stable_sort(order.begin(), order.end(), [&](const Pair* a, const Pair* b) {
                if (a->HighPriority() != b->HighPriority())
                    return a->HighPriority();
                return Priority(seed, {L + "/order", a->Name}) < Priority(seed, {L + "/order", b->Name});
            });
            _log.Linef("locks: %d door pairs (%d locked in the game), %d lockable, ratio %d/10000: up to %d locks", (int)pairs.size(), numLocks,
                       (int)order.size(), ratio, limit);
            for (Pair* p : order)
            {
                int id = p->A->LockId ? p->A->LockId : p->B->LockId;
                if (numLocks >= limit)
                {
                    assign(*p->A, 0, 0), assign(*p->B, 0, 0);
                    continue;
                }
                if (!id && !available.empty())
                    id = available.front(), available.pop_front();
                if (!id)
                    continue;
                std::vector<int> allowed = p->Allowed();
                int key = *std::min_element(allowed.begin(), allowed.end(), [&](int a, int b) {
                    return Priority(seed, {L, p->Name, "key", a}) < Priority(seed, {L, p->Name, "key", b});
                });
                int keyA = key, keyB = key;
                if (Str(p->A->Node, "kind") == "unblock")   // (staging: the key randomizer and the far side of a blocked door)
                    keyB = kLocked;
                else if (Str(p->B->Node, "kind") == "unblock")
                    keyA = kLocked;
                assign(*p->A, id, keyA), assign(*p->B, id, keyB);
                numLocks++;
            }
        }

        // SetDoorLocks: the key stage's requirements, the decisions, the game's [locks] lines
        int locked = 0;
        for (Door& d : doors)
            if (d.ReqSet)
                _doorRequires[d.Node] = d.Req;
        for (const Pair& p : pairs)
        {
            if (!p.A->LockId && !p.B->LockId)
                continue;
            int id = p.A->LockId ? p.A->LockId : p.B->LockId, key = p.A->LockKey != kLocked ? p.A->LockKey : p.B->LockKey;
            if (key < 0)
                continue;   // (a lock door rando made, opened from its other side: run.json's doors/<door>)
            _mod.Set("locks/" + p.Name, "{\"doors\":[" + JsonString(p.A->Identity) + "," + JsonString(p.B->Identity) + "],\"flag\":" +
                                            std::to_string(LockFlag(id)) + ",\"id\":" + std::to_string(id) + ",\"key\":" + std::to_string(key) + "}");
            _log.Linef("locks/%s: %s <-> %s, lock %d (ev_flg %d), %s", p.Name.c_str(), p.A->Identity.c_str(), p.B->Identity.c_str(), id, LockFlag(id),
                       ItemOf(cat, key).Name.c_str());
            locked++;
        }
        int sealed = 0;
        for (const Door& d : doors)
        {
            const BjNode* seal = bj_get(d.Node, "sealed");
            if (seal && seal->type == BJ_BOOL && seal->b)   // (a door door rando left unconnected: it never opens)
            {
                const BjNode* rdts = bj_get(d.Node, "rdts") ? bj_get(d.Node, "rdts") : bj_get(d.RoomNode, "rdts");
                std::vector<int> trig = {Int(d.Node, "id", -1)};
                if (Int(d.Node, "altId", -1) >= 0)
                    trig.push_back(Int(d.Node, "altId", -1));
                for (const BjNode* r = rdts ? rdts->kid : nullptr; r; r = r->next)
                    for (int t : trig)
                        if (bj_str(r) && t < 255)
                            _mod.LockLines.push_back(std::string(bj_str(r)) + ":" + std::to_string(t) + " = blocked");
                sealed++;
                continue;
            }
            if (!d.LockId)
                continue;
            std::string kind = Str(d.Node, "kind");
            int how = d.Target.empty() ? kLocked : kind == "locked" ? kLocked : kind == "unlock" ? kUnlock : d.LockKey >= 0 ? d.LockKey : kUnlocked;
            if (how == kUnlocked)
                continue;
            int flag = LockFlag(d.LockId);
            std::string what = how == kLocked ? "side " + std::to_string(flag) : how == kUnlock ? "unlock " + std::to_string(flag) : "";
            if (what.empty())
            {
                size_t k = std::find(generic.begin(), generic.end(), how) - generic.begin();
                what = "key " + std::to_string(how) + " " + std::to_string(flag) + " " + std::to_string(k < generic.size() ? HoldFlag((int)k) : 0);
            }
            std::vector<int> trig = {Int(d.Node, "id", -1)};
            if (Int(d.Node, "altId", -1) >= 0)
                trig.push_back(Int(d.Node, "altId", -1));
            const BjNode* rdts = bj_get(d.Node, "rdts") ? bj_get(d.Node, "rdts") : bj_get(d.RoomNode, "rdts");
            for (const BjNode* r = rdts ? rdts->kid : nullptr; r; r = r->next)
                for (int t : trig)
                    if (bj_str(r))
                        _mod.LockLines.push_back(std::string(bj_str(r)) + ":" + std::to_string(t) + " = " + what);
        }
        std::sort(_mod.LockLines.begin(), _mod.LockLines.end());
        if (!random)
            Vanilla("locks", Switch("locks/random") ? "off: the lock randomizer needs the item randomizer" : "off");
        else
            _mod.SetNumber("locks", (uint64_t)locked);
        if (random || !_mod.LockLines.empty())
            _log.Linef("locks: %d locked, %d doors sealed by door rando, %d lines for the game", locked, sealed, (int)_mod.LockLines.size());
    }
}
