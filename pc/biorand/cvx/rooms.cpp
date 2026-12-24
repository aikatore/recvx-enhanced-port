#include "rooms.h"

#include "../core/classic_randomizer.h"
#include "../core/items.h"
#include "doors.h"
#include "lz.h"
#include "pc_parse.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <map>
#include <mutex>
#include <thread>

namespace brn
{
    namespace
    {
        const char* const kRoomNames[] = {   // RDX_LNK.AFS's entries in order (decomp ps2_dvd_image.c rdx_files[])
#include "rdx_names.inc"
        };

        // pc/tools/rdx.py OP_LEN and CTRL_LEN (net/coop_proto.c coop_insn_len_raw has the same: the module has its own)
        const uint8_t kOpLen[256] = {
            2, 2, 2, 2, 6, 6, 4, 6, 4, 4, 4, 4, 4, 4, 6, 2, 2, 2, 2, 4, 4, 4, 2, 8, 2, 8, 2, 6, 6, 4, 6, 4,
            4, 6, 4, 6, 4, 10, 2, 2, 2, 2, 4, 2, 4, 2, 2, 4, 4, 2, 12, 8, 12, 4, 6, 2, 6, 4, 2, 6, 4, 4, 4, 4,
            8, 2, 4, 4, 6, 2, 8, 10, 6, 10, 8, 4, 6, 4, 14, 6, 2, 12, 12, 12, 12, 2, 6, 2, 14, 12, 4, 2, 2, 6, 4, 2,
            6, 2, 6, 2, 1, 4, 1, 1, 6, 1, 2, 2, 8, 22, 22, 12, 2, 2, 14, 22, 4, 4, 4, 6, 14, 6, 2, 10, 10, 4, 4, 6,
            4, 2, 4, 2, 8, 4, 16, 2, 10, 2, 2, 12, 6, 2, 4, 4, 2, 4, 2, 2, 4, 4, 2, 8, 12, 4, 4, 6, 2, 4, 2, 2,
            6, 2, 4, 12, 4, 4, 4, 4, 10, 2, 10, 6, 6, 4, 2, 4, 22, 6, 4, 8, 4, 4, 2, 2, 2, 10, 16, 2, 2, 2, 6, 4,
            28, 2, 6, 4, 8, 2, 2, 4, 8, 4, 2, 2, 4, 2, 2, 2, 4, 10, 10, 2, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 4, 3, 4, 2, 2, 1, 1, 2,
        };
        const uint8_t kCtrl100[][2] = {{0, 1}, {7, 7}, {12, 5}, {13, 5}, {52, 1}, {128, 1}, {129, 11}, {130, 1}, {131, 3},
                                       {132, 5}, {137, 3}, {139, 1}, {140, 7}, {141, 5}, {142, 1}, {143, 3}, {145, 5}, {150, 3}};
        const uint8_t kCtrl102[][2] = {{1, 1}, {20, 3}};
        const uint8_t kCtrl103[][2] = {{0, 1}, {128, 1}, {139, 1}, {143, 5}, {144, 1}, {146, 7}, {147, 7}, {148, 3}, {149, 3}};
        const uint8_t kCtrl105[][2] = {{0, 1},   {2, 2},   {3, 2},   {4, 2},   {5, 5},   {6, 5},   {7, 7},   {8, 7},   {9, 5},
                                       {10, 5},  {11, 5},  {12, 5},  {13, 5},  {14, 3},  {15, 5},  {16, 5},  {17, 2},  {18, 2},
                                       {19, 2},  {21, 3},  {22, 5},  {23, 3},  {24, 7},  {25, 7},  {26, 9},  {27, 7},  {28, 2},
                                       {29, 2},  {30, 2},  {31, 2},  {32, 2},  {33, 2},  {34, 9},  {35, 7},  {36, 1},  {38, 9},
                                       {40, 3},  {41, 3},  {42, 3},  {43, 4},  {44, 4},  {45, 4},  {46, 3},  {47, 1},  {48, 3},
                                       {49, 3},  {50, 3},  {51, 5},  {52, 3},  {53, 3},  {132, 5}, {140, 7}, {141, 5}};
        template <size_t N> int Sub(const uint8_t (&t)[N][2], int sub)
        {
            for (const auto& e : t)
                if (e[0] == sub)
                    return 1 + e[1];
            return 1;   // (an unknown sub-command is not consumed: the game runs its byte as the next opcode, RM_3020 event 6
                        // relies on it; rdx.py insn_len, coop_insn_len_raw)
        }

