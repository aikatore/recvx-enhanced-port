// The key items: classic staging's KeyRandomizer (CS/KeyRandomizer.cs at 9f86215, MIT, Ted John) ported onto the CVX
// map: the map becomes a routing graph (rooms, doors with their requires2, item slots, keys of the catalogue's kinds),
// common's RouteFinder (pc/biorand/routing, untouched) places the keys with its softlock check, and every slot that got
// one gives it. The random numbers are the native generator's: the route's seed is the stream keys/a<attempt> (plan
// §3.2), and inside the route finder every choice is a priority of a stable label (a slot is named by its decision,
// items/<place>/<flag>; keys and rooms by name). Where CVX forces something else (each listed with its reason in
// docs/BIORAND_INGAME.md "M6"):
//  - two inventories: Claire's and Chris's. CVX switches the player at the no-return door 7060 -> 70A0 (the map's
//    segmentOrder 2); what Claire carries never reaches Chris (only the item box is shared, and nothing may depend on
//    the player boxing a key for him). The rooms are split into segments at the no-return doors as staging's
//    GetSegmentTree does; a segment behind the switch is Chris's. Every key exists once per character (a requirement
//    in Chris's rooms needs Chris's copy), and a slot takes only its character's keys (the slot's group: 2 Claire, 4
//    Chris; the map gives slots no group). A flag in two places (4000 and 80C0) is one slot in its first segment's
//    place (two edges would make it a passage between them). So the route places a key a second time for Chris
//    where both need it: the Eagle Plate (two in all: classic's quantity without door rando), the music box plate, the
//    octa valve handle, the three proofs, the extinguisher;
//  - the map's requirement lists are classic's "has the key" lists (classic's ItemRandomiser walked them with a set of
//    items had): one lock is often listed on the door and on every item behind it (the Emblem Card on 8 entries, the
//    Octa Valve Handle on 7). Routed as consumable, each entry would take a copy of its own (8 Emblem Cards) and the
//    softlock check would try every order of them (out of its steps on most attempts). So a key routes as reusable
//    (staging's discard keys: the game takes it away after its use), the Eagle Plate as removable (IntelOrca: CVX's
//    only removable key); a consumable key used in both characters' parts still gets a copy for each;
//  - a room's own requires2 (classic's room "requires": a key used in the room that opens no door of the map) becomes
//    one of staging's room flags: an edge from the room to a node of its own, so the route places the key;
//  - an item a requirement names that is no key in the catalogue (the Shotgun, 8060 and A1A0) is routed as a key
//    (classic placed it as one; only Chris's rooms name it, so the start inventory, Claire's, never has it: the key
//    route depends on no inventory option);
//  - a slot marked fixed keeps its key (the game's script needs it there): a requirement of that key is the slot's
//    flag instead (reached: the key is in hand);
//  - the slots of a key nothing requires (the Lighter, the Luger Replica) keep it: the route would never place it and
//    the game would lose the item;
//  - documents, special and unknown items keep their slots, as the item stage does (staging's documents off);
//  - two doors joining the same two rooms the same way (4100 -> 4120 by trigger 1, and by trigger 3 with the Emblem
//    Card) are one edge, the one with fewer requirements, of as many the lower requirement text (the graph has one edge
//    per pair, and both directions must pick the same door: two locks of the run on 5010 <-> 5020's two doors);
//  - a door's requirements are the lock stage's where it locked the door (locks.cpp: the lock's key);
//  - the back side of a no-return door (70A0 -> 7060: no exit on the disc) is no edge (staging's maps mark it blocked);
//  - the other side of a door locked from one side (1080 -> 1090 locked; 1090 -> 1080 plain in the map) opens it from
//    there only: staging's "unlock" (the map leaves it plain; as a plain two-way edge the locked side was passable);
//  - a room's noItems (the map) are keys its slots never get: a script that reacts at once to the item in the bag would
//    start in the pickup itself (the Hemostatic in 1000, Rodrigo's scene). Each such key has a group bit of its own, which
//    every slot has but that room's;
//  - the catalogue's CVX amount counts copies (ReCvItemHelper's GetItemQuantity), not a stack: a key only one
//    character needs is required that many times at each use (the Wing Object: four), one both need once per
//    character (the split gives the copies); a key slot gives one (the game's own amount), the Gold Lugers excepted:
//    they are loaded with 1..15 rounds (the user's wish: they fire before they open their door).
// With door rando (M8, docs/BIORAND_INGAME.md) the map is the door stage's (Map()): one character, Claire, all the way
// (classic's door helper keeps her from becoming Chris); the catalogue's amount is the copies in the game, needed at once
// only for a key one entry requires (the dragonfly's four wings), the copies the route leaves out put into routed slots
// of their own; the Eagle Plate routes as reusable (common's GetRemovableKeyCount made its doors free on door rando's
// layouts); an entry requiring a room the run removed is left out; a door whose other side is out of the game is one
// way, and the far side of an unblock door no edge. A dead end no key opens ends the attempts at once (ClassicRandomizer).
#include "items.h"

