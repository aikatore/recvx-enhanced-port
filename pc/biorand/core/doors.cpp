// The doors: classic staging's DoorRandomizer (CS/DoorRandomizer.cs at 9f86215, MIT, Ted John) on the CVX map. Rooms
// that must stay together are one piece (joined by doors that are never moved), and pieces plug together door to door;
// the game is built in segments that end at the story's no-return transitions (the plane, Claire's capture, the lift
// to Antarctica): each segment grows from its start piece door by door until it reaches its end piece, then connects
// its loose doors back to each other (locked from one side) and seals the rest. The rooms a segment does not place go
// into the next segment's bucket; only the rooms no segment places leave the game. The classes and functions are
// staging's (Randomize, GetPieces, CreateSegments, Distribute, TakeRoom, RandomizeSegment, ConnectAnotherDoor,
// ConnectBackDoors, FindConnectBackDoors, PickUnconnectedDoorForSegmentEnd, DistributeLocks, Segment, RoomPiece,
// RoomPieceDoor), so the two read side by side.
//
// The random numbers are the native generator's (plan §3): staging's one "sourceDoor" stream becomes a key per entity
// (Priority), each named by the attempt, the segment, the step and the entity, so a shuffle is an order by key; the
// growth is step by step, so its knock-on effects stay inside the door stage (REQUIREMENTS §10's exception). A failed
// attempt (a segment that cannot reach its end, too few segment ends) is retried with the next attempt's names.
//
// What the stage hands on, as staging's (which edits the map in place): a copy of the map with the doors' new targets,
// the locks door rando makes (a connect-back door and an unblock door's far side: "locked" from one side and "unlock"
// on the other, with a lock id), the sealed doors ("blocked"), the rooms no segment uses removed and every used room
// tagged segment-<n>; the lock and key stages then read that map. The room writer (cvx/doors.cpp) gets the doors whose
// exits change (ModBuilder::DoorWrites); the game enforces the locks and seals (mod.ini [locks], doorlock_glue.c).
//
// Where CVX forces something else (each listed with its reason in docs/BIORAND_INGAME.md "M8"):
//  - a story room (tag exclude: classic's doorRando category, "not door-randomized") keeps its doors, and the doors
//    of other rooms that lead into it stay too: such a door joins the two rooms into one piece as staging's
//    randomize:false does (RE1's map marks both sides; CVX's names the room). A piece is joined both ways (a door
//    known on one side only, 4080 -> "4000", joins too; staging's walk from one side made two pieces sharing rooms);
//  - CVX's segment ends are story transitions inside a piece (6000 -> 7000 the plane, 7060 -> 70A0 Claire's capture,
//    8080 -> A090 the lift to Antarctica; never moved: randomize false), not doors that door rando connects: such a
//    piece is a segment ender, and its doors behind the transition (in the rooms its no-return door leads to) are
//    staging's segment-end doors, the next segment's way on. They stay two-way doors: staging makes its segment-end
//    door no-return and its far side blocked, which the transition already is here;
//  - a door locked from one side (kind locked) and an unblock door, with their other sides, stay too: CVX's one-sided
//    locks are room scripts on both triggers tied to the vanilla pair (RE1's are lock ids the map moves with the door);
//    and so does a door that is script exits only (id 255 and up: a forced story event, 20C0's ladder, A0A0's fall into
//    A0D0): it has no trigger the game's lock could hold shut, so it could be neither locked nor sealed;
//  - a piece is not always open inside (a story transition, a one-sided door kept): a door is a way in (Entry) only
//    when every room of its piece can be walked into from its room (keys aside), a piece whose own fixed doors need a
//    room joins a segment only once that room is used (as staging asks of a door's requirements before it connects
//    out), a key the game keeps in its slot (priority fixed, A100's jewels) counts as its room, and a finished layout
//    in which a kept room cannot be walked into from the start (keys aside) is retried;
//  - Claire's and Chris's visits of one place are two rooms that name each other (7070 and A070, "twin"): no room
//    gets doors into both; and a door whose target a story exit takes as its own ("as": 20E0's submarine arrival
//    takes 5050:0's, setting no room case) leads to a case-0 room only;
//  - a door left unconnected is sealed with a "blocked" lock of the game (the plan's A1: never a door into its own
//    room); staging locks it for good (lock 255, or "blocked" for a door that cannot be unlocked).
//  - staging's RE1 map tags connect-out / connect-back doors and noUnlock doors; CVX's has none, so those branches are
//    ported but idle (and with every unblock door kept, so is the shouldLock of ConnectAnotherDoor).
#include "classic_randomizer.h"
#include "items.h"
#include "rng.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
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
        bool False(const BjNode* o, const char* key)
        {
            const BjNode* b = bj_get(o, key);
            return b && b->type == BJ_BOOL && !b->b;
        }
        std::vector<std::string> Strings(const BjNode* o, const char* key)
        {
            std::vector<std::string> v;
            for (const BjNode* x = Kids(o, key); x; x = x->next)
                if (bj_str(x))
                    v.push_back(bj_str(x));
            return v;
        }
        bool Has(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }
        std::string TargetRoom(const std::string& t) { return t.substr(0, t.find(':')); }
        int TargetId(const std::string& t) { return t.find(':') == std::string::npos ? -1 : atoi(t.c_str() + t.find(':') + 1); }

        // CS MapRoomDoor as the stage changes it
        struct PDoor;
        struct MDoor
        {
            std::string Room;
            int Index = 0, Id = -1;
            const BjNode* Node = nullptr;
            std::string Target, Kind;
            std::vector<std::string> Requires, Tags;
            int LockId = 0;   // 0: none
            bool HasAllowed = false, Sealed = false, Touched = false;
            std::vector<int> Allowed;
            bool Randomize = true;   // (staging's Randomize != false; CVX: see the head)
            bool CaseZero = false;   // a story exit takes this door's target as its own ("as"): it leads to case 0 only
            bool FarSide = false;    // its other side is an unblock door: shut until opened from there (CVX's map does
                                     // not mark it, staging's marks it blocked)
            PDoor* P = nullptr;   // its piece door (a door that can be moved)
            std::string Identity() const { return Room + ":" + std::to_string(Id); }
            bool IsFree() const { return Requires.empty(); }
        };
        struct MRoom
        {
            std::string Key, Name;
            const BjNode* Node = nullptr;
            std::vector<std::string> Tags;
            std::vector<MDoor*> Doors;            // in the game (doorRando filter), the map's order
            std::vector<const BjNode*> Items;     // in the game
            std::string Twin;
        };

        struct Piece;
        struct PDoor   // CS RoomPieceDoor
        {
            Piece* Owner = nullptr;
            MRoom* Room = nullptr;
            MDoor* Door = nullptr;
            PDoor* Target = nullptr;
            bool Sealed = false;
            bool Behind = false;   // (CVX) behind the piece's own no-return transition: a segment-end door
            bool Entry = true;     // (CVX) a way in: every room of its piece can be walked into from it
            std::string Label() const { return Door->Identity(); }
        };
        struct Piece   // CS RoomPiece
        {
            std::vector<MRoom*> Rooms;
            std::vector<PDoor*> Doors;
            Piece* Parent = nullptr;
            bool Ender = false;   // (CVX) holds a segment end (its story transition)
            std::vector<std::string> Needs;   // (CVX) the rooms its own fixed doors require ("room(k)"), outside it
            std::string Label() const { return Rooms[0]->Key; }
            bool HasTag(const char* t) const
            {
                for (const MRoom* r : Rooms)
                    if (Has(r->Tags, t))
                        return true;
                return false;
            }
        };
        struct Segment   // CS Segment
        {
            int Number = 0;
            Piece* Start = nullptr;
            Piece* End = nullptr;
            Segment* Next = nullptr;
            std::vector<Piece*> Used, Unused;
            std::set<int> AvailableLocks;
            bool HasItems = false, HasBox = false;
        };
    }

    class DoorRandomizer
    {
    public:
        DoorRandomizer(const BjNode* map, uint32_t seed, int attempt, GenLog& log) : _map(map), _seed(seed), _a("a" + std::to_string(attempt)), _log(log) {}

        int NumRoomsPermyriad = 5000, NumSegments = 2;
        bool LocksRandom = false;

        void Randomize();
        std::string MapJson() const;   // the map as the stage left it
        void Record(ModBuilder& mod) const;

    private:
        const BjNode* _map;
        uint32_t _seed;
        std::string _a;
        GenLog& _log;
        std::vector<std::unique_ptr<MDoor>> _doors;
        std::vector<std::unique_ptr<MRoom>> _rooms;
        std::map<std::string, MRoom*> _roomBy;
        std::vector<std::unique_ptr<PDoor>> _pdoors;
        std::vector<std::unique_ptr<Piece>> _pieces;
        std::vector<std::unique_ptr<Segment>> _segments;
        std::vector<Piece*> _allRooms, _includedRooms;
        std::map<Piece*, std::vector<Piece*>> _roomDependencies;   // (CS GroupDictionary; looked up, never walked)
        std::deque<int> _lockIds;
        std::set<std::string> _removed;
        int _connections = 0;
        std::map<std::string, std::string> _fixedKey;   // "item(k)" of a key the game keeps in its slot -> "room(<its room>)"

        // (CVX) requirements as the stage weighs them: a key kept in its slot (priority fixed, M6: the Blue and Red
        // Jewels in A100) is that room reached, a room requirement (staging's IsCoupled and AreRequirementsMet see it)
        std::vector<std::string> Weigh(const std::vector<std::string>& req) const
        {
            std::vector<std::string> v = req;
            for (const std::string& r : req)
            {
                auto f = _fixedKey.find(r);
                if (f != _fixedKey.end())
                    v.push_back(f->second);
            }
            return v;
        }

        // a shuffle (CS Extensions.Shuffle): the order of a per-entity key named by scope and the entity's label
        template <class T> std::vector<T*> Shuffle(std::vector<T*> v, const std::vector<std::string>& scope) const
        {
            std::vector<std::pair<uint64_t, T*>> k;
            for (T* x : v)
            {
                uint64_t h = 0;
                std::string name = _a;
                for (const std::string& s : scope)
                    name += "/" + s;
                h = Priority(_seed, {"doors", name, x->Label()});
                k.push_back({h, x});
            }
            std::stable_sort(k.begin(), k.end(), [](const auto& p, const auto& q) {
                return p.first != q.first ? p.first < q.first : p.second->Label() < q.second->Label();
            });
            std::vector<T*> out;
            for (auto& p : k)
                out.push_back(p.second);
            return out;
        }
        [[noreturn]] void Fail(const std::string& why) const { throw StageFailure(why); }

        // (CS Segment) queries
        bool AreRequirementsMet(const Segment& s, const std::vector<std::string>& req) const;
        std::vector<PDoor*> SegmentDoors(const Segment& s) const;
        std::vector<PDoor*> UnconnectedDoors(const Segment& s) const;
        std::vector<PDoor*> AvailableDoors(const Segment& s) const;
        void UseRoom(Segment& s, Piece* p) const;
        std::vector<Segment*> All() const;

        // (CS RoomPieceDoor)
        bool IsConnectable(const PDoor* d) const { return !d->Sealed && d->Door->Randomize && d->Door->Kind != "blocked"; }
        bool IsSegmentEnd(const PDoor* d) const { return d->Behind && d->Owner->Ender; }
        bool MustConnectOut(const PDoor* d) const
        {
            return d->Door->Kind == "unblock" || Has(d->Door->Tags, "connect-out") || Has(d->Door->Tags, "connect-back") || !d->Door->IsFree();
        }
        static bool CanBeLocked(const PDoor*) { return true; }   // (CVX's map has no noUnlock door)
        std::vector<PDoor*> OtherAvailableDoors(const PDoor* d, bool freeOnly) const
        {
            std::vector<PDoor*> v;
            for (PDoor* x : d->Owner->Doors)
                if (x != d && !x->Sealed && !Has(x->Door->Tags, "connect-back") && (!freeOnly || x->Door->IsFree()))
                    v.push_back(x);
            return v;
        }
        void Connect(PDoor* a, PDoor* b, int lockId);
        static void Seal(PDoor* d)
        {
            if (d->Sealed)
                throw GenFailure("Internal error: door " + d->Label() + " sealed twice");
            d->Sealed = true;
        }
        bool LeadsInto(const MRoom* a, const std::string& room, bool connected) const;
        bool TwinClash(const MRoom* a, const MRoom* b) const;
        // (CVX) joining doors a and b breaks a rule of the game: a twin clash, or a story exit that takes a's target
        // ("as": 20E0's submarine arrival takes 5050:0's) would load the room with the wrong case - the exit sets none,
        // so such a door leads only to a room whose first file is case 0
        bool Clash(const PDoor* a, const PDoor* b) const
        {
            return TwinClash(a->Room, b->Room) || (a->Door->CaseZero && b->Room->Key.back() != '0') ||
                   (b->Door->CaseZero && a->Room->Key.back() != '0');
        }
        static bool IsConnectedTo(const Piece* p, const Piece* other)
        {
            if (p == other)
                return true;
            for (const PDoor* d : p->Doors)
                if (d->Target && d->Target->Owner == other)
                    return true;
            return false;
        }

        void Load();
        void GetPieces();
        Segment* CreateSegments(int n);
        void Distribute(Segment* head, const std::vector<Piece*>& rooms, const char* what);
        std::vector<Piece*> TakeRoom(Piece* room);
        int GetNextLockId()
        {
            if (_lockIds.empty())
                Fail("no lock id left");
            int id = _lockIds.front();
            _lockIds.pop_front();
            return id;
        }
        void RandomizeSegment(Segment& s);
        bool ConnectAnotherDoor(Segment& s, bool ensureFreeDoor, int step);
        bool ConnectBackDoors(Segment& s, PDoor* source, Piece* target, int step);
        std::vector<PDoor*> FindConnectBackDoors(Piece* head, PDoor* tail) const;
        PDoor* PickUnconnectedDoorForSegmentEnd(Segment& s) const;
        void DistributeLocks(Segment* head);
    };

    // ---------------------------------------------------------------- the map in
    void DoorRandomizer::Load()
    {
        for (const BjNode* r = Kids(_map, "rooms"); r; r = r->next)
        {
            auto room = std::make_unique<MRoom>();
            room->Key = r->key, room->Name = Str(r, "name"), room->Node = r, room->Tags = Strings(r, "tags"), room->Twin = Str(r, "twin");
            int i = 0;
            for (const BjNode* d = Kids(r, "doors"); d; d = d->next, i++)
            {
                if (!SlotInGame(d, true))
                    continue;
                auto x = std::make_unique<MDoor>();
                x->Room = room->Key, x->Index = i, x->Node = d, x->Id = Int(d, "id", -1);
                x->Target = Str(d, "target"), x->Kind = Str(d, "kind"), x->Requires = Strings(d, "requires2"), x->Tags = Strings(d, "tags");
                room->Doors.push_back(x.get());
                _doors.push_back(std::move(x));
            }
            for (const BjNode* e = Kids(r, "items"); e; e = e->next)
                if (SlotInGame(e, true))
                {
                    room->Items.push_back(e);
                    std::string kind = Str(bj_get(bj_get(_map, "items"), std::to_string(Int(e, "type", 0)).c_str()), "kind");
                    if (Str(e, "priority") == "fixed" && !kind.compare(0, 4, "key/"))
                        _fixedKey.emplace("item(" + std::to_string(Int(e, "type", 0)) + ")", "room(" + room->Key + ")");
                }
            _roomBy[room->Key] = room.get();
            _rooms.push_back(std::move(room));
        }
        for (auto& r : _rooms)   // (the doors whose target a story exit takes: "as")
            for (const BjNode* x = Kids(r->Node, "exits"); x; x = x->next)
                if (!Str(x, "as").empty() && _roomBy.count(TargetRoom(Str(x, "as"))))
                    for (MDoor* d : _roomBy[TargetRoom(Str(x, "as"))]->Doors)
                        d->CaseZero |= d->Id == TargetId(Str(x, "as"));
        // which doors are never moved: staging's randomize:false, on either side; CVX: a door of or into a story room
        auto other = [&](const MDoor* d) -> MDoor* {   // (CS Map.GetOtherSide)
            auto t = _roomBy.find(TargetRoom(d->Target));
            if (t == _roomBy.end() || TargetId(d->Target) < 0)
                return nullptr;
            for (MDoor* x : t->second->Doors)
                if (x->Id == TargetId(d->Target))
                    return x;
            return nullptr;
        };
        for (auto& d : _doors)
        {
            const MRoom* t = _roomBy.count(TargetRoom(d->Target)) ? _roomBy[TargetRoom(d->Target)] : nullptr;
            const MDoor* o = other(d.get());
            auto oneSided = [](const MDoor* x) { return x && (x->Kind == "locked" || x->Kind == "unblock"); };
            d->FarSide = o && o->Kind == "unblock" && d->Kind != "unblock";
            d->Randomize = !False(d->Node, "randomize") && !(o && False(o->Node, "randomize")) && !Has(_roomBy[d->Room]->Tags, "exclude") &&
                           !(t && Has(t->Tags, "exclude")) && t && !oneSided(d.get()) && !oneSided(o) && d->Id < 255 && !(o && o->Id >= 255);
        }
    }

    // CS GetPieces: the rooms joined by doors that are never moved (both ways: see the head)
    void DoorRandomizer::GetPieces()
    {
        std::map<std::string, Piece*> pieceOf;
        for (auto& r : _rooms)
        {
            if (pieceOf.count(r->Key))
                continue;
            std::set<std::string> group;
            std::deque<std::string> q{r->Key};
            while (!q.empty())
            {
                std::string cur = q.front();
                q.pop_front();
                if (!group.insert(cur).second)
                    continue;
                for (auto& o : _rooms)   // (both directions: a fixed door of cur, or one of another room into cur)
                    for (MDoor* d : o->Doors)
                        if (!d->Randomize && _roomBy.count(TargetRoom(d->Target)))
                        {
                            if (o->Key == cur)
                                q.push_back(TargetRoom(d->Target));
                            else if (TargetRoom(d->Target) == cur)
                                q.push_back(o->Key);
                        }
            }
            auto p = std::make_unique<Piece>();
            for (auto& x : _rooms)   // (the map's order)
                if (group.count(x->Key))
                {
                    p->Rooms.push_back(x.get());
                    pieceOf[x->Key] = p.get();
                }
            for (MRoom* room : p->Rooms)
                for (MDoor* d : room->Doors)
                    if (d->Randomize)
                    {
                        d->Target.clear();   // (CS: the door can be randomized, clear the target)
                        auto pd = std::make_unique<PDoor>();
                        pd->Owner = p.get(), pd->Room = room, pd->Door = d, d->P = pd.get();
                        p->Doors.push_back(pd.get());
                        _pdoors.push_back(std::move(pd));
                    }
            // (CVX) a story no-return transition inside: the piece is a segment ender, and the doors in the rooms behind
            // it (reached from its far side by the piece's fixed doors, never back through it) are its segment-end doors
            for (MRoom* room : p->Rooms)
                for (MDoor* d : room->Doors)
                    if (Has(d->Tags, "segment-end") && !d->Randomize)
                    {
                        p->Ender = true;
                        std::set<std::string> behind;
                        std::deque<std::string> b{TargetRoom(d->Target)};
                        while (!b.empty())
                        {
                            std::string cur = b.front();
                            b.pop_front();
                            if (cur == room->Key || !group.count(cur) || !behind.insert(cur).second)
                                continue;
                            for (MDoor* x : _roomBy[cur]->Doors)
                                if (!x->Randomize && x->Kind != "blocked" && x->Kind != "noreturn")
                                    b.push_back(TargetRoom(x->Target));
                        }
                        for (PDoor* pd : p->Doors)
                            pd->Behind |= behind.count(pd->Room->Key) > 0;
                    }
            for (MRoom* room : p->Rooms)
                for (MDoor* d : room->Doors)
                    if (!d->Randomize)
                        for (const std::string& q : Weigh(d->Requires))
                            if (!q.compare(0, 5, "room(") && !group.count(q.substr(5, q.size() - 6)) && !Has(p->Needs, q))
                                p->Needs.push_back(q);
            // (CVX) the ways in: a piece's fixed doors are not always open both ways (a story transition, a door locked
            // from one side kept with its other side), so a door is a way in only when every room of the piece can be
            // walked into from its room (keys aside: the key stage routes them) - a door used from its own room, never
            // a locked or blocked side; one that names a room only joins both ways. Staging's pieces are open inside.
            for (PDoor* pd : p->Doors)
            {
                std::set<std::string> in;
                std::deque<std::string> w{pd->Room->Key};
                while (!w.empty())
                {
                    std::string cur = w.front();
                    w.pop_front();
                    if (!group.count(cur) || !in.insert(cur).second)
                        continue;
                    for (MRoom* room : p->Rooms)
                        for (MDoor* d : room->Doors)
                        {
                            if (d->Randomize || d->Kind == "locked" || d->Kind == "blocked" || d->FarSide)
                                continue;
                            if (room->Key == cur)
                                w.push_back(TargetRoom(d->Target));
                            else if (TargetId(d->Target) < 0 && TargetRoom(d->Target) == cur)
                                w.push_back(room->Key);
                        }
                }
                pd->Entry = in.size() == group.size();
            }
            _pieces.push_back(std::move(p));
        }
    }

    // ---------------------------------------------------------------- CS Segment
    bool DoorRandomizer::AreRequirementsMet(const Segment& s, const std::vector<std::string>& req) const
    {
        for (const std::string& r : req)
            if (!r.compare(0, 5, "room("))
            {
                std::string room = r.substr(5, r.size() - 6);
                bool used = false;
                for (const Piece* p : s.Used)
                    for (const MRoom* x : p->Rooms)
                        used |= x->Key == room;
                if (!used)
                    return false;
            }
        return true;   // (item requirements are the key stage's; CVX's map has no flags)
    }

    std::vector<PDoor*> DoorRandomizer::SegmentDoors(const Segment& s) const
    {
        std::vector<PDoor*> v;
        for (Piece* p : s.Used)
            v.insert(v.end(), p->Doors.begin(), p->Doors.end());
        return v;
    }

    std::vector<PDoor*> DoorRandomizer::UnconnectedDoors(const Segment& s) const
    {
        std::vector<PDoor*> v;
        for (PDoor* d : SegmentDoors(s))
        {
            if (!IsConnectable(d))
                continue;
            if (IsSegmentEnd(d) && d->Owner != s.Start)
                continue;
            if (!IsSegmentEnd(d) && !AreRequirementsMet(s, Weigh(d->Door->Requires)))
                continue;
            v.push_back(d);
        }
        return v;
    }

    std::vector<PDoor*> DoorRandomizer::AvailableDoors(const Segment& s) const
    {
        std::vector<PDoor*> v;
        for (Piece* p : s.Unused)
        {
            // (CVX) a piece whose own fixed doors need a room (40D0 -> 40E0 needs 40C0) joins the segment only once that
            // room is used, as staging asks of a door's requirements before it connects out (AreRequirementsMet)
            if (!AreRequirementsMet(s, p->Needs))
                continue;
            for (PDoor* d : p->Doors)
                if (IsConnectable(d) && !MustConnectOut(d) && d->Entry)
                    v.push_back(d);
        }
        return v;
    }

    void DoorRandomizer::UseRoom(Segment& s, Piece* p) const
    {
        s.Unused.erase(std::remove(s.Unused.begin(), s.Unused.end(), p), s.Unused.end());
        if (std::find(s.Used.begin(), s.Used.end(), p) == s.Used.end())
            s.Used.push_back(p);
        if (p->HasTag("box"))
            s.HasBox = true;
        for (const MRoom* r : p->Rooms)
            for (const BjNode* e : r->Items)
                if (!bj_get(e, "requires2"))
                    s.HasItems = true;
    }

    std::vector<Segment*> DoorRandomizer::All() const
    {
        std::vector<Segment*> v;
        for (auto& s : _segments)
            v.push_back(s.get());
        return v;
    }

    // ---------------------------------------------------------------- RoomPieceDoor.Connect, twins
    void DoorRandomizer::Connect(PDoor* a, PDoor* b, int lockId)
    {
        if (a->Target || b->Target)
            throw GenFailure("Internal error: door " + a->Label() + " or " + b->Label() + " already connected");
        a->Target = b, b->Target = a;
        Seal(a), Seal(b);
        if (!b->Owner->Parent)
            b->Owner->Parent = a->Owner;
        a->Door->Touched = b->Door->Touched = true;
        if (a->Door->LockId)   // (the door already has a lock: the opposite door uses the same)
        {
            b->Door->Kind.clear();
            b->Door->Requires = a->Door->Requires;
            b->Door->LockId = a->Door->LockId;
            b->Door->HasAllowed = a->Door->HasAllowed, b->Door->Allowed = a->Door->Allowed;
        }
        else if (lockId)   // (the opposite door is locked: opened from this side)
        {
            a->Door->Kind = "unlock", a->Door->LockId = lockId, a->Door->HasAllowed = true, a->Door->Allowed.clear();
            b->Door->Kind = "locked", b->Door->LockId = lockId, b->Door->HasAllowed = true, b->Door->Allowed.clear();
        }
        _connections++;
        _log.Linef("doors: connected %s to %s%s", a->Label().c_str(), b->Label().c_str(),
                   lockId || a->Door->LockId ? (" (locked #" + std::to_string(a->Door->LockId) + ")").c_str() : "");
    }

    // room a has a door into room: a fixed one (CS: the map's targets, which the stage clears for every door it moves),
    // or with connected, also one connected by now
    bool DoorRandomizer::LeadsInto(const MRoom* a, const std::string& room, bool connected) const
    {
        for (const MDoor* d : a->Doors)
            if (!d->Randomize ? TargetRoom(d->Target) == room : connected && d->P && d->P->Target && d->P->Target->Room->Key == room)
                return true;
        return false;
    }

    // (CVX) joining a and b would give one of them doors into both visits of one place (7070 / A070)
    bool DoorRandomizer::TwinClash(const MRoom* a, const MRoom* b) const
    {
        return (!b->Twin.empty() && LeadsInto(a, b->Twin, true)) || (!a->Twin.empty() && LeadsInto(b, a->Twin, true));
    }

    // ---------------------------------------------------------------- CS Randomize
    void DoorRandomizer::Randomize()
    {
        Load();
        for (int k = 1; k <= 254; k++)   // (CS: 1..254 except the map's own lock ids; CVX's map has none)
            _lockIds.push_back(k);
        GetPieces();
        for (auto& p : _pieces)
            _allRooms.push_back(p.get());

        int numRooms = std::max(0, std::min((int)(((long long)_allRooms.size() * NumRoomsPermyriad + 5000) / 10000), (int)_allRooms.size()));
        int numSegments = std::max(1, NumSegments);
        _log.Linef("doors: %d pieces of %d rooms, %d to use; %d segments", (int)_allRooms.size(), (int)_rooms.size(), numRooms, numSegments);

        // the segment enders (a random order), the unused ones removed
        std::vector<Piece*> segmentEnders;
        for (Piece* p : _allRooms)
            if (p->Ender)
                segmentEnders.push_back(p);
        segmentEnders = Shuffle(segmentEnders, {"enders"});
        if (numSegments == 1)
        {
            for (Piece* p : segmentEnders)
                p->Ender = false;   // (CS: the segment-end tags removed)
            segmentEnders.clear();
        }
        std::deque<Piece*> usedSegmentEnders;
        std::vector<Piece*> allUnusedRooms;
        for (size_t i = 0; i < segmentEnders.size(); i++)
            if ((int)i < numSegments - 1)
                usedSegmentEnders.push_back(segmentEnders[i]);
            else
            {
                allUnusedRooms.push_back(segmentEnders[i]);
                _allRooms.erase(std::remove(_allRooms.begin(), _allRooms.end(), segmentEnders[i]), _allRooms.end());
                segmentEnders[i]->Ender = false;
            }
        for (Piece* p : usedSegmentEnders)
            _log.Linef("doors: segment ender %s", p->Label().c_str());
        for (Piece* p : allUnusedRooms)
            _log.Linef("doors: segment ender %s not used: removed", p->Label().c_str());

        // room groupings by dependencies (CS IsCoupled: a requirement of one piece's doors or items names a room of the other)
        for (Piece* room : _allRooms)
        {
            std::vector<std::string> req;
            for (const MRoom* r : room->Rooms)
            {
                for (const MDoor* d : r->Doors)
                    for (const std::string& q : Weigh(d->Requires))
                        req.push_back(q);
                for (const BjNode* e : r->Items)
                    for (const std::string& q : Weigh(Strings(e, "requires2")))
                        req.push_back(q);
            }
            std::vector<Piece*> deps;
            for (Piece* x : _allRooms)
            {
                bool coupled = x == room;
                for (const std::string& q : req)
                    if (!q.compare(0, 5, "room("))
                        for (const MRoom* r : x->Rooms)
                            coupled |= q == "room(" + r->Key + ")";
                if (coupled)
                    deps.push_back(x);
            }
            if (deps.size() <= 1)   // (CS GroupDictionary.Add)
                continue;
            for (size_t i = 1; i < deps.size(); i++)
            {
                Piece *a = deps[0], *b = deps[i];
                auto ga = _roomDependencies.find(a), gb = _roomDependencies.find(b);
                std::vector<Piece*> merged;
                if (ga != _roomDependencies.end())
                    merged = ga->second;
                else
                    merged = {a};
                if (gb != _roomDependencies.end())
                {
                    for (Piece* x : gb->second)
                        if (std::find(merged.begin(), merged.end(), x) == merged.end())
                            merged.push_back(x);
                }
                else if (std::find(merged.begin(), merged.end(), b) == merged.end())
                    merged.push_back(b);
                for (Piece* x : merged)
                    _roomDependencies[x] = merged;
            }
        }

        // the segments
        Segment* head = CreateSegments(numSegments);
        for (Segment* s = head; s; s = s->Next)
            if (!s->End)
            {
                if (usedSegmentEnders.empty())
                    Fail("not enough segment ends");
                Piece* end = usedSegmentEnders.front();
                usedSegmentEnders.pop_front();
                for (Piece* x : TakeRoom(end))
                    if (x != end)
                        s->Unused.push_back(x);
                s->End = end;
                if (s->Next)
                    s->Next->Start = s->End;
            }

        // some box rooms; some hub rooms (the most doors); the rest
        {
            std::vector<Piece*> box;
            for (Piece* p : _allRooms)
                if (p->HasTag("box"))
                    box.push_back(p);
            Distribute(head, box, "box");
        }
        {
            std::vector<Piece*> hubs = Shuffle(_allRooms, {"hubs"});
            std::stable_sort(hubs.begin(), hubs.end(), [](const Piece* a, const Piece* b) { return a->Doors.size() > b->Doors.size(); });
            hubs.resize(std::min(hubs.size(), (size_t)numSegments * 4));
            Distribute(head, hubs, "hubs");
        }
        {
            int remaining = numRooms - (int)_includedRooms.size();
            std::vector<Piece*> rest;
            for (Piece* p : _allRooms)
                if (!p->Ender)
                    rest.push_back(p);
            rest = Shuffle(rest, {"rest"});
            rest.resize((size_t)std::max(0, std::min(remaining, (int)rest.size())));
            Distribute(head, rest, "rest");
        }

        // the segments, each in turn; the rooms one does not use go to the next
        for (Segment* s = head; s; s = s->Next)
        {
            RandomizeSegment(*s);
            if (s->Next)
                s->Next->Unused.insert(s->Next->Unused.end(), s->Unused.begin(), s->Unused.end());
            else
                _allRooms.insert(_allRooms.end(), s->Unused.begin(), s->Unused.end());
            s->Unused.clear();
        }
        allUnusedRooms.insert(allUnusedRooms.end(), _allRooms.begin(), _allRooms.end());
        for (Piece* p : allUnusedRooms)
            for (MRoom* r : p->Rooms)
                _removed.insert(r->Key);

        if (LocksRandom)
            DistributeLocks(head);

        // the doors of every used piece: a new target, or sealed (CVX: a "blocked" lock of the game; see the head)
        for (Segment* s = head; s; s = s->Next)
            for (PDoor* d : SegmentDoors(*s))
            {
                if (d->Door->Sealed || (d->Target && !d->Door->Target.empty()))
                    continue;
                d->Door->Touched = true;
                if (!d->Target)
                {
                    d->Door->Sealed = true;
                    d->Door->Kind = "blocked";
                    d->Door->LockId = 0;
                    d->Door->Requires.clear();
                    d->Door->HasAllowed = true, d->Door->Allowed.clear();
                    _log.Linef("doors: sealed %s", d->Label().c_str());
                    continue;
                }
                d->Door->Target = d->Target->Room->Key + ":" + std::to_string(d->Target->Door->Id);
            }
        // (CS: the requirements of any door that has no destination go; the rooms of such doors are removed here)
        _log.Linef("doors: %d connections, %d rooms removed", _connections, (int)_removed.size());

        // (CVX) every room the run keeps can be walked into from the start, keys aside: a door is used from its own
        // room only (a door whose other side is out of the game - a story exit - one way), never a locked side, a
        // blocked or sealed one; a door that names a room only joins both ways (as the key stage's graph). Staging's
        // pieces are open inside; CVX's are not always (a story transition, a door locked from one side kept with its
        // other side), so a piece entered from the wrong side can leave rooms behind it, the end room among them: such
        // a layout is retried
        std::set<std::string> reached;
        std::deque<std::string> q;
        for (auto& r : _rooms)
            if (Has(r->Tags, "begin") && !_removed.count(r->Key))
                q.push_back(r->Key);
        while (!q.empty())
        {
            std::string cur = q.front();
            q.pop_front();
            if (!reached.insert(cur).second)
                continue;
            for (auto& r : _rooms)
                for (MDoor* d : r->Doors)
                {
                    if (d->Target.empty() || d->Sealed || d->Kind == "blocked" || d->Kind == "locked" || d->FarSide || _removed.count(r->Key) ||
                        _removed.count(TargetRoom(d->Target)))
                        continue;
                    bool gone = false;   // (a door that needs a room the run does not keep never opens)
                    for (const std::string& q : Weigh(d->Requires))
                        gone |= !q.compare(0, 5, "room(") && (_removed.count(q.substr(5, q.size() - 6)) || !_roomBy.count(q.substr(5, q.size() - 6)));
                    if (gone)
                        continue;
                    if (r->Key == cur)
                        q.push_back(TargetRoom(d->Target));
                    else if (TargetId(d->Target) < 0 && TargetRoom(d->Target) == cur)
                        q.push_back(r->Key);
                }
        }
        std::string unreached;
        for (auto& r : _rooms)
            if (!_removed.count(r->Key) && !reached.count(r->Key))
                unreached += " " + r->Key;
        if (!unreached.empty())
            Fail("rooms the start cannot walk into:" + unreached);
    }

    // CS CreateSegments
    Segment* DoorRandomizer::CreateSegments(int n)
    {
        for (int i = 0; i < n; i++)
        {
            auto s = std::make_unique<Segment>();
            s->Number = i + 1;
            if (!_segments.empty())
                _segments.back()->Next = s.get();
            if (i == 0)
            {
                Piece* start = nullptr;
                for (Piece* p : _allRooms)
                    if (!start && p->HasTag("begin"))
                        start = p;
                if (!start)
                    throw GenFailure("The map has no begin room for door rando");
                for (Piece* x : TakeRoom(start))
                    if (x != start)
                        s->Unused.push_back(x);
                s->Start = start;
            }
            if (i == n - 1)
            {
                Piece* end = nullptr;
                for (Piece* p : _allRooms)
                    if (!end && p->HasTag("end"))
                        end = p;
                if (!end)
                    throw GenFailure("The map has no end room for door rando");
                for (Piece* x : TakeRoom(end))
                    if (x != end)
                        s->Unused.push_back(x);
                s->End = end;
            }
            _segments.push_back(std::move(s));
        }
        return _segments.front().get();
    }

    // CS Distribute: the rooms (shuffled) dealt to the segments from an endless bag (a shuffled round of them each time
    // it runs empty)
    void DoorRandomizer::Distribute(Segment* head, const std::vector<Piece*>& rooms, const char* what)
    {
        std::vector<Piece*> shuffled = Shuffle(rooms, {"distribute", what});
        std::deque<Segment*> bag;
        int round = 0;
        for (Piece* p : shuffled)
        {
            std::vector<Piece*> group = TakeRoom(p);
            if (group.empty())
                continue;
            if (bag.empty())
            {
                std::vector<std::pair<uint64_t, Segment*>> k;
                for (Segment* s = head; s; s = s->Next)
                    k.push_back({Priority(_seed, {"doors", _a, "bag", what, round, s->Number}), s});
                std::stable_sort(k.begin(), k.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
                for (auto& x : k)
                    bag.push_back(x.second);
                round++;
            }
            Segment* s = bag.front();
            bag.pop_front();
            s->Unused.insert(s->Unused.end(), group.begin(), group.end());
        }
    }

    // CS TakeRoom: the piece with every piece coupled to it, out of the pool (none when one of them is gone already)
    std::vector<Piece*> DoorRandomizer::TakeRoom(Piece* room)
    {
        auto g = _roomDependencies.find(room);
        std::vector<Piece*> group = g == _roomDependencies.end() ? std::vector<Piece*>{room} : g->second;
        for (Piece* x : group)
            if (std::find(_allRooms.begin(), _allRooms.end(), x) == _allRooms.end())
                return {};
        for (Piece* x : group)
            _allRooms.erase(std::remove(_allRooms.begin(), _allRooms.end(), x), _allRooms.end());
        _includedRooms.insert(_includedRooms.end(), group.begin(), group.end());
        return group;
    }

    // CS RandomizeSegment
    void DoorRandomizer::RandomizeSegment(Segment& s)
    {
        if (!s.Start || !s.End)
            Fail("segment " + std::to_string(s.Number) + " has no start or end room");
        UseRoom(s, s.Start);
        int step = 0;
        while (ConnectAnotherDoor(s, true, step))
            step++;

        PDoor* doorToEnd = PickUnconnectedDoorForSegmentEnd(s);
        if (!doorToEnd)
            Fail("segment " + std::to_string(s.Number) + " could not be connected up to the end room " + s.End->Label());
        std::vector<PDoor*> ends;
        for (PDoor* x : s.End->Doors)
            if (IsConnectable(x) && !IsSegmentEnd(x) && x->Door->IsFree() && x->Entry && !Clash(doorToEnd, x))
                ends.push_back(x);
        ends = Shuffle(ends, {std::to_string(s.Number), "end-target"});
        if (ends.empty())
            Fail("segment " + std::to_string(s.Number) + ": the end room " + s.End->Label() + " has no free door");
        doorToEnd->Door->Tags.push_back("lock-priority");
        Connect(doorToEnd, ends.front(), 0);
        UseRoom(s, s.End);

        // so that any doors on the segment end can also be connected up
        while (ConnectAnotherDoor(s, false, step))
            step++;

        // now connect doors back to other doors
        for (PDoor* door : Shuffle(UnconnectedDoors(s), {std::to_string(s.Number), "loop"}))
        {
            if (!IsConnectable(door) || !CanBeLocked(door))
                continue;
            PDoor* potential = nullptr;
            for (PDoor* x : UnconnectedDoors(s))
                if (!potential && x != door && x->Door->IsFree() && !MustConnectOut(x) && CanBeLocked(x) && !IsConnectedTo(x->Owner, door->Owner) &&
                    !Clash(door, x))
                    potential = x;
            if (potential)
                Connect(door, potential, door->Door->LockId ? door->Door->LockId : GetNextLockId());
        }

        // now seal all remaining doors
        for (PDoor* d : SegmentDoors(s))
            if (!d->Sealed && !IsSegmentEnd(d))
                Seal(d);

        for (Piece* p : s.Used)
            for (MRoom* r : p->Rooms)
                r->Tags.push_back("segment-" + std::to_string(s.Number));
        std::string rooms;
        for (Piece* p : s.Used)
            rooms += " " + p->Label();
        _log.Linef("doors: segment %d from %s to %s, %d pieces:%s", s.Number, s.Start->Label().c_str(), s.End->Label().c_str(), (int)s.Used.size(),
                   rooms.c_str());
    }

    // CS ConnectAnotherDoor
    bool DoorRandomizer::ConnectAnotherDoor(Segment& s, bool ensureFreeDoor, int step)
    {
        const std::string seg = std::to_string(s.Number), st = std::to_string(step);
        std::vector<PDoor*> unconnected = Shuffle(UnconnectedDoors(s), {seg, "connect", st, "from"});
        std::vector<PDoor*> availableDoors = Shuffle(AvailableDoors(s), {seg, "connect", st, "to"});
        if (!ensureFreeDoor)
            std::stable_sort(availableDoors.begin(), availableDoors.end(), [&](const PDoor* a, const PDoor* b) {
                return OtherAvailableDoors(a, false).size() > OtherAvailableDoors(b, false).size();
            });

        for (PDoor* sourceDoor : unconnected)
        {
            if (!s.HasBox || !s.HasItems)
                if (!IsSegmentEnd(sourceDoor) && !sourceDoor->Door->IsFree())
                    continue;

            for (PDoor* availableDoor : availableDoors)
            {
                PDoor* targetDoor = availableDoor;
                bool shouldLock = false;
                if (!IsSegmentEnd(sourceDoor) && sourceDoor->Door->Kind == "unblock" && CanBeLocked(sourceDoor))
                {
                    if (CanBeLocked(targetDoor))
                        shouldLock = true;
                    else
                        continue;   // (the target must be lockable to prevent reverse entry into an unblock door)
                }

                // nodes are already connected (stops key rando complaining); CVX: nor into the twin of a room
                if (LeadsInto(sourceDoor->Room, targetDoor->Room->Key, false) || Clash(sourceDoor, targetDoor))
                    continue;

                if (ensureFreeDoor)
                {
                    int remaining = 0;
                    if (!s.HasBox || !s.HasItems)
                    {
                        if (targetDoor->Owner->Rooms.size() != 1)   // (simplifies things if we don't consider complex pieces)
                            continue;
                        for (PDoor* x : unconnected)
                            remaining += x->Door->IsFree() && x != sourceDoor;
                        remaining += (int)OtherAvailableDoors(availableDoor, true).size();
                    }
                    else
                    {
                        remaining += (int)unconnected.size() - 1;
                        remaining += (int)OtherAvailableDoors(availableDoor, false).size();
                    }
                    for (PDoor* x : targetDoor->Owner->Doors)
                        remaining -= Has(x->Door->Tags, "connect-back");
                    if (remaining <= 0)
                        continue;
                }

                if (!ConnectBackDoors(s, sourceDoor, targetDoor->Owner, step))
                    continue;

                Connect(sourceDoor, targetDoor, shouldLock ? GetNextLockId() : 0);
                UseRoom(s, targetDoor->Owner);
                return true;
            }
        }
        return false;
    }

    // CS ConnectBackDoors
    bool DoorRandomizer::ConnectBackDoors(Segment& s, PDoor* source, Piece* target, int step)
    {
        std::vector<PDoor*> connectBack;
        for (PDoor* x : target->Doors)
            if (Has(x->Door->Tags, "connect-back"))
                connectBack.push_back(x);
        if (connectBack.empty())
            return true;   // (CVX's map tags none)
        std::vector<PDoor*> suitable = Shuffle(FindConnectBackDoors(s.Start, source), {std::to_string(s.Number), "back", std::to_string(step)});
        if (suitable.size() < connectBack.size())
            return false;
        for (size_t i = 0; i < connectBack.size(); i++)
            Connect(connectBack[i], suitable[i], GetNextLockId());
        return true;
    }

    // CS FindConnectBackDoors
    std::vector<PDoor*> DoorRandomizer::FindConnectBackDoors(Piece* head, PDoor* tail) const
    {
        std::vector<PDoor*> result;
        for (Piece* cur = tail->Owner; cur; cur = cur->Parent)
        {
            for (PDoor* d : cur->Doors)
                if (IsConnectable(d) && !MustConnectOut(d) && !IsSegmentEnd(d) && d != tail)
                    result.push_back(d);
            if (cur == head)
                break;
        }
        return result;
    }

    // CS PickUnconnectedDoorForSegmentEnd: of the unconnected doors, one of the deepest from the segment's start
    PDoor* DoorRandomizer::PickUnconnectedDoorForSegmentEnd(Segment& s) const
    {
        std::vector<PDoor*> unconnected = UnconnectedDoors(s);
        if (unconnected.empty())
            return nullptr;
        std::vector<int> depth(unconnected.size(), 0);
        std::set<Piece*> visited;
        std::deque<std::pair<Piece*, int>> q{{s.Start, 0}};
        while (!q.empty())
        {
            auto [room, d] = q.front();
            q.pop_front();
            if (!visited.insert(room).second)
                continue;
            for (PDoor* door : room->Doors)
            {
                if (!door->Target)
                {
                    auto i = std::find(unconnected.begin(), unconnected.end(), door);
                    if (i != unconnected.end())
                        depth[(size_t)(i - unconnected.begin())] = d;
                }
                else
                    q.push_back({door->Target->Owner, d + 1});
            }
        }
        int best = *std::max_element(depth.begin(), depth.end());
        std::vector<PDoor*> potential;
        for (size_t i = 0; i < depth.size(); i++)
            if (depth[i] == best)
                potential.push_back(unconnected[i]);
        return Shuffle(potential, {std::to_string(s.Number), "end-door"}).front();
    }

    // CS DistributeLocks: one generic key dedicated to each segment, the others shared by 1..3 segments; a door of a
    // segment's rooms may take only the keys of its segment
    void DoorRandomizer::DistributeLocks(Segment* head)
    {
        std::vector<std::pair<uint64_t, int>> k;
        for (const BjNode* it = Kids(_map, "items"); it; it = it->next)
        {
            const BjNode* d = bj_get(it, "discard");
            if (d && d->type == BJ_BOOL && d->b)
                k.push_back({Priority(_seed, {"doors", _a, "locks", it->key}), atoi(it->key)});
        }
        std::stable_sort(k.begin(), k.end());
        std::deque<int> genericKeys;
        for (auto& x : k)
            genericKeys.push_back(x.second);
        std::vector<Segment*> segments = All();
        for (Segment* s : segments)
            if (!genericKeys.empty())
            {
                s->AvailableLocks.insert(genericKeys.front());
                genericKeys.pop_front();
            }
        std::deque<Segment*> bag;
        int round = 0;
        while (!genericKeys.empty())
        {
            int key = genericKeys.front();
            genericKeys.pop_front();
            int n = 1 + (int)Rng(_seed, {"doors", _a, "locks", key, "segments"}).Below((uint32_t)std::min(4, (int)segments.size() + 1) - 1);
            for (int i = 0; i < n; i++)
            {
                if (bag.empty())
                {
                    std::vector<std::pair<uint64_t, Segment*>> o;
                    for (Segment* s : segments)
                        o.push_back({Priority(_seed, {"doors", _a, "bag", "locks", round, s->Number}), s});
                    std::stable_sort(o.begin(), o.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
                    for (auto& x : o)
                        bag.push_back(x.second);
                    round++;
                }
                bag.front()->AvailableLocks.insert(key);
                bag.pop_front();
            }
        }
        for (Segment* s : segments)
        {
            std::string keys;
            for (int x : s->AvailableLocks)
                keys += " " + std::to_string(x);
            _log.Linef("doors: segment %d may lock with:%s", s->Number, keys.c_str());
            for (Piece* p : s->Used)
                for (MRoom* r : p->Rooms)
                    for (MDoor* d : r->Doors)
                    {
                        // (CS: AllowedLocks ∩ the segment's; the map gives none, so the lock stage's own rule is
                        // intersected with this list: allowedLocks in the map the stage hands on)
                        std::vector<int> v;
                        for (int x : s->AvailableLocks)
                            if (!d->HasAllowed || std::find(d->Allowed.begin(), d->Allowed.end(), x) != d->Allowed.end())
                                v.push_back(x);
                        d->HasAllowed = true, d->Allowed = v, d->Touched = true;
                    }
        }
    }

    // ---------------------------------------------------------------- out
    namespace
    {
        void Json(const BjNode* n, std::string& o)
        {
            switch (n->type)
            {
            case BJ_NULL: o += "null"; break;
            case BJ_BOOL: o += n->b ? "true" : "false"; break;
            case BJ_NUM: o += n->s; break;
            case BJ_STR: o += JsonString(n->s); break;
            case BJ_ARR:
            case BJ_OBJ:
                o += n->type == BJ_ARR ? '[' : '{';
                for (const BjNode* k = n->kid; k; k = k->next)
                {
                    if (k != n->kid)
                        o += ',';
                    if (n->type == BJ_OBJ)
                        o += JsonString(k->key) + ":";
                    Json(k, o);
                }
                o += n->type == BJ_ARR ? ']' : '}';
                break;
            }
        }
        std::string List(const std::vector<std::string>& v)
        {
            std::string o = "[";
            for (size_t i = 0; i < v.size(); i++)
                o += (i ? "," : "") + JsonString(v[i]);
            return o + "]";
        }
    }

    std::string DoorRandomizer::MapJson() const
    {
        std::map<const BjNode*, const MDoor*> changed;
        for (auto& d : _doors)
            changed[d->Node] = d.get();
        std::string o = "{";
        bool first = true;
        for (const BjNode* m = _map->kid; m; m = m->next)
        {
            o += (first ? "" : ",") + JsonString(m->key) + ":";
            first = false;
            if (strcmp(m->key, "rooms"))
            {
                Json(m, o);
                continue;
            }
            o += "{";
            bool firstRoom = true;
            for (const BjNode* r = m->kid; r; r = r->next)
            {
                if (_removed.count(r->key))
                    continue;
                const MRoom* room = _roomBy.at(r->key);
                o += (firstRoom ? "" : ",") + JsonString(r->key) + ":{";
                firstRoom = false;
                bool f = true;
                for (const BjNode* x = r->kid; x; x = x->next)
                {
                    o += (f ? "" : ",") + JsonString(x->key) + ":";
                    f = false;
                    if (!strcmp(x->key, "tags"))
                    {
                        o += List(room->Tags);
                        continue;
                    }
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
                        auto c = changed.find(d);
                        if (c == changed.end() || !c->second->Touched)
                        {
                            Json(d, o);
                            continue;
                        }
                        const MDoor* md = c->second;
                        o += "{";
                        bool fd = true;
                        static const char* const mine[] = {"target", "kind", "requires2", "lockId", "allowedLocks", "tags", "sealed"};
                        for (const BjNode* y = d->kid; y; y = y->next)
                        {
                            if (std::any_of(std::begin(mine), std::end(mine), [&](const char* k) { return !strcmp(k, y->key); }))
                                continue;
                            o += (fd ? "" : ",") + JsonString(y->key) + ":";
                            fd = false;
                            Json(y, o);
                        }
                        auto put = [&](const char* k, const std::string& v) {
                            o += (fd ? "" : ",") + JsonString(k) + ":" + v;
                            fd = false;
                        };
                        if (!md->Target.empty())
                            put("target", JsonString(md->Target));
                        if (!md->Kind.empty())
                            put("kind", JsonString(md->Kind));
                        if (!md->Requires.empty())
                            put("requires2", List(md->Requires));
                        if (md->LockId)
                            put("lockId", std::to_string(md->LockId));
                        if (md->HasAllowed)
                        {
                            std::string a = "[";
                            for (size_t i = 0; i < md->Allowed.size(); i++)
                                a += (i ? "," : "") + std::to_string(md->Allowed[i]);
                            put("allowedLocks", a + "]");
                        }
                        if (!md->Tags.empty())
                            put("tags", List(md->Tags));
                        if (md->Sealed)
                            put("sealed", "true");
                        o += "}";
                    }
                    o += "]";
                }
                o += "}";
            }
            o += "}";
        }
        return o + "}";
    }

    // the decisions (run.json), the doors the room writer rewrites
    void DoorRandomizer::Record(ModBuilder& mod) const
    {
        mod.DoorsRandom = true;
        for (auto& pd : _pdoors)
        {
            const MDoor* d = pd->Door;
            if (_removed.count(d->Room) || !d->Touched)
                continue;
            std::string name = "doors/" + d->Identity();
            if (d->Sealed)
            {
                mod.Set(name, JsonString("sealed"));
                continue;
            }
            if (!pd->Target)
                continue;   // (a segment-end door of the last used ender is never left so: every segment end is used)
            std::string v = "{";
            if (d->LockId)
                v += "\"kind\":" + JsonString(d->Kind) + ",\"lock\":" + std::to_string(d->LockId) + ",";
            v += "\"target\":" + JsonString(d->Target) + "}";
            mod.Set(name, v);
            int entrance = Int(pd->Target->Door->Node, "entranceId", -1);
            if (entrance < 0)
                throw GenFailure("The map's door " + pd->Target->Label() + " has no entrance (entranceId)");
            mod.DoorWrites.push_back({d->Room, d->Index, pd->Target->Room->Key, entrance});
        }
        std::sort(mod.DoorWrites.begin(), mod.DoorWrites.end(),
                  [](const ModBuilder::DoorWrite& a, const ModBuilder::DoorWrite& b) { return a.Room != b.Room ? a.Room < b.Room : a.Index < b.Index; });
        mod.Set("doors/removed", List(std::vector<std::string>(_removed.begin(), _removed.end())));
        for (auto& s : _segments)
        {
            std::vector<std::string> rooms;
            for (const Piece* p : s->Used)
                for (const MRoom* r : p->Rooms)
                    rooms.push_back(r->Key);
            std::sort(rooms.begin(), rooms.end());
            mod.Set("doors/segment/" + std::to_string(s->Number),
                    "{\"end\":" + JsonString(s->End->Label()) + ",\"rooms\":" + List(rooms) + ",\"start\":" + JsonString(s->Start->Label()) + "}");
        }
        mod.SetNumber("doors", (uint64_t)_connections);
    }

    // ---------------------------------------------------------------- the stage
    void ClassicRandomizer::Doors()
    {
        _doorMap.reset();
        // (with the item randomizer only, as the locks: the layout leaves rooms and their keys out, and the key route is
        // what makes a moved game finishable - without it no such run reached the ending)
        if (Option("doors/random") != 1 || !Switch("items/random"))
        {
            Vanilla("doors", Option("doors/random") == 1 ? "off: the door randomizer needs the item randomizer" : "off");
            return;
        }
        for (;; _doorAttempt++)
        {
            CheckCancel();
            if (_doorAttempt >= MaxAttempts)
                throw GenFailure("doors: no layout after " + std::to_string(MaxAttempts) + " attempts");
            GenLog log;
            DoorRandomizer d(_in.Map, _in.Seed, _doorAttempt, log);
            d.NumRoomsPermyriad = Value("doors/rooms", 10000, 5000);
            d.NumSegments = Value("doors/segments", 1, 2);
            d.LocksRandom = Switch("locks/random") && Switch("items/random");
            try
            {
                if (_doorAttempt)
                    _log.Linef("doors: attempt %d", _doorAttempt);
                d.Randomize();
            }
            catch (const StageFailure& e)
            {
                _log.Line(log.Text());
                _log.Retry("doors", _doorAttempt, e.what());
                continue;
            }
            _log.Line(log.Text().substr(0, log.Text().size() - (log.Text().empty() ? 0 : 1)));
            std::string json = d.MapJson();
            char err[160];
            BjNode* m = bj_parse(json.c_str(), json.size(), err, sizeof(err));
            if (!m)
                throw GenFailure(std::string("Internal error: the door stage's map does not parse: ") + err);
            _doorMap.reset(m);
            _mod.Erase("doors");
            _mod.DoorWrites.clear();
            d.Record(_mod);
            return;
        }
    }
}