        // (offsets and counts come from the file: a damaged one's must not wrap in 32 bits)
        uint32_t Rd32(const std::vector<uint8_t>& d, size_t o) { return o < d.size() && d.size() - o >= 4 ? pc_rd32(d.data() + o) : 0; }
        void Wr32(std::vector<uint8_t>& d, size_t o, uint32_t v)
        {
            for (int k = 0; k < 4; k++)
                d[o + (size_t)k] = (uint8_t)(v >> (8 * k));
        }

        // a room file's layout (ROOM_FORMAT.md "Room file layout")
        enum { HED = 0x10, ROM_PTR = 0, ROM_CNT = 0x80, ETTY = 0x24, CUT = 0x2A8 };
        enum { P_CUT = 0, P_ENE = 2, P_ITM = 4, P_EVT = 12 };

        struct Edits
        {
            std::vector<std::pair<int, Given>> Records;   // record, what it gives (Amount: wrk_no)
            std::vector<std::pair<int, int>> Shown;       // a record shown for another: record, item
            std::vector<std::pair<uint32_t, Given>> Ops;  // a script operand: offset, what it gives
            std::vector<std::string> Nops;                // "0xA" or "0xA-0xB"
            int Slots = 0;
        };

        uint32_t Hex(const std::string& s) { return (uint32_t)strtoul(s.c_str(), nullptr, 16); }

        void Apply(std::vector<uint8_t>& d, const std::string& rdt, const Edits& e)
        {
            uint32_t rom = Rd32(d, HED), itmp = Rd32(d, rom + ROM_PTR + 4 * P_ITM), nitm = Rd32(d, rom + ROM_CNT + 4 * P_ITM);
            auto record = [&](int r) {
                uint64_t o = itmp + (uint64_t)r * ETTY;
                if (r < 0 || (uint32_t)r >= nitm || o + ETTY > d.size())
                    Misfit(rdt, "no item record " + std::to_string(r));
                return (size_t)o;
            };
            for (const auto& [r, g] : e.Records)
            {
                size_t o = record(r);
                d[o + 6] = (uint8_t)g.Item, d[o + 7] = (uint8_t)(g.Item >> 8);   // type: the item the pickup gives
                d[o + 10] = (uint8_t)g.Amount;                                     // wrk_no: its amount (0: the game's)
            }
            for (const auto& [r, item] : e.Shown)
            {
                size_t o = record(r);
                d[o + 6] = (uint8_t)item, d[o + 7] = (uint8_t)(item >> 8);
            }
            for (const auto& [o, g] : e.Ops)
            {
                int item = g.Item;
                if (o + 6 > d.size())
                    Misfit(rdt, "no script at " + std::to_string(o));
                uint8_t* p = &d[o];
                switch (p[0])
                {
                case 0x08:                                      // Sv var, value, a byte the game skips: for sb_id the amount
                    p[2] = (uint8_t)item;                       // (0: the game's; pc_script_item_rounds)
                    if (p[1] == 8)
                        p[3] = (uint8_t)g.Amount;
                    break;
                case 0x11: p[1] = (uint8_t)item; break;        // PlItemCheck item
                case 0xC7: p[2] = (uint8_t)item, p[3] = (uint8_t)g.Amount; break;   // PlItemChangeM old, new, the same byte
                case 0x7C: p[4] = (uint8_t)item; break;        // FlrAtariSet2 (room 10B's prm0)
                case 0x06:                                      // CmpB sb_id == value
                    if (p[1] != 8 || p[2] != 0)
                        Misfit(rdt, "the CmpB at " + std::to_string(o) + " is no sb_id ==");
                    p[3] = (uint8_t)item;
                    break;
                default: Misfit(rdt, "no item operand at " + std::to_string(o) + " (op " + std::to_string(p[0]) + ")");
                }
            }
            for (const std::string& n : e.Nops)
                Nop(d, rdt, n);
        }