#include "classic_randomizer.h"
#include "rng.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>

namespace brn
{
    namespace rt = biorand::routing;

    namespace
    {
        const char* const kChar[] = {"Claire", "Chris"};
        constexpr int kSwitchOrder = 2;   // the no-return door's segmentOrder where the player becomes Chris (cvx_map.json)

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
        // the map entry is in the game (staging's Map.For(filter): with or without door rando)
        bool InGame(const BjNode* e, bool doors) { return SlotInGame(e, doors); }
        // "ROOM:door" / "ROOM"
        std::string TargetRoom(const std::string& t) { return t.substr(0, t.find(':')); }
        int TargetId(const std::string& t) { return t.find(':') == std::string::npos ? -1 : atoi(t.c_str() + t.find(':') + 1); }

        // CS/KeyRandomizer.cs GetSegmentTree: the rooms reached from the start without passing a no-return door are a
        // segment, each no-return door begins a child segment (every room in the first segment that reaches it); a
        // segment's character is its parent's, Chris's from the switch on
        struct Segments
        {
            std::map<std::string, int> Of;   // room -> segment
            std::vector<int> Char;           // segment -> character
            std::vector<std::string> First;  // segment -> its first room
        };
        Segments SegmentTree(const BjNode* map, const std::string& start, bool doors)
        {
            Segments sg;
            const BjNode* rooms = bj_get(map, "rooms");
            std::function<void(const std::string&, int)> visitSegment;
            std::function<void(const std::string&, int)> visitRoom = [&](const std::string& room, int seg) {
                if (!bj_get(rooms, room.c_str()) || sg.Of.count(room))
                    return;
                sg.Of[room] = seg;
                for (const BjNode* d = Kids(bj_get(rooms, room.c_str()), "doors"); d; d = d->next)
                {
                    std::string kind = Str(d, "kind"), target = TargetRoom(Str(d, "target"));
                    if (!InGame(d, doors) || kind == "blocked" || target.empty())
                        continue;
                    if (kind == "noreturn")
                    {
                        if (!sg.Of.count(target) && bj_get(rooms, target.c_str()))
                        {
                            // (door rando: Claire's all the way - classic's door helper keeps her from becoming Chris)
                            sg.Char.push_back(!doors && Int(d, "segmentOrder", 0) >= kSwitchOrder ? 1 : sg.Char[(size_t)seg]);
                            sg.First.push_back(target);
                            visitSegment(target, (int)sg.Char.size() - 1);
                        }
                    }
                    else
                        visitRoom(target, seg);
                }
            };
            visitSegment = [&](const std::string& room, int seg) { visitRoom(room, seg); };
            sg.Char.push_back(0);
            sg.First.push_back(start);
            visitSegment(start, 0);
            return sg;
        }
    }

