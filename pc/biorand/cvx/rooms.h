// The room pass (plan §2.2 rdx_items): what the item stages decided, written into the room files of the disc
// (docs/modding/ROOM_FORMAT.md). Every room file of a place (the map's rdts) gets its slots' edits; only files that
// changed are written, each the disc's file with those bytes changed (lz.h: LzSplice keeps the disc's compression):
//  - a pickup record (the slot's record, and the record shown when another: "model") gets type = the item it gives and
//    wrk_no = its amount ("Generated pickups"), so the record's own model is swapped by "Show Randomized Item Models";
//  - a script that gives or checks the item (offsets: Sv sb_id, CmpB sb_id, PlItemCheck, PlItemChangeM, FlrAtariSet2)
//    gets the item as its operand, as classic's Rdt.SetItem / SetCvItemOpcode; the slot's nop list is removed (0xF4);
//  - the start inventory is a block at the head of room 0/0's entry script (RM_0000.RDX scd0), run on a new game:
//    IfelCk, Ck ev_flg 1 clear, PlItemChangeM 145 X (the Playing Manual's word becomes X) or 0 X (the first empty
//    word), PlItemTamaSet X count, Endif (classic's ReCvRandomiser.PostGenerate; host glue biorand_glue.c
//    pc_biorand_start_kit runs the same block for a co-op guest, with the mod's start_kit behaviour).
// The door writer's edits (doors.h: the door randomizer's exits, classic's door helper) go into the same pass: in place
// first (doors, then items: every offset the disc's), then its blocks (scd1, then scd0), then the start inventory.
#pragma once

#include "../core/brn_json.h"
#include "../core/gen_log.h"
#include "../core/mod_builder.h"
#include "disc.h"
#include "mod_writer.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace brn
{
    std::string RoomFile(const std::string& rdt);   // "10B0" -> "RM_0110.RDX" (stage + 1 and room in hex, then the case)
    int InsnLen(const uint8_t* p);                   // a script instruction's bytes (pc/tools/rdx.py insn_len), 0 unknown
    // the start inventory's block into room (an expanded room file) at the head of its entry script, padded to a multiple
    // of 64 bytes (everything after it keeps its alignment), every offset behind it moved; "" or why not
    std::string InsertStartKit(std::vector<uint8_t>& room, const std::vector<Given>& inventory);
    // block into room at the head of script procedure proc (0 scd0, the entry script; 1 scd1, the frame script; 2..
    // the events), or atEnd in front of its last 2 bytes (its End, just before the next procedure), every offset behind
    // it moved as InsertStartKit; "" or why not. Pad it first (PadBlock).
    std::string InsertBlock(std::vector<uint8_t>& room, int proc, const std::vector<uint8_t>& block, bool atEnd = false);
    // to a multiple of 64 bytes with a block that never runs (IfelCk, Ck ev_flg 1 clear and set, zeros)
    void PadBlock(std::vector<uint8_t>& block);
    // the instruction offsets of a map offset spec ("0xA" or "0xA-0xB": every instruction from A up to B) in room; their
    // removal (every byte 0xF4, classic's CV nop). Misfit when no instruction starts there.
    std::vector<uint32_t> Insns(const std::vector<uint8_t>& room, const std::string& rdt, const std::string& spec);
    void Nop(std::vector<uint8_t>& room, const std::string& rdt, const std::string& spec);
    [[noreturn]] void Misfit(const std::string& rdt, const std::string& why);   // GenFailure "The map data does not fit this disc"
    // the room files changed by mod into w; check() between rooms (it throws to cancel). The number written.
    int WriteRooms(const Disc& disc, const BjNode* map, const ModBuilder& mod, GenLog& log, ModWriter& w, const std::function<void()>& check,
                   int threads = 0);
}