        // the start inventory's block: IfelCk n, Ck ev_flg 1 clear, the items, Endif; then, to a multiple of 64 bytes, a
        // block that never runs (Ck ev_flg 1 clear and set) holding zeros
        std::vector<uint8_t> KitBlock(const std::vector<Given>& inv)
        {
            static const uint8_t ck[6] = {0x04, 0x01, 0x01, 0x00, 0x00, 0x01};
            std::vector<uint8_t> b = {0x01, 0};
            b.insert(b.end(), ck, ck + 6);
            for (size_t i = 0; i < inv.size(); i++)
            {
                uint8_t item = (uint8_t)inv[i].Item;
                int n = inv[i].Amount;
                b.insert(b.end(), {0xC7, (uint8_t)(i ? 0 : 145), item, 0x00});
                b.insert(b.end(), {0xC9, item, (uint8_t)n, (uint8_t)(n >> 8)});
            }
            b.insert(b.end(), {0x03, 0x00});
            b[1] = (uint8_t)(b.size() - 2);
            PadBlock(b);
            return b;
        }
    }

    [[noreturn]] void Misfit(const std::string& rdt, const std::string& why)
    {
        throw GenFailure("The map data does not fit this disc: " + RoomFile(rdt) + " (" + rdt + "): " + why + ".");
    }

    std::vector<uint32_t> Insns(const std::vector<uint8_t>& d, const std::string& rdt, const std::string& spec)
    {
        size_t dash = spec.find('-');
        uint32_t a = Hex(spec.substr(0, dash)), b = dash == std::string::npos ? a : Hex(spec.substr(dash + 1));
        std::vector<uint32_t> at;
        for (uint32_t o = a; o <= b;)
        {
            int len = o + 2 <= d.size() ? InsnLen(&d[o]) : 0;
            if (len <= 0 || o + (uint32_t)len > d.size())
                Misfit(rdt, "no instruction at " + spec);
            at.push_back(o);
            o += (uint32_t)len;
        }
        return at;
    }

    void Nop(std::vector<uint8_t>& d, const std::string& rdt, const std::string& spec)
    {
        for (uint32_t o : Insns(d, rdt, spec))
            memset(&d[o], 0xF4, (size_t)InsnLen(&d[o]));   // (classic's CV nop: every byte 0xF4, ComNext)
    }

    void PadBlock(std::vector<uint8_t>& b)
    {
        static const uint8_t ck[6] = {0x04, 0x01, 0x01, 0x00, 0x00, 0x01};
        size_t pad = (64 - b.size() % 64) % 64;
        if (pad && pad < 14)
            pad += 64;
        if (pad)
        {
            size_t at = b.size();
            b.insert(b.end(), {0x01, (uint8_t)(pad - 2)});
            b.insert(b.end(), ck, ck + 6);
            b.insert(b.end(), {0x04, 0x01, 0x01, 0x00, 0x00, 0x00});
            b.resize(at + pad, 0);
        }
    }

    std::string RoomFile(const std::string& rdt)
    {
        char s[32];
        int stage = (int)strtol(rdt.substr(0, 1).c_str(), nullptr, 16) - 1, room = (int)strtol(rdt.substr(1, 2).c_str(), nullptr, 16);
        snprintf(s, sizeof(s), "RM_%d%02d%c.RDX", stage, room, rdt.size() > 3 ? rdt[3] : '0');
        return s;
    }

    int InsnLen(const uint8_t* p)
    {
        switch (p[0])
        {
        case 100: return Sub(kCtrl100, p[1]);
        case 102: return Sub(kCtrl102, p[1]);
        case 103: return Sub(kCtrl103, p[1]);
        case 105: return Sub(kCtrl105, p[1]);
        }
        return kOpLen[p[0]];
    }