    // CS/KeyRandomizer.cs Randomize
    void ClassicRandomizer::Keys()
    {
        if (!Switch("items/random"))   // (staging runs the key and item randomizers together, under items/random)
        {
            Vanilla("keys", "off");
            return;
        }
        _mod.KeySlots.clear(), _mod.Erase("items");   // (a layout given up before this one kept other keys)
        const Catalogue cat = ReadCatalogue(Map());
        const std::vector<Slot> slots = ReadSlots(Map(), cat, DoorRando());
        const BjNode* rooms = bj_get(Map(), "rooms");
        std::string start;
        for (const BjNode* be = Kids(Map(), "beginEndRooms"); be; be = be->next)
            if (InGame(be, DoorRando()) && start.empty())
                start = Str(be, "start");
        if (!bj_get(rooms, start.c_str()))
            throw GenFailure("The map has no start room");
        const Segments sg = SegmentTree(Map(), start, DoorRando());
        auto charOf = [&](const std::string& room) {
            auto s = sg.Of.find(room);
            return s == sg.Of.end() ? 0 : sg.Char[(size_t)s->second];
        };
        auto segOf = [&](const std::string& room) {
            auto s = sg.Of.find(room);
            return s == sg.Of.end() ? (int)sg.Char.size() : s->second;
        };
        for (size_t i = 0; i < sg.First.size(); i++)
        {
            int n = 0;
            for (const auto& [room, s] : sg.Of)
                n += s == (int)i;
            _log.Linef("keys: segment %d from %s: %d rooms, %s's", (int)i, sg.First[i].c_str(), n, kChar[sg.Char[i]]);
        }

        // every item a requirement names, and which characters' rooms name it
        std::set<int> required;
        std::map<int, int> byChars;   // item -> bit per character
        std::map<int, int> uses;      // item -> the map entries requiring it
        for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
        {
            auto scan = [&](const BjNode* e) {
                for (const std::string& q : Requires(e))
                    if (StartsWith(q, "item("))
                    {
                        required.insert(atoi(q.c_str() + 5));
                        byChars[atoi(q.c_str() + 5)] |= 1 << charOf(r->key);
                        uses[atoi(q.c_str() + 5)]++;
                    }
            };
            scan(r);
            for (const BjNode* d = Kids(r, "doors"); d; d = d->next)
                if (InGame(d, DoorRando()))
                    scan(d);
            for (const BjNode* e = Kids(r, "items"); e; e = e->next)
                if (InGame(e, DoorRando()))
                    scan(e);
        }
        // the copies a use takes: a key only one character needs, the catalogue's amount (CVX: copies, classic's
        // GetItemQuantity; the dragonfly takes four Wing Objects at once); a key both need gets one per character from
        // the split (the Eagle Plate's two without door rando, classic's quantity), so one at each use
        // With door rando (one character, Claire's: M8) the amount is the copies in the game (classic's
        // GetItemQuantity with RandomDoors: the Eagle Plate 3, the music box plate 2, the octa valve handle 2, the
        // wing object 4): a key one entry requires needs them all at once (the dragonfly's four wings), any other one
        // at each use (one per use of a consumable; a reusable or removable one serves every use), and the copies the
        // route does not place are put into slots of their own after it (extras: the Eagle Plate's two)
        auto amountOf = [&](int id) {
            int amount = 1;
            bj_fixed(bj_get(bj_get(bj_get(Map(), "items"), std::to_string(id).c_str()), "amount"), 1, &amount);
            return std::max(1, amount);
        };
        auto copies = [&](int id) {
            if (DoorRando())
                return uses[id] == 1 ? amountOf(id) : 1;
            return byChars[id] == 3 ? 1 : amountOf(id);
        };

        // the slots the route may fill; the fixed key slots; the slots of keys nothing requires (kept)
        std::vector<const Slot*> open;
        std::map<int, const Slot*> fixedKey;   // key item -> its fixed slot
        for (const Slot& s : slots)
        {
            bool key = StartsWith(ItemOf(cat, s.Item).Kind, "key/");
            if (s.Fixed && key)
                fixedKey[s.Item] = &s;
            if (!s.Keep.empty())
                continue;
            if (key && !required.count(s.Item))
            {
                _mod.KeySlots.insert(s.Key);
                _mod.Set(s.Name, "{\"amount\":" + std::to_string(s.Amount) + ",\"item\":" + std::to_string(s.Item) + ",\"keep\":\"a key nothing requires\"}");
                _log.Linef("%s: %s kept (a key no door or item of the map requires; %s)", s.Name.c_str(), ItemOf(cat, s.Item).Name.c_str(), s.Room.c_str());
                continue;
            }
            open.push_back(&s);
        }

        // the keys some room's slots never get (noItems), a group bit each (behind the characters' 2 and 4), and a slot's
        std::map<int, int> barBit;
        for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
            for (const BjNode* n = Kids(r, "noItems"); n; n = n->next)
            {
                int id;
                if (bj_fixed(n, 1, &id))
                    throw GenFailure(std::string("The map's noItems of ") + r->key + " is no list of item ids");
                barBit.emplace(id, 0x100 << barBit.size());
            }
        if (barBit.size() > 16)
            throw GenFailure("The map's noItems name more keys than there are group bits");
        auto slotBits = [&](const Slot& s) {
            int bits = 0;
            for (const auto& [id, bit] : barBit)
                bits |= bit;
            for (const auto& x : s.Entries)
                for (const BjNode* n = Kids(bj_get(rooms, x.first.c_str()), "noItems"); n; n = n->next)
                {
                    int id;
                    if (!bj_fixed(n, 1, &id))
                        bits &= ~barBit.at(id);
                }
            return bits;
        };
        auto keyBit = [&](int id) { auto b = barBit.find(id); return b == barBit.end() ? 0 : b->second; };

        std::string routeLog;
        std::map<std::string, int> keyGive;   // slot name -> key item (the successful attempt's)
        Attempts("keys", [&](int attempt) {
            rt::GraphBuilder gb;
            std::map<std::pair<int, int>, rt::Key> keyOf;   // (item, character) -> key, made at its first requirement
            std::map<int, int> itemOfKey;                   // key id -> item
            auto key = [&](int id, int ch) -> rt::Key {
                auto k = keyOf.find({id, ch});
                if (k != keyOf.end())
                    return k->second;
                const ItemDef& d = ItemOf(cat, id);
                std::string name = (d.Name.empty() ? "item " + std::to_string(id) : d.Name) + (ch ? " (Chris)" : "");
                // (door rando: the Eagle Plate routes as reusable. common's RouteFinder.GetRemovableKeyCount counts the
                // plates a door needs along the cheapest way back to the start whatever else that way needs, so with
                // door rando's layouts a removable key's door often counted 0 and was walked through before any plate
                // was placed - the independent walk found it, seed 504 - reported to IntelOrca. The game's plate is
                // still removable, and door rando puts three in the game)
                rt::Key made = gb.Key(name, (2 << ch) | keyBit(id), d.Kind == "key/removable" && !DoorRando() ? rt::KeyKind::Removable : rt::KeyKind::Reusuable);
                itemOfKey[made.Id] = id;
                return keyOf[{id, ch}] = made;
            };

            std::map<std::string, rt::Node> roomNodes, flagNodes;
            rt::Node startNode = gb.Room("START");
            for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
                roomNodes[r->key] = gb.Room(std::string(r->key) + "|" + Str(r, "name"));
            gb.Door(startNode, roomNodes[start]);

            auto flag = [&](const std::string& name) -> rt::Node {
                auto f = flagNodes.find(name);
                return f != flagNodes.end() ? f->second : (flagNodes[name] = gb.Room(name));
            };
            // an entry's requirements, for the character playing in its room
            auto reqs = [&](const BjNode* e, int ch) {
                std::vector<rt::Requirement> v;
                for (const std::string& r : Requires(e))
                {
                    size_t open_ = r.find('(');
                    std::string arg = open_ == std::string::npos || r.back() != ')' ? "" : r.substr(open_ + 1, r.size() - open_ - 2);
                    if (StartsWith(r, "item("))
                    {
                        int id = atoi(arg.c_str());
                        if (fixedKey.count(id))
                            v.push_back(flag("fixed:" + fixedKey[id]->Name));
                        else
                            for (int n = copies(id); n > 0; n--)
                                v.push_back(key(id, ch));
                    }
                    else if (StartsWith(r, "room(") && roomNodes.count(arg))
                        v.push_back(roomNodes[arg]);
                    else if (StartsWith(r, "flag("))
                        v.push_back(flag(arg));
                    else
                        throw GenFailure("The map has a requirement it cannot route: " + r);
                }
                return v;
            };
            // (door rando: a room the run does not use is gone from the map; an entry that requires it is never reached -
            // staging's roomNodes[r.Value] would throw - so a door, a room flag or a slot behind it is left out)
            auto reachable = [&](const BjNode* e) {
                for (const std::string& r : Requires(e))
                    if (StartsWith(r, "room(") && !bj_get(rooms, r.substr(5, r.size() - 6).c_str()))
                        return false;
                return true;
            };
            // the in-game door of a room with that trigger id (staging's Map.GetOtherSide)
            auto door = [&](const std::string& room, int id) -> const BjNode* {
                for (const BjNode* d = Kids(bj_get(rooms, room.c_str()), "doors"); d; d = d->next)
                    if (Int(d, "id", -1) == id && InGame(d, DoorRando()))
                        return d;
                return nullptr;
            };

            // the doors' edges, one per pair of rooms and direction (see the head)
            struct Spec
            {
                rt::Node S, T;
                rt::EdgeKind Kind;
                std::vector<rt::Requirement> Rq;
                std::string Name;
                std::vector<std::string> Text;   // the requirements as the map writes them, sorted (the tie-break)
            };
            std::vector<Spec> specs;
            for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
            {
                rt::Node source = roomNodes[r->key];
                for (const BjNode* d = Kids(r, "doors"); d; d = d->next)
                {
                    std::string target = Str(d, "target"), kind = Str(d, "kind");
                    if (!InGame(d, DoorRando()) || target.empty() || kind == "blocked" || kind == "locked" || !reachable(d))
                        continue;
                    if (!roomNodes.count(TargetRoom(target)))
                        throw GenFailure("The map's door " + std::string(r->key) + " -> " + target + " leads to no room");
                    const BjNode* other = door(TargetRoom(target), TargetId(target));
                    std::string otherKind = other ? Str(other, "kind") : "";
                    if (otherKind == "noreturn" && kind != "noreturn")
                        continue;   // (the back side of a no-return door)
                    // (door rando: the far side of an unblock door is shut until opened from there - staging's maps mark
                    // it blocked, CVX's does not; the unblock side's edge opens it. Without door rando the far side is
                    // only ever met from the unblock side, and its edge stays as M6 made it)
                    if (DoorRando() && otherKind == "unblock" && kind != "unblock")
                        continue;
                    std::vector<rt::Requirement> rq = reqs(d, charOf(r->key));
                    std::vector<std::string> text = Requires(d);
                    std::sort(text.begin(), text.end());
                    if (otherKind == "unblock")   // (the graph library hates it when you have unblock[key] <--> [key])
                        rq.clear(), text.clear();
                    rt::Node t = roomNodes[TargetRoom(target)];
                    // (door rando: a door whose other side is out of the game - a story exit the doorRando filter takes
                    // away, A0F0 -> A200 - is one way; without door rando every such door has its other side)
                    bool lone = DoorRando() && !other && TargetId(target) >= 0;
                    rt::EdgeKind ek = kind == "oneway" || lone                ? rt::EdgeKind::OneWay
                                      : kind == "noreturn"                    ? rt::EdgeKind::NoReturn
                                      : kind == "unblock" || kind == "unlock" || otherKind == "locked" ? rt::EdgeKind::UnlockTwoWay
                                                                              : rt::EdgeKind::TwoWay;
                    auto same = std::find_if(specs.begin(), specs.end(), [&](const Spec& x) { return x.S == source && x.T == t && x.Kind == ek; });
                    // (the fewer requirements; of two as many, the lower text: both directions pick the same door, a lock
                    // on one of the two doors and another key's on the other included)
                    if (same == specs.end())
                        specs.push_back({source, t, ek, rq, std::string(r->key) + " -> " + target, text});
                    else if (rq.size() < same->Rq.size() || (rq.size() == same->Rq.size() && text < same->Text))
                        same->Rq = rq, same->Text = text;
                }
            }
            for (const Spec& x : specs)
                try
                {
                    gb.Edge(x.S, x.T, x.Kind, x.Rq);
                }
                catch (const rt::GraphException& e)
                {
                    throw GenFailure("The map's door " + x.Name + " does not fit the graph: " + e.what());
                }
            for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
                if (bj_get(r, "requires2") && reachable(r))   // (a room's own requirement: a room flag, staging's room.Flags)
                    gb.Edge(roomNodes[r->key], flag("room:" + std::string(r->key)), rt::EdgeKind::TwoWay, reqs(r, charOf(r->key)));
            // the slots: an item node each, in the place of its first segment (a flag in two places, 4000 and 80C0, is
            // one pickup: Claire's, met first; two edges would make the slot a passage between the two places), with its
            // character's keys (the slot's group)
            std::map<int, const Slot*> slotOfNode;
            for (const Slot* s : open)
            {
                const std::pair<std::string, const BjNode*>* home = &s->Entries.front();
                for (const auto& x : s->Entries)
                    if (segOf(x.first) < segOf(home->first))
                        home = &x;
                if (!reachable(home->second))
                    continue;
                rt::Node item = gb.Item(s->Name, (2 << charOf(home->first)) | slotBits(*s), roomNodes[home->first], reqs(home->second, charOf(home->first)));
                slotOfNode[item.Id] = s;
            }
            // a fixed key slot: its flag (reached: the key is in hand), behind the slot's requirements
            for (const auto& [id, s] : fixedKey)
            {
                const std::pair<std::string, const BjNode*>* home = &s->Entries.front();
                for (const auto& x : s->Entries)
                    if (segOf(x.first) < segOf(home->first))
                        home = &x;
                gb.Edge(roomNodes[home->first], flag("fixed:" + s->Name), rt::EdgeKind::TwoWay, reqs(home->second, charOf(home->first)));
            }

            rt::GraphPtr graph = gb.ToGraph();
            uint64_t seed = Rng(_in.Seed, {"keys", "a" + std::to_string(attempt)}).Next64();
            rt::Route route = FindRoute("keys", seed, graph);
            if (!route.AllNodesVisited)
                throw StageFailure("no route reaches every room and slot with the keys placed, or it can softlock");
            keyGive.clear();
            for (const auto& [node, k] : route.ItemToKey.Items())
            {
                auto s = slotOfNode.find(node);
                if (s == slotOfNode.end() || !itemOfKey.count(k))
                    throw GenFailure("Internal error: the route placed a key on no slot");
                keyGive[s->second->Name] = itemOfKey[k];
            }
            routeLog = route.Log;
            if (DoorRando())   // (the copies the route left out: open slots of their own, in key order)
            {
                std::map<int, int> placedOf;
                for (const auto& [name, item] : keyGive)
                    placedOf[item]++;
                for (int id : required)
                {
                    int extra = amountOf(id) - placedOf[id];
                    if (!placedOf[id] || extra <= 0)
                        continue;
                    std::vector<std::pair<uint64_t, const Slot*>> free;
                    std::set<const Slot*> routed;   // (a slot of the route's graph: in a room it reaches, its requirements routed)
                    for (const auto& [node, slot] : slotOfNode)
                        routed.insert(slot);
                    for (const Slot* s : open)
                        if (!keyGive.count(s->Name) && routed.count(s) && (slotBits(*s) & keyBit(id)) == keyBit(id))
                            free.push_back({Priority(_in.Seed, {"keys", "a" + std::to_string(attempt), "extra", id, s->Name}), s});
                    std::sort(free.begin(), free.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second->Name < b.second->Name; });
                    for (int n = 0; n < extra && n < (int)free.size(); n++)
                    {
                        keyGive[free[(size_t)n].second->Name] = id;
                        routeLog += "Extra copy of " + ItemOf(cat, id).Name + " at " + free[(size_t)n].second->Name + "\n";
                    }
                }
            }
        });

