#include "doors.h"

#include "../core/classic_randomizer.h"
#include "../core/items.h"
#include "pc_parse.h"
#include "rooms.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace brn
{
    namespace
    {
        using Op = std::vector<uint8_t>;
        using Exit = DoorEdits::Exit;

        // a room file's layout (ROOM_FORMAT.md): the room block's trigger records (etcp, ATR_WORK 0x24 bytes)
        enum { P_ETC = 7, ATR = 0x24, ATR_TYPE = 1, ATR_PRM0 = 0x20 };

        int HexDigit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

        // a room key "SRRV" (BioRand's: stage + 1, the room in hex, the case) as a target; the entry position given
        Exit Target(const std::string& key, int entrance)
        {
            int s = key.size() == 4 ? HexDigit(key[0]) : -1, r1 = key.size() == 4 ? HexDigit(key[1]) : -1, r2 = key.size() == 4 ? HexDigit(key[2]) : -1,
                v = key.size() == 4 ? HexDigit(key[3]) : -1;
            if (s < 1 || r1 < 0 || r2 < 0 || v < 0 || entrance < 0 || entrance > 255)
                throw GenFailure("Internal error: the door target " + key + " pos " + std::to_string(entrance) + " is no room.");
            Exit x;
            x.Stage = (uint8_t)(s - 1), x.Room = (uint8_t)(r1 * 16 + r2), x.Variant = (uint8_t)v, x.Entrance = (uint8_t)entrance;
            return x;
        }

        // ReCvDoorHelper's opcodes: Ck / Set of a flag (kind: 1 ev_flg, 4 rm_flg, 6 sp_flg, 10 cb_flg), value 0 bit set, 1 clear
        Op Check(uint8_t kind, int index, uint8_t value) { return {0x04, kind, (uint8_t)index, (uint8_t)(index >> 8), 0x00, value}; }
        Op SetEvent(int index, uint8_t value) { return {0x05, 0x01, (uint8_t)index, (uint8_t)(index >> 8), 0x00, value}; }
        void Add(Op& to, const Op& op) { to.insert(to.end(), op.begin(), op.end()); }

        // an IfelCk block: body (conditions, then actions) and its Endif (AddEarlyFrameBlock)
        Op IfBlock(const std::vector<Op>& body)
        {
            Op b = {0x01, 0x00};
            for (const Op& o : body)
                Add(b, o);
            Add(b, {0x03, 0x00});
            if (b.size() - 2 > 255)
                throw GenFailure("Internal error: a door block of " + std::to_string(b.size()) + " bytes.");
            b[1] = (uint8_t)(b.size() - 2);
            return b;
        }

        // ScdCondition.Parse + GenerateCv: "1:106" (ev_flg 106: Ck value 1), "!1:106" (value 0), joined by "&" / "&&",
        // the whole "!( ... )" negated (the children in the else part). Classic's "$var" compares throw in CV: here too.
        Op Condition(const std::string& cond, const Op& children)
        {
            std::string c = cond;
            bool negated = false;
            size_t open = c.find("!(");
            if (open != std::string::npos && c.rfind(')') != std::string::npos && c.rfind(')') > open)
                negated = true, c = c.substr(open + 2, c.rfind(')') - open - 2);
            Op b = {0x01, 0x00};
            int flags = 0;
            for (size_t p = 0; p <= c.size();)
            {
                size_t q = c.find('&', p);
                std::string t = c.substr(p, q == std::string::npos ? std::string::npos : q - p);
                p = q == std::string::npos ? c.size() + 1 : q + 1;
                t.erase(0, t.find_first_not_of(" \t&"));
                t.erase(t.find_last_not_of(" \t") + 1);
                if (t.empty())
                    continue;
                uint8_t value = 1;
                if (t[0] == '!')
                    value = 0, t.erase(0, 1);
                char* e = nullptr;
                long group = strtol(t.c_str(), &e, 10), index = *e == ':' ? strtol(e + 1, &e, 10) : -1;
                if (t.empty() || !isdigit((unsigned char)t[0]) || *e || group < 0 || group > 255 || index < 0 || index > 65535)
                    throw GenFailure("The map data does not fit: the door condition \"" + cond + "\" is no flag test.");
                Add(b, Check((uint8_t)group, (int)index, value));
                flags++;
            }
            if (!flags)
                throw GenFailure("The map data does not fit: the door condition \"" + cond + "\" is empty.");
            if (negated)
            {
                size_t at = b.size();
                Add(b, {0x02, 0x00});
                Add(b, children);
                b[1] = (uint8_t)(at + 2 - 2);           // to behind the ElseCk
                b[at + 1] = (uint8_t)(b.size() - at);   // to the end
            }
            else
            {
                Add(b, children);
                Add(b, {0x03, 0x00});
                b[1] = (uint8_t)(b.size() - 2);
            }
            if (b.size() > 257)
                throw GenFailure("Internal error: a door block of " + std::to_string(b.size()) + " bytes.");
            return b;
        }

        // Rdt.OverrideDoor: once the player activates the trigger, the target's case and a door call to it (frame script);
        // before the room's own code, the case once a native door transition through it has started (early block)
        void OverrideDoor(DoorEdits& e, int aot, const Exit& x, const std::string& condition)
        {
            uint8_t a = (uint8_t)aot, v = x.Variant;
            Op o = IfBlock({{0x04, 0x0A, 0x17, 0x00, a, 0x00},                                  // ck FG_CUT_BG 23, aot (in it)
                            {0x92, 0x00},                                                       // bg_se_off_2
                            {0x93, 0x00},                                                       // bgm_off_2
                            {0xB6, v},                                                          // room_sound_case
                            {0x37, v},                                                          // room_case_no
                            {0x33, 0x00, 0x00, 0x00, x.Stage, x.Room, x.Entrance, 0x02},        // set_door_call (texture 2)
                            {0x05, 0x0A, 0x17, 0x00, a, 0x01}});                                // set FG_CUT_BG 23, aot clear
            Add(e.Frame, condition.empty() ? o : Condition(condition, o));
            Add(e.Early, IfBlock({{0x04, 0x0A, 0x17, 0x00, a, 0x00},     // in the trigger
                                  {0x04, 0x0A, 0x1F, 0x00, 0x00, 0x00},  // FG_CUT_BG 31: the door transition has started
                                  {0x37, v},
                                  {0xB6, v}}));
        }

        // ---------------------------------------------------------------- ReCvDoorHelper
        // In room scripts, a flag value of 0 means the engine's bit is set and 1 means it is clear.
        enum
        {
            CutsceneSkippedRoomFlag = 30,     // unused by rooms 1020, 1021, 1030 and 1031
            DoorTransitionCutFlag = 31,       // 0 once a door transition has started
            GraveyardReturnEventFlag = 102,   // not used by any room script
            SteveReturnEventFlag = 103,
            CinematicCutFlag = 29,            // 0 while a cutscene has control of the game
            ItemGetScreenCutFlag = 27,        // opens the screen that gives VAR_ITEM_ID to the player
            ItemWithoutAskingCutFlag = 17,    // the item get screen gives the item without asking, if there is room for it
            ItemTakenCutFlag = 20,            // 0 once the item get screen has given the item
            HandoverOfferedRoomFlag = 30,     // unused by room 1031; 0 once the room offered Steve's item since being entered
            SteveItemTakenEventFlag = 101,    // not used by any room script
            SqValveHandle = 0x72,
        };

        struct Helper
        {
            std::map<std::string, DoorEdits>& ed;

            void Nop(const std::string& rdt, const char* spec) { ed[rdt].BeginNops.push_back(spec); }
            void Patch(const std::string& rdt, uint32_t at, const Op& bytes) { ed[rdt].Patches.push_back({at, bytes}); }
            void SetFlag(const std::string& rdt, uint8_t kind, int index, uint8_t value)
            {
                Add(ed[rdt].Init, {0x05, kind, (uint8_t)index, (uint8_t)(index >> 8), 0x00, value});
            }
            void EarlyBlock(const std::string& rdt, const std::vector<Op>& body) { Add(ed[rdt].Early, IfBlock(body)); }
            // leaves the room for another case of it once the conditions hold, by the load screen (no door animation)
            void RoomReload(const std::string& rdt, const std::string& target, int returnFlag, std::vector<Op> body)
            {
                Exit t = Target(target, 0);
                body.push_back(Check(0x0A, DoorTransitionCutFlag, 1));
                if (returnFlag >= 0)
                    body.push_back(SetEvent(returnFlag, 0));
                body.push_back({0x92, 0x00});                                          // bg_se_off_2
                body.push_back({0x93, 0x00});                                          // bgm_off_2
                body.push_back({0xB6, t.Variant});                                     // room_sound_case
                body.push_back({0x37, t.Variant});                                     // room_case_no
                body.push_back({0x33, 0x00, 0x00, 0x00, t.Stage, t.Room, 0x00, 0xFF});   // set_door_call
                EarlyBlock(rdt, body);
            }
            // runs the placement once, the first time the room runs after a room reload set the flag
            void ReturnPlacement(const std::string& rdt, int flag, const std::vector<Op>& placement)
            {
                std::vector<Op> body = {Check(0x01, flag, 0), SetEvent(flag, 1)};
                body.insert(body.end(), placement.begin(), placement.end());
                EarlyBlock(rdt, body);
            }
        };

        // the item Steve hands over: the run's for map slot g1000 of 1031 (classic's itemId 255, CvAddedItemId: SetItem
        // writes the slot's item into the added opcodes), the map's vanilla type (classic's Handgun placeholder) when the
        // run did not randomize it
        Given SteveItem(const BjNode* map, const Catalogue& cat, const ModBuilder& mod)
        {
            const BjNode* items = bj_get(bj_get(bj_get(map, "rooms"), "1031"), "items");
            for (const BjNode* e = items ? items->kid : nullptr; e; e = e->next)
            {
                int id = -1, type = -1;
                bj_fixed(bj_get(e, "id"), 1, &id);
                if (id != 255)
                    continue;
                auto g = mod.Slots.find(SlotKey(e));
                if (g != mod.Slots.end())
                    return {g->second.Item, PickupQuantity(cat, g->second.Item, g->second.Amount)};
                bj_fixed(bj_get(e, "type"), 1, &type);
                if (type > 0 && type < 256)
                    return {type, 0};
            }
            throw GenFailure("The map data does not fit: 1031 has no item Steve hands over (id 255).");
        }

        // ReCvDoorHelper.AddFirstVisitCutscenes: the briefcase can only be taken in 1021 and the medal only used in 1031,
        // but the graveyard and Steve cutscenes are only in 1020 and 1030. Every door leads to 1021 and 1031, which pass
        // through to the cutscene room on the first visit; the cutscene room returns to the working room once it ends.
        void FirstVisitCutscenes(Helper& h, const Given& steve)
        {
            const uint8_t ev = 0x01, rm = 0x04, cut = 0x0A, sp = 0x06;
            h.RoomReload("1021", "1020", -1, {Check(ev, 104, 1)});
            h.RoomReload("1031", "1030", -1, {Check(ev, 107, 1)});
            // cutscene over: FG_ROOM 6 is only clear from its start until it ends or is skipped
            h.RoomReload("1020", "1021", GraveyardReturnEventFlag, {Check(ev, 104, 0), Check(rm, 6, 1), Check(cut, CinematicCutFlag, 1)});
            // cutscene skipped: leave once the skip events have tidied up
            h.RoomReload("1020", "1021", GraveyardReturnEventFlag, {Check(rm, CutsceneSkippedRoomFlag, 0)});
            h.Patch("1020", 0x1EF24C, {0x05, rm, CutsceneSkippedRoomFlag, 0x00, 0x00, 0x00});
            h.Patch("1020", 0x1EF258, {0xF4, 0xF4, 0xF4, 0xF4});   // bgm_on_ex
            // both the normal and the skip events finish by setting FG_SPECIAL 27
            h.RoomReload("1030", "1031", SteveReturnEventFlag, {Check(ev, 107, 0), Check(sp, 27, 1), Check(cut, CinematicCutFlag, 1)});
            // the player back where the cutscene left them, by the cutscene's own placement
            h.ReturnPlacement("1021", GraveyardReturnEventFlag,
                              {{0x65, 0x00, 0x00, 0x00},                                // load_work
                               {0x69, 0x0C, 0x00, 0x00, 0x00, 0x00},                    // common_ctr_base_pos_set
                               {0x64, 0x07, 0xB0, 0x36, 0x00, 0x00, 0x28, 0x23},        // player_ctr_pos_set
                               {0x69, 0x0D, 0x00, 0x00, 0x00, 0x00},                    // common_ctr_base_ang_set
                               {0x69, 0x0B, 0x00, 0x5A, 0x00, 0x00},                    // common_ctr_pos_set2
                               {0x64, 0x80}});                                          // player_ctr_motion_init
            h.ReturnPlacement("1031", SteveReturnEventFlag,
                              {{0x65, 0x00, 0x00, 0x00},
                               {0x69, 0x0C, 0x01, 0x00, 0x00, 0x00},
                               {0x64, 0x07, 0x00, 0x05, 0x00, 0x00, 0xF6, 0x2C},
                               {0x69, 0x0D, 0x00, 0x00, 0x00, 0x00},
                               {0x69, 0x0B, 0x00, 0x5A, 0x00, 0x00},
                               {0x69, 0x17, 0x01, 0x00},                                // common_ctr_flag_set
                               {0x64, 0x80}});
            // these rooms mark the map as visited, which changes the door logic in 1010 and 1050
            h.Nop("1020", "0x1EE352");
            h.Nop("1030", "0x27B5A2");
            // Steve must not change the player's weapon
            h.Nop("1030", "0x27B910");
            h.Nop("1030", "0x27B92C-0x27B932");
            // what Steve hands over is a randomized item, which 1031 gives instead so it can be retried
            h.Nop("1030", "0x27B940-0x27B950");
            h.Nop("1030", "0x27CA10-0x27CA20");
            // AddSteveHandover: without a free slot the game refuses the item and forgets it, so offer it again each time
            // the player enters the room until it has been taken. The room's own script clears FG_CUT_BG 20 later on in
            // this frame.
            h.EarlyBlock("1031", {Check(ev, SteveItemTakenEventFlag, 1), Check(cut, ItemTakenCutFlag, 0),
                                  {0x06, 0x08, 0x00, (uint8_t)steve.Item},   // cmpb VAR_ITEM_ID == the item
                                  SetEvent(SteveItemTakenEventFlag, 0)});
            h.EarlyBlock("1031", {Check(ev, 107, 0), Check(ev, SteveItemTakenEventFlag, 1), Check(rm, HandoverOfferedRoomFlag, 1),
                                  Check(cut, DoorTransitionCutFlag, 1), Check(cut, CinematicCutFlag, 1),
                                  {0x05, rm, HandoverOfferedRoomFlag, 0x00, 0x00, 0x00},
                                  {0x05, cut, ItemGetScreenCutFlag, 0x00, 0x00, 0x00},
                                  {0x08, 0x08, (uint8_t)steve.Item, (uint8_t)steve.Amount},   // setb VAR_ITEM_ID (and the amount: rooms.cpp Apply)
                                  {0x05, cut, ItemWithoutAskingCutFlag, 0x00, 0x00, 0x00}});
        }

        // ReCvDoorHelper.Begin (classic calls it for every generation)
        void Begin(Helper& h, bool doors, const Given& steve)
        {
            // do not lose the lighter when giving Rodrigo the medicine; do not put Rodrigo's gift into the special slot
            h.Nop("1000", "0x18CD7A");
            h.Nop("1000", "0x18DB74");
            h.Nop("1000", "0x18CD74");
            h.Nop("1000", "0x18DB7C");
            if (!doors)
            {
                // the cases of 102 and 103 where the briefcase can be taken and the medal used: 1021 and 1031 always load
                h.Nop("1010", "0x3EF2C");
                h.Nop("1010", "0x3EF38-0x3EF4C");
                h.Nop("1010", "0x3EF50-0x3EF5A");
                h.Nop("1050", "0x1DF2AA-0x1DF2BE");
                h.Nop("1050", "0x1DF2C2-0x1DF2CC");
            }
            FirstVisitCutscenes(h, steve);
            // once the training facility has been visited (FG_EVENT 189), the door from 2000 loads 2021, whose door to the
            // palace (2070) ignores the ID card lock (FG_EVENT 4); only 2020 has the card reader, so go there until the door
            // has been unlocked
            h.RoomReload("2021", "2020", -1, {Check(0x01, 4, 1)});
            h.Nop("1070", "0x1819AE");   // the window cutscene on item interaction
            if (doors)
            {
                h.SetFlag("20E0", 1, 19, 0);
                h.SetFlag("5040", 1, 19, 1);
            }
            // delete the Steve/Alfred cutscene
            h.Nop("3050", "0x15F288-0x15F2DA");
            h.Nop("3050", "0x15EEDC-0x15EEF6");
            if (!doors)
            {
                h.Patch("3060", 0x70A10 + 6, {0x00});   // a softlock entering 305 by the ladder without the silver key
                h.Patch("4080", 0x9F86C + 2, {0xC5});   // into 4011 straight after the Alfred cutscene
                h.Patch("40F0", 0x7241C + 2, {0xC5});
            }
            else
                h.SetFlag("4080", 1, 211, 0);
            // Steve at the airport
            h.Nop("5000", "0x187778-0x18777A");
            h.Nop("5000", "0x187784-0x18779C");
            if (doors)
            {
                h.SetFlag("6000", 1, 35, 0);
                h.SetFlag("6000", 1, 261, 0);
                h.Nop("70A0", "0x1F3140");   // no change to Chris
            }
            // the Sq. Valve Handle instead of the Socket, so the Octa Valve Handle can never be lost by combining it with
            // the Socket while it is still needed elsewhere
            h.Patch("A100", 0x53A0A + 2, {SqValveHandle});
            h.Patch("A100", 0x54668 + 1, {SqValveHandle});
            h.Patch("A100", 0x5467A + 2, {SqValveHandle});
            if (doors)   // the security card in A1C0 ends Claire's game: only once the gold dragonfly door in A1E0 is open
                h.Patch("A1C0", 0x1BA80A, {0x01, 0x0E,                           // if
                                           0x04, 0x01, 0xC0, 0x01, 0x00, 0x01,   //     ck FG_EVENT 448, 0, 1
                                           0x05, 0x01, 0xB9, 0x01, 0x00, 0x00,   //     set FG_EVENT 441, 0, 0
                                           0x03, 0x00,                           // endif
                                           0x05, 0x04, 0x02, 0x00, 0x00, 0x01,   // set FG_ROOM 2, 0, 1
                                           0x05, 0x04, 0x03, 0x00, 0x00, 0x01,   // set FG_ROOM 3, 0, 1
                                           0x05, 0x04, 0x04, 0x00, 0x00, 0x01,   // set FG_ROOM 4, 0, 1
                                           0x05, 0x04, 0x05, 0x00, 0x00, 0x01,   // set FG_ROOM 5, 0, 1
                                           0xF4, 0xF4});                         // nop
            // do not put Rodrigo's gift into the special slot
            h.Nop("8170", "0x14D26E");
            h.Nop("8170", "0x14EB68");
            if (doors)
            {
                h.SetFlag("8080", 1, 309, 1);
                h.SetFlag("8080", 1, 41, 0);
                h.SetFlag("80A0", 1, 354, 0);
            }
        }

        const BjNode* Door(const BjNode* rooms, const std::string& room, int index)
        {
            const BjNode* d = bj_at(bj_get(bj_get(rooms, room.c_str()), "doors"), index);
            if (!d)
                throw GenFailure("Internal error: door " + room + ":" + std::to_string(index) + " is not in the map.");
            return d;
        }

        int Int(const BjNode* n, int dflt)
        {
            int v;
            return bj_fixed(n, 1, &v) ? dflt : v;
        }
    }

    std::map<std::string, DoorEdits> PlanDoors(const BjNode* map, const Catalogue& cat, const ModBuilder& mod)
    {
        std::map<std::string, DoorEdits> ed;
        Helper h{ed};
        Begin(h, mod.DoorsRandom, SteveItem(map, cat, mod));
        if (!mod.DoorsRandom)
            return ed;
        const BjNode* rooms = bj_get(map, "rooms");
        // the script every room drops when doors are randomized (the rooms' "nop": classic's doorRando nop entries)
        for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
            for (const BjNode* f = bj_get(r, "nop") ? bj_get(r, "nop")->kid : nullptr; f; f = f->next)
                for (const BjNode* o = f->kid; o; o = o->next)
                    ed[f->key].Nops.push_back(bj_str(o) ? bj_str(o) : "");
        // the doors (Rdt.SetDoorTarget, CV): in each room file of the door
        for (const ModBuilder::DoorWrite& w : mod.DoorWrites)
        {
            const BjNode *door = Door(rooms, w.Room, w.Index), *room = bj_get(rooms, w.Room.c_str());
            const BjNode* rnd = bj_get(door, "randomize");
            if (rnd && rnd->type == BJ_BOOL && !rnd->b)
                continue;   // (classic: such a door is never moved)
            Exit x = Target(w.Target, w.Entrance);
            x.Id = Int(bj_get(door, "id"), -1);
            x.AltId = Int(bj_get(door, "altId"), -1);
            const char* cond = bj_str(bj_get(door, "condition"));
            x.Condition = cond ? cond : "";
            const BjNode* in = bj_get(door, "rdts") ? bj_get(door, "rdts") : bj_get(room, "rdts");
            for (const BjNode* f = in ? in->kid : nullptr; f; f = f->next)
            {
                std::string rdt = bj_str(f) ? bj_str(f) : "";
                Exit y = x;
                const BjNode* offs = bj_get(bj_get(door, "offsets"), rdt.c_str());
                for (const BjNode* o = offs ? offs->kid : nullptr; o; o = o->next)
                    y.Offsets.push_back(bj_str(o) ? bj_str(o) : "");
                DoorEdits& e = ed[rdt];
                e.Exits.push_back(y);
                // a door without script exits in this file: the override (classic: also for trigger 255, a script door
                // without offsets such as A0F0's to A200, a block no trigger ever activates: not written)
                if (y.Offsets.empty() && y.Id >= 0 && y.Id < 255)
                {
                    OverrideDoor(e, y.Id, y, cond ? cond : "");
                    if (y.AltId >= 0 && y.AltId < 255)
                        OverrideDoor(e, y.AltId, y, cond ? cond : "");
                }
            }
        }
        // the exits that take a door's target ("as": the submarine's arrival in 20E0 as the airport submarine's door 0)
        for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
            for (const BjNode* e = bj_get(r, "exits") ? bj_get(r, "exits")->kid : nullptr; e; e = e->next)
            {
                const char *as = bj_str(bj_get(e, "as")), *at = bj_str(bj_get(e, "at")), *rdt = bj_str(bj_get(e, "rdt"));
                if (!as || !at || !rdt)
                    continue;
                std::string a = as, room = a.substr(0, a.find(':'));
                int id = atoi(a.substr(a.find(':') + 1).c_str());
                for (const ModBuilder::DoorWrite& w : mod.DoorWrites)
                    if (w.Room == room && Int(bj_get(Door(rooms, w.Room, w.Index), "id"), -1) == id)
                        ed[rdt].Calls.push_back({(uint32_t)strtoul(at, nullptr, 16), Target(w.Target, w.Entrance)});
            }
        return ed;
    }

    void WriteDoorsInPlace(std::vector<uint8_t>& d, const std::string& rdt, DoorEdits& e)
    {
        auto at = [&](uint32_t o, size_t n) {
            if ((uint64_t)o + n > d.size())
                Misfit(rdt, "no script at " + std::to_string(o));
            return &d[o];
        };
        // every script instruction (each procedure: scd0, scd1, the events, to its End)
        uint32_t hed03 = pc_rd32(at(0x1C, 4)), first = pc_rd32(at(hed03, 4));
        uint32_t scd0 = hed03 + first, scd1 = hed03 + pc_rd32(at(hed03 + 4, 4));
        std::vector<uint32_t> starts;
        for (uint32_t k = 0; k * 4 < first; k++)
        {
            uint32_t v = pc_rd32(at(hed03 + 4 * k, 4));
            if (v)
                starts.push_back(hed03 + v), first = std::min(first, v);
        }
        std::vector<uint32_t> insns;
        {
            std::vector<uint32_t>& s = starts;
            std::sort(s.begin(), s.end());
            s.erase(std::unique(s.begin(), s.end()), s.end());
            for (size_t i = 0; i < s.size(); i++)   // (rdx.py disasm_block: a linear sweep to the End outside any block)
            {
                uint32_t o = s[i], next = i + 1 < s.size() ? s[i + 1] : (uint32_t)d.size();
                std::vector<uint32_t> ends;
                while (o < next && o < d.size())
                {
                    while (!ends.empty() && ends.back() <= o)
                        ends.pop_back();
                    int len = o + 2 <= d.size() ? InsnLen(&d[o]) : 0;
                    if (len <= 0 || o + (uint32_t)len > d.size())
                        Misfit(rdt, "the scripts do not parse at " + std::to_string(o));
                    insns.push_back(o);
                    uint8_t op = d[o];
                    if (op == 0x01)
                        ends.push_back(o + d[o + 1] + 1);
                    else if (op == 0x02)
                    {
                        if (!ends.empty())
                            ends.pop_back();
                        ends.push_back(o + d[o + 1]);
                    }
                    else if (op == 0x03 && !ends.empty())
                        ends.pop_back();
                    o += (uint32_t)len;
                    if (ends.empty() && (op == 0x00 || (op == 0xFF && s[i] != scd0 && s[i] != scd1)))   // (EvtEnd: an event's end)
                        break;
                }
            }
        }
        // Begin's nops as classic's Rdt.Nop: every instruction from the first offset up to the second (none there: none),
        // then the room's door rando nops (strict: the map's, as the items'), then Begin's patches over them (classic's
        // Save: the opcodes, then the patches; no two of them meet in the map). A patch past the file: none (a room file
        // of the made-up disc of ctest biorand_golden; the player's disc has every one, ctest biorand_disc).
        std::vector<int> lens;
        for (uint32_t o : insns)
            lens.push_back(InsnLen(&d[o]));
        for (const std::string& n : e.BeginNops)
        {
            size_t dash = n.find('-');
            uint32_t a = (uint32_t)strtoul(n.c_str(), nullptr, 16), b = dash == std::string::npos ? a : (uint32_t)strtoul(n.c_str() + dash + 1, nullptr, 16);
            for (size_t i = 0; i < insns.size(); i++)
                if (insns[i] >= a && insns[i] <= b)
                    std::fill(d.begin() + insns[i], d.begin() + insns[i] + lens[i], 0xF4);
        }
        for (const std::string& n : e.Nops)
            Nop(d, rdt, n);
        for (const auto& [o, bytes] : e.Patches)
            if (o + bytes.size() <= d.size())
                std::copy(bytes.begin(), bytes.end(), d.begin() + o);
        if (e.Exits.empty() && e.Calls.empty())
            return;

        // the trigger records
        uint32_t rom = pc_rd32(at(0x10, 4)), etc = pc_rd32(at(rom + 4 * P_ETC, 4)), netc = pc_rd32(at(rom + 0x80 + 4 * P_ETC, 4));
        // (M8) a door with script exits here whose trigger nothing starts any more: no native door (type 0) record, and no
        // script instruction asks "player at the trigger" once the nops are in (the map's door rando nops take the room's
        // own handling away, as for 10B0's trigger 11: its first-visit event and the EtcAtariSet2 that makes it a door
        // later). Classic gives such a door no override (it has offsets), so it would never open: it gets one
        for (const Exit& x : std::vector<Exit>(e.Exits))
            for (int id : {x.Id, x.AltId})
            {
                if (x.Offsets.empty() || id < 0 || id >= 255)
                    continue;
                const uint8_t* t = (uint32_t)id < netc ? at(etc + (uint32_t)id * ATR, ATR) : nullptr;
                bool asked = t && t[ATR_TYPE] == 0;
                for (uint32_t o : insns)
                    asked |= o + 6 <= d.size() && d[o] == 0x04 && d[o + 1] == 0x0A && d[o + 2] == 0x17 && d[o + 3] == 0x00 && d[o + 4] == id;
                if (!asked)
                    OverrideDoor(e, id, x, x.Condition);
            }
        // a trigger of the door (classic: its id; here its altId too, the second trigger to the same place, so its native
        // exit agrees with the override instead of keeping the vanilla target)
        auto rewrite = [&](int id, const Exit& x) {
            if (id < 0 || id >= 255)
                return;
            // its record, when the record is a native door (type 0) in this file: classic's IsNativeDoor (MirrorDoorTargets'
            // guard): another type is no door until a script makes it one, and its prm are something else (a camera, a
            // message). Classic writes it only for a door without script exits here; but a door with them can have a
            // native record too, off at load and switched on by the script once the door is opened (7050's trigger 2,
            // 8090's 0): left vanilla it led to the vanilla room from then on (the leak check, M8; the audit's issue 2)
            uint8_t* t = (uint32_t)id < netc ? at(etc + (uint32_t)id * ATR, ATR) : nullptr;
            if (t && t[ATR_TYPE] == 0)
                t[ATR_PRM0] = x.Stage, t[ATR_PRM0 + 1] = x.Room, t[ATR_PRM0 + 2] = x.Entrance, e.Triggers++;
            // every EtcAtariSet2 (trigger, u16 attr, prm0..3, type, pad) that makes it a door: it would restore the vanilla
            // target (A0C0 -> A100 once the valve is open, 2080 -> 2020)
            for (uint32_t o : insns)
                if (d[o] == 0x25 && d[o + 1] == id && d[o + 8] == 0)
                    d[o + 4] = x.Stage, d[o + 5] = x.Room, d[o + 6] = x.Entrance, e.Atari2++;
        };
        for (const Exit& x : e.Exits)
        {
            rewrite(x.Id, x);
            rewrite(x.AltId, x);
            for (const std::string& spec : x.Offsets)
                for (uint32_t o : Insns(d, rdt, spec))
                {
                    uint8_t* p = &d[o];
                    if (p[0] == 0x37 || p[0] == 0xB6)   // RoomCaseNo, RoomSoundCase
                        p[1] = x.Variant;
                    else if (p[0] == 0x33)              // SetDoorCall ?, u16 attr, stage, room, pos, door type
                        p[4] = x.Stage, p[5] = x.Room, p[6] = x.Entrance, p[7] = 0;
                    else
                        Misfit(rdt, "no door call at " + spec + " (op " + std::to_string(p[0]) + ")");
                    e.Ops++;
                }
        }
        for (const auto& [o, x] : e.Calls)
        {
            uint8_t* p = at(o, 8);
            if (p[0] != 0x33)
                Misfit(rdt, "no door call at " + std::to_string(o) + " (op " + std::to_string(p[0]) + ")");
            p[4] = x.Stage, p[5] = x.Room, p[6] = x.Entrance;   // (its door type stays: the submarine's arrival, no door)
            e.Ops++;
        }
    }

    // Classic's AppendFrameOpcodes: the early blocks at the head of scd1; the overrides (AdditionalFrameOpcodes) at the end
    // of scd1, in front of its End, when the room has more than two procedures (events), else at its head behind the early
    // blocks (classic's HACK). At the end the room's own code sees the trigger first: a door its script keeps locked (an
    // examine trigger until a script makes it a door) stays locked. Every room with events ends scd1 with its End right in
    // front of the next procedure, and scd1 lies behind scd0 (both checked on the disc). Classic's PrependOpcodes has no
    // padding; each block is padded to 64 bytes here so the file behind it keeps its alignment (as the start inventory).
    void InsertDoorBlocks(std::vector<uint8_t>& d, const std::string& rdt, const DoorEdits& e)
    {
        uint32_t hed03 = d.size() >= 0x20 ? pc_rd32(&d[0x1C]) : 0, first = (uint64_t)hed03 + 8 <= d.size() ? pc_rd32(&d[hed03]) : 0, procs = 0;
        for (uint32_t k = 0; k * 4 < first && hed03 + 4 * k + 4 <= d.size(); k++, procs++)   // (the table: up to the first code)
            if (pc_rd32(&d[hed03 + 4 * k]) && pc_rd32(&d[hed03 + 4 * k]) < first)
                first = pc_rd32(&d[hed03 + 4 * k]);
        bool atEnd = procs > 2;
        Op early = e.Early, frame = atEnd ? e.Frame : Op(), init = e.Init;
        if (!atEnd)
            Add(early, e.Frame);
        struct Block
        {
            Op* b;
            int proc;
            bool end;
        };
        for (const Block& k : {Block{&frame, 1, true}, Block{&early, 1, false}, Block{&init, 0, false}})   // (the highest first)
        {
            if (k.b->empty())
                continue;
            PadBlock(*k.b);
            std::string why = InsertBlock(d, k.proc, *k.b, k.end);
            if (!why.empty())
                Misfit(rdt, std::string(k.proc ? "the frame script's" : "the entry script's") + " door block: " + why);
        }
    }
}