    std::string InsertStartKit(std::vector<uint8_t>& d, const std::vector<Given>& inv)
    {
        if (inv.empty())
            return "";
        if (inv.size() > 30)
            return "more than 30 items";
        return InsertBlock(d, 0, KitBlock(inv));
    }

    std::string InsertBlock(std::vector<uint8_t>& d, int proc, const std::vector<uint8_t>& b, bool atEnd)
    {
        uint32_t size = (uint32_t)d.size(), rom = Rd32(d, HED), hed03 = Rd32(d, 0x1C), scd0 = Rd32(d, hed03);
        if (size < 0x100 || rom > size - 0x100 || !hed03 || hed03 > size - 8 || scd0 < 8 || proc < 0 || (uint32_t)proc * 4 >= scd0)
            return "no room file";
        uint32_t at = Rd32(d, hed03 + 4 * (uint32_t)proc), x = hed03 + at;   // the procedure's head
        if (at < 8 || x >= size)
            return "no room file";
        uint32_t first = scd0, scripts = 0;   // the script table: offsets up to the first code
        for (uint32_t k = 0; k * 4 < first && hed03 + k * 4 + 4 <= size; k++, scripts++)
            if (Rd32(d, hed03 + k * 4) && Rd32(d, hed03 + k * 4) < first)
                first = Rd32(d, hed03 + k * 4);
        if ((uint32_t)proc >= scripts)
            return "no such script";
        if (atEnd)   // in front of its last 2 bytes, its End (the next procedure's head - 2; classic's AppendFrameOpcodes)
        {
            uint32_t next = 0;
            for (uint32_t k = 0; k < scripts; k++)
                if (Rd32(d, hed03 + 4 * k) > at && (!next || Rd32(d, hed03 + 4 * k) < next))
                    next = Rd32(d, hed03 + 4 * k);
            if (!next || next - at < 2 || hed03 + next > size || d[hed03 + next - 2] || d[hed03 + next - 1])
                return "the script does not end with its End in front of the next one";
            x = hed03 + next - 2;
        }
        uint32_t n = (uint32_t)b.size();
        auto move = [&](size_t o) {   // an offset in the file: behind the block, it moves with it
            uint32_t v = Rd32(d, o);
            if (v >= x && v < size)
                Wr32(d, o, v + n);
        };
        // what may point behind the procedure: the header's sections, the tables of models, motions and textures, the
        // script table; the room block's records lie in front of the scripts in every room (checked, not moved)
        for (int p = 0; p < 16; p++)
        {
            uint32_t v = Rd32(d, rom + ROM_PTR + 4 * (uint32_t)p);
            if (p != P_EVT && v >= x && v < size)   // (evtp: unused, hed03 is the scripts')
                return "the room block points behind the script";
        }
        for (uint32_t c = 0, cut = Rd32(d, rom + ROM_PTR + 4 * P_CUT), nc = std::min<uint32_t>(Rd32(d, rom + ROM_CNT), size / CUT); c < nc; c++)
            if (Rd32(d, cut + c * CUT + 4) >= x)
                return "a camera's areas lie behind the script";
        uint32_t hed01 = Rd32(d, 0x14), hed02 = Rd32(d, 0x18), hed04 = Rd32(d, 0x20);
        uint32_t ene = Rd32(d, rom + ROM_CNT + 4 * P_ENE), obj = Rd32(d, rom + ROM_CNT + 12), itm = Rd32(d, rom + ROM_CNT + 4 * P_ITM);
        if (hed04 < x || hed04 > size - 4)
            return "the texture table is not behind the scripts";
        if (ene > size / 4 || obj > size / 4 || itm > size / 4 || Rd32(d, hed04) > size / 4)
            return "its tables do not fit into it";
        uint32_t models = 1 + (obj > 4 ? obj - 4 : 0) + itm, enep = Rd32(d, rom + ROM_PTR + 4 * P_ENE);
        for (uint32_t e = 0; e < ene; e++)
            models += Rd32(d, enep + e * ETTY) & 1;
        for (uint32_t k = 0; k < models; k++)
            move(hed01 + 4 * k);
        for (uint32_t k = 0; k < ene + 3; k++)
            move(hed02 + 4 * k);
        for (uint32_t k = 0, nt = Rd32(d, hed04); k < nt; k++)
            move(hed04 + 4 + 4 * k);
        for (uint32_t k = 0; k < scripts; k++)   // (relative to the table; a procedure starting at x now starts with the block)
            if (hed03 + Rd32(d, hed03 + 4 * k) > x)
                Wr32(d, hed03 + 4 * k, Rd32(d, hed03 + 4 * k) + n);
        move(0x20);
        d.insert(d.begin() + x, b.begin(), b.end());
        return "";
    }