        _log.Line("keys: the route (common's RouteFinder log):");
        for (size_t at = 0; at < routeLog.size();)
        {
            size_t nl = routeLog.find('\n', at);
            _log.Line("  " + routeLog.substr(at, nl == std::string::npos ? std::string::npos : nl - at));
            at = nl == std::string::npos ? routeLog.size() : nl + 1;
        }
        int placed = 0;
        for (const Slot* s : open)
        {
            auto g = keyGive.find(s->Name);
            if (g == keyGive.end())
                continue;
            // a key that is also a weapon (the Gold Lugers): loaded with 1..its largest stack of rounds (the catalogue's
            // max, a Handgun's 15: retail gives them none and has no capacity for them), its slot's own stream, so the
            // player can fire them before they open their door (the user's wish). The game reads them from mod.ini
            // ([run] gold_lugers, sub1.c GetItem's pc_pickup_rounds), as a script gives most such slots (no record's
            // wrk_no to carry them); the slot itself gives the game's own amount
            const ItemDef& d = ItemOf(cat, g->second);
            int amount = d.Weapon && d.Max > 0 ? 1 + (int)Rng(_in.Seed, {s->Name, "rounds"}).Below((uint32_t)d.Max) : 1;
            if (d.Weapon && g->second == 33)
                _mod.LugersRounds = amount;
            _mod.KeySlots.insert(s->Key);
            _mod.Slots[s->Key] = {g->second, 1};
            _mod.Set(s->Name, "{\"amount\":" + std::to_string(amount) + ",\"item\":" + std::to_string(g->second) + "}");
            _log.Linef("%s: %s x%d -> %s x%d (%s)", s->Name.c_str(), ItemOf(cat, s->Item).Name.c_str(), s->Amount, d.Name.c_str(), amount,
                       s->Room.c_str());
            placed++;
        }
        _log.Linef("keys: %d placed in %d open slots", placed, (int)open.size());
    }
}
