// The door writer (plan §2.2 rdx_doors and door_helper Begin/End): the door randomizer's result (ModBuilder::DoorWrites)
// and classic's ReCvDoorHelper patches, as edits of the room files (docs/modding/ROOM_FORMAT.md). Ported from classic's
// Rdt.cs (SetDoorTarget's CV branch, OverrideDoor, PrependOpcodes, AppendFrameOpcodes), RECV/ReCvDoorHelper.cs and
// ScdCondition.GenerateCv. A place is one room of the map with every room file of it (its "rdts": story cases, 1020 and
// 1021 alike), so a door's exit is written into each of its room files: classic's End (MirrorDoorTargets 1021 -> 1020,
// 1031 -> 1030) is that, for every room of several files.
//  - a door's trigger record (ETC type 0, a native door) gets prm0..2 = the target's stage, room and entry position; every
//    EtcAtariSet2 that makes the trigger a door again gets them too; its script exits in that file (offsets: SetDoorCall,
//    RoomCaseNo, RoomSoundCase) the target, its case;
//  - a door without script exits in a file gets classic's override: in the frame script, "player at the trigger: case,
//    SetDoorCall to the target" (under the door's condition), and before it the early block that sets the case once a
//    native door transition through the trigger has started; so does a door whose script exits are left with nothing to
//    start them (M8: its trigger no native door, and no script instruction asks for it once the door rando nops are in -
//    10B0's trigger 11, whose first-visit event and later door the room's nop removes);
//  - Begin: nops, byte patches, flags set by the entry script and early frame blocks (the first-visit cutscene rooms 1020
//    and 1030, Steve's handover in 1031, the palace hall reload 2021 -> 2020), some always, some only with or without door
//    rando, as classic.
// Blocks go to the head of the entry script (scd0: Begin's flags) and of the frame script (scd1: the early blocks); the
// overrides to the end of scd1 in front of its End when the room has events, else behind the early blocks (classic's
// AppendFrameOpcodes); each padded to 64 bytes (rooms.h InsertBlock).
#pragma once

#include "../core/brn_json.h"
#include "../core/items.h"
#include "../core/mod_builder.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace brn
{
    struct DoorEdits   // one room file's
    {
        struct Exit   // a door of the file that leads elsewhere now
        {
            int Id = -1, AltId = -1;
            std::vector<std::string> Offsets;   // its script exits in this file (the map's offsets[rdt])
            std::string Condition;              // the map's condition (classic's ScdCondition), "" none
            uint8_t Stage = 0, Room = 0, Entrance = 0, Variant = 0;
        };
        std::vector<Exit> Exits;
        std::vector<std::pair<uint32_t, Exit>> Calls;   // an exit "as" a door (rooms[].exits[].as): its SetDoorCall, that door's target
        std::vector<std::string> Nops;                  // instructions removed: the room's door rando "nop" (the map's: strict)
        std::vector<std::string> BeginNops;             // Begin's (classic's Rdt.Nop: the instructions there, if any)
        std::vector<std::pair<uint32_t, std::vector<uint8_t>>> Patches;   // bytes at an offset (Begin's)
        std::vector<uint8_t> Init;    // head of scd0: Begin's SetFlag
        std::vector<uint8_t> Early;   // head of scd1: the early frame blocks (Begin's, then the overrides' case blocks)
        std::vector<uint8_t> Frame;   // the overrides (classic: AdditionalFrameOpcodes): end of scd1, or behind Early
        int Triggers = 0, Atari2 = 0, Ops = 0;          // written in place (the log)
        // Begin's edits only: classic's GetRdt gives no room for a file the game data lacks, and its edits are dropped
        bool BeginOnly() const { return Exits.empty() && Calls.empty() && Nops.empty(); }
    };

    // every room file's edits: Begin always; with mod.DoorsRandom the rooms' nops, the door writes and the "as" exits
    std::map<std::string, DoorEdits> PlanDoors(const BjNode* map, const Catalogue& cat, const ModBuilder& mod);
    // the edits in place (offsets are the disc file's: before any insertion); Misfit when the file does not fit
    void WriteDoorsInPlace(std::vector<uint8_t>& room, const std::string& rdt, DoorEdits& e);
    // the blocks: scd1's first (behind scd0 in every room), then scd0's; Misfit when they do not go in
    void InsertDoorBlocks(std::vector<uint8_t>& room, const std::string& rdt, const DoorEdits& e);
}