    int WriteRooms(const Disc& disc, const BjNode* map, const ModBuilder& mod, GenLog& log, ModWriter& w, const std::function<void()>& check,
                   int threads)
    {
        const Catalogue cat = ReadCatalogue(map);
        std::map<std::string, Edits> edits;
        const BjNode* rooms = bj_get(map, "rooms");
        for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
        {
            const BjNode *items = bj_get(r, "items"), *all = bj_get(r, "rdts");
            for (const BjNode* e = items ? items->kid : nullptr; e; e = e->next)
            {
                auto g = mod.Slots.find(SlotKey(e));
                if (g == mod.Slots.end() || !SlotInGame(e, mod.DoorsRandom))
                    continue;
                int rec = -1, shown = -1;
                bj_fixed(bj_get(e, "record"), 1, &rec);
                bj_fixed(bj_get(e, "model"), 1, &shown);
                const BjNode* in = bj_get(e, "rdts") ? bj_get(e, "rdts") : all;
                for (const BjNode* f = in ? in->kid : nullptr; f; f = f->next)
                {
                    std::string rdt = bj_str(f) ? bj_str(f) : "";
                    Edits& ed = edits[rdt];
                    ed.Slots++;
                    Given give = {g->second.Item, PickupQuantity(cat, g->second.Item, g->second.Amount)};
                    if (rec >= 0)
                        ed.Records.push_back({rec, give});
                    if (shown >= 0 && shown != rec)
                        ed.Shown.push_back({shown, g->second.Item});
                    const BjNode* offs = bj_get(bj_get(e, "offsets"), rdt.c_str());
                    for (const BjNode* o = offs ? offs->kid : nullptr; o; o = o->next)
                        ed.Ops.push_back({Hex(bj_str(o) ? bj_str(o) : "0"), give});
                    const BjNode* nops = bj_get(bj_get(e, "nop"), rdt.c_str());
                    for (const BjNode* o = nops ? nops->kid : nullptr; o; o = o->next)
                        ed.Nops.push_back(bj_str(o) ? bj_str(o) : "0");
                }
            }
        }
        if (!mod.Inventory.empty())
            edits["1000"];   // (room 0/0: the start inventory)
        std::map<std::string, DoorEdits> doors = PlanDoors(map, cat, mod);   // (Begin's patches in every run)
        for (const auto& d : doors)
            edits[d.first];

        // the room archive's table
        int64_t afs = disc.Size("RDX_LNK.AFS");
        std::vector<uint8_t> table(8);
        int count = afs > 8 && disc.At("RDX_LNK.AFS", 0, table.data(), 8) ? pc_afs_count(table.data(), (uint64_t)afs) : -1;
        table.resize(8 + (size_t)std::max(count, 0) * 8);
        if (count != (int)(sizeof(kRoomNames) / sizeof(kRoomNames[0])) || !disc.At("RDX_LNK.AFS", 0, table.data(), (int64_t)table.size()))
            throw DiscFailure("The disc's room archive RDX_LNK.AFS is not the one of Code: Veronica X.");

        int written = 0;
        uint64_t bytes = 0, disc_bytes = 0;
        uint32_t most = 0;   // the biggest room file (4970 KB on the disc; a broken table's entry fails when it is read)
        for (int i = 0; i < count; i++)
        {
            uint32_t off, len;
            if (pc_afs_entry(table.data(), (uint32_t)i, (uint64_t)afs, &off, &len) && len < 8u << 20)
                most = std::max(most, len);
        }
        struct Buffers { std::vector<uint8_t> packed, old, neu, out; };
        // a room's packed file from the disc; false: nothing to do
        auto read = [&](const std::string& rdt, const Edits& ed, const DoorEdits& de, Buffers& b) {
            std::string name = RoomFile(rdt);
            int idx = -1;
            for (int i = 0; i < count; i++)
                if (name == kRoomNames[i])
                    idx = i;
            uint32_t off = 0, len = 0;
            bool entry = idx >= 0 && pc_afs_entry(table.data(), (uint32_t)idx, (uint64_t)afs, &off, &len);
            if ((!entry || !len) && de.BeginOnly() && !ed.Slots && !(rdt == "1000" && !mod.Inventory.empty()))
                return false;   // (Begin's edits of a room the disc lacks: classic drops them; the made-up disc of biorand_golden)
            if (!entry)
                Misfit(rdt, "no such room file on the disc");
            b.packed.reserve(most);   // (once: later ones do nothing)
            b.old.reserve((size_t)most * 5 / 2);
            b.neu.reserve((size_t)most * 2);
            b.out.reserve(most + most / 8);
            b.packed.resize(len);
            if (!disc.At("RDX_LNK.AFS", off, b.packed.data(), len))
                throw DiscFailure("The disc image cannot be read (" + name + ").");
            return true;
        };
        // its new file in b.out; false: it does not change
        auto edit = [&](const std::string& rdt, const Edits& ed, DoorEdits& de, Buffers& b) {
            auto& [packed, old, neu, out] = b;
            std::string name = RoomFile(rdt);
            uint32_t len = (uint32_t)packed.size();
            int32_t n;
            old.resize(std::max<size_t>((size_t)len * 5u / 2u, 1u << 20));   // (a room expands to 2.1 times its file on average)
            while ((n = pc_prs_decode(packed.data(), len, old.data(), (uint32_t)old.size())) == PC_PRS_FULL && old.size() < PC_PRS_MAX)
                old.resize(old.size() * 2);
            if (n < 0x80)
                throw DiscFailure("The disc's " + name + " does not expand.");
            old.resize((size_t)n);
            neu = old;
            // in place first (every offset the disc's), the doors before the items: where both write a byte (A100's
            // script item, Begin's Sq. Valve Handle patch) the run's item wins (classic's Save writes its patches last)
            WriteDoorsInPlace(neu, rdt, de);
            Apply(neu, rdt, ed);
            InsertDoorBlocks(neu, rdt, de);
            std::string kit;
            if (rdt == "1000" && !mod.Inventory.empty())
                if (!(kit = InsertStartKit(neu, mod.Inventory)).empty())
                    Misfit(rdt, "the start inventory: " + kit);
            if (neu == old)
                return false;
            bool spliced = neu.size() == old.size();
            if (spliced ? !LzSplice(packed.data(), len, old.data(), neu.data(), neu.size(), out) : (LzCompress(neu.data(), neu.size(), out), false))
                throw DiscFailure("The disc's " + name + " does not expand as it should.");
            old.resize(neu.size() + 1);   // (what the game will read: checked once; old is no longer needed)
            if (pc_prs_decode(out.data(), (uint32_t)out.size(), old.data(), (uint32_t)old.size()) != (int32_t)neu.size() ||
                memcmp(old.data(), neu.data(), neu.size()))
                throw GenFailure("Internal error: " + name + " does not compress back to itself.");
            return true;
        };
        auto put = [&](const std::string& rdt, const Edits& ed, const DoorEdits& de, const Buffers& b) {
            std::string name = RoomFile(rdt);
            w.File(name, {(const char*)b.out.data(), b.out.size()});
            log.Linef("%s (%s): %d slot%s, %d record%s, %d shown, %d script operand%s, %d nop%s%s; doors: %d exit%s (%d trigger%s, "
                      "%d EtcAtariSet2, %d script exit%s), %d nop%s, %d patch%s, %u+%u+%u bytes of blocks; %u bytes (the disc's %u)",
                      name.c_str(), rdt.c_str(), ed.Slots, ed.Slots == 1 ? "" : "s", (int)ed.Records.size(), ed.Records.size() == 1 ? "" : "s",
                      (int)ed.Shown.size(), (int)ed.Ops.size(), ed.Ops.size() == 1 ? "" : "s", (int)ed.Nops.size(),
                      ed.Nops.size() == 1 ? "" : "s", rdt == "1000" && !mod.Inventory.empty() ? ", the start inventory" : "",
                      (int)(de.Exits.size() + de.Calls.size()), de.Exits.size() + de.Calls.size() == 1 ? "" : "s", de.Triggers,
                      de.Triggers == 1 ? "" : "s", de.Atari2, de.Ops, de.Ops == 1 ? "" : "s", (int)de.Nops.size(), de.Nops.size() == 1 ? "" : "s",
                      (int)de.Patches.size(), de.Patches.size() == 1 ? "" : "es", (unsigned)de.Init.size(), (unsigned)de.Early.size(),
                      (unsigned)de.Frame.size(), (unsigned)b.out.size(), (unsigned)b.packed.size());
            written++;
            bytes += b.out.size(), disc_bytes += b.packed.size();
        };

        // The rooms on a few threads: each takes the next room, reads it, makes its new file and waits for its turn to write
        // it, so the files, the log and the first error come in the rooms' order whatever the number of threads. The disc,
        // check, the log and the writer are used under the lock only. A thread keeps one set of buffers, made big enough for
        // the biggest room at once (allocators keep what growing ones give back: ~370 MB on Android, the tablet test); of
        // their ~40 MB up to 30 are ever written: 4 threads at most, for the 32-bit builds and phones.
        std::mutex lock;
        std::condition_variable turned;
        std::exception_ptr error;
        auto next = edits.begin();
        size_t taken = 0, turn = 0;
        auto work = [&] {
            Buffers b;
            std::unique_lock<std::mutex> hold(lock);
            while (next != edits.end() && !error)
            {
                const std::string& rdt = next->first;
                const Edits& ed = next->second;
                next++;
                const size_t mine = taken++;
                auto door = doors.find(rdt);
                DoorEdits none;
                DoorEdits& de = door != doors.end() ? door->second : none;
                bool changed = false;
                std::exception_ptr failed;
                try
                {
                    check();
                    changed = read(rdt, ed, de, b);
                    hold.unlock();
                    changed = changed && edit(rdt, ed, de, b);
                }
                catch (...)
                {
                    failed = std::current_exception();
                }
                if (!hold.owns_lock())
                    hold.lock();
                turned.wait(hold, [&] { return turn == mine; });
                try
                {
                    if (failed && !error)
                        std::rethrow_exception(failed);
                    if (changed && !error)
                        put(rdt, ed, de, b);
                }
                catch (...)
                {
                    error = std::current_exception();
                }
                turn++;
                turned.notify_all();
            }
        };
        if (threads <= 0)
            threads = std::clamp((int)std::thread::hardware_concurrency(), 1, 4);
        std::vector<std::thread> pool;
        try
        {
            pool.reserve((size_t)threads);
            while ((int)pool.size() < threads - 1)
                pool.emplace_back(work);
        }
        catch (const std::exception&)
        {
        }   // (no more threads: those there are do it)
        work();
        for (std::thread& t : pool)
            t.join();
        if (error)
            std::rethrow_exception(error);
        log.Linef("room files: %d changed, %llu KB (the disc's %llu KB)", written, (unsigned long long)(bytes >> 10),
                  (unsigned long long)(disc_bytes >> 10));
        return written;
    }
}
