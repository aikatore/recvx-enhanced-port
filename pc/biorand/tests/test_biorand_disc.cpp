// ctest biorand_disc (RECVX_ISO: the user's disc, read only; skipped without it): native BioRand's room pass on the disc.
//  - a run generated from the disc: every room file it wrote expands, its item and model tables parse (pc_room_items,
//    the reader "Show Randomized Item Models" uses) and differ from the disc's only where the run says;
//  - read back from the written files, every slot gives what run.json says: the record's type and wrk_no, the record
//    shown, the script operands, the nops; a kept slot and every record no slot names are untouched;
//  - room 0/0's entry script starts with the start inventory's block, the items of run.json in order, and the co-op
//    guest's scan (pc_startkit_scan) finds them;
//  - every written file's scripts parse to their ends (rdx.py disasm_block) and its blocks are multiples of 64 bytes;
//    Begin's always-on door helper edits (no door rando): the early blocks of 1020/1021/1030/1031/2021 at scd1's head,
//    Steve's handover in 1031 offering the run's item for slot g1000, 1010's case choice removed;
//  - the door writer (cvx/doors.cpp) on hand-made door decisions (core-independent): a plain trigger door, script
//    exits, a second trigger (altId), a condition, rooms of two and three files, the "as" exit of 20E0; every byte of
//    every file written is where the disc's was (behind the inserted blocks) and equals it, or is a planned edit with
//    its planned value, or a pointer moved with the blocks; the blocks are at the heads of scd0/scd1 and parse;
//  - the compression on all 205 room files: LzSplice of an unchanged room gives the disc's own bytes, LzCompress expands
//    back to the room (every room; LZ_ALL=0 in the environment: every 8th, for a quick run).
// Usage: test_biorand_disc WORK_DIR
#include "../capi.h"
#include "../core/brn_json.h"
#include "../core/items.h"
#include "../cvx/doors.h"
#include "../cvx/lz.h"
#include "../cvx/mod_writer.h"
#include "../cvx/rooms.h"
#include "../../src/host/fileio.h"
#include "../../src/import/chd.h"
#include "pc_parse.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace fs = std::filesystem;
static int fails;
#define CHECK(c, ...) ((c) ? (void)0 : (void)(fails++, printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c), printf(__VA_ARGS__), printf("\n")))

static const char kMap[] = {
#include "cvx_map.inc"
};
static const char* const kNames[] = {
#include "rdx_names.inc"
};

static int64_t Read(void* ctx, const char* name, int64_t off, void* buf, int64_t n) { return pc_disc_file((FILE*)ctx, name, off, buf, n); }

static std::string Slurp(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static std::vector<uint8_t> Expand(const uint8_t* s, size_t n)
{
    std::vector<uint8_t> d(n * 4 + (1 << 20));
    int32_t r;
    while ((r = pc_prs_decode(s, (uint32_t)n, d.data(), (uint32_t)d.size())) == PC_PRS_FULL)
        d.resize(d.size() * 2);
    d.resize(r < 0 ? 0 : (size_t)r);
    d.shrink_to_fit();   // (every written room stays loaded: 4x the packed size each would fill i686's address space)
    return d;
}

struct Room
{
    std::vector<uint8_t> packed, disc, d;   // the disc's packed and expanded file; d: the run's (or the disc's) expanded
    bool written = false;
};

static int Insn(const uint8_t* p) { return brn::InsnLen(p); }

static uint32_t Rd32(const std::vector<uint8_t>& d, size_t o) { return o + 4 <= d.size() ? pc_rd32(d.data() + o) : 0u; }

// "RM_0110.RDX" -> "10B0" (rooms.h RoomFile's inverse)
static std::string RdtOf(const std::string& file)
{
    char s[8];
    snprintf(s, sizeof(s), "%X%02X%c", file[3] - '0' + 1, atoi(file.substr(4, 2).c_str()), file[6]);
    return s;
}

// the script table: (the procedure's head in the file, its index), the first code ending the table (rdx.py script_header)
static std::vector<std::pair<uint32_t, int>> Procs(const std::vector<uint8_t>& d)
{
    uint32_t h = Rd32(d, 0x1C), first = Rd32(d, h);
    std::vector<std::pair<uint32_t, int>> s;
    for (uint32_t k = 0; k * 4 < first && h + 4 * k + 4 <= d.size(); k++)
        if (uint32_t v = Rd32(d, h + 4 * k))
            s.push_back({h + v, (int)k}), first = std::min(first, v);
    return s;
}

// the blocks inserted into a written file: (the disc file's offset the block went in front of, its size). The heads of
// procedures from the script tables (a table entry moves by what went in before its procedure, not by the block at its
// own head); a block at the end of a procedure (the door writer's overrides, in front of scd1's End) given: endAt, endN.
using Blocks = std::vector<std::pair<uint32_t, uint32_t>>;
static Blocks Inserts(const std::vector<uint8_t>& disc, const std::vector<uint8_t>& d, uint32_t endAt = 0, uint32_t endN = 0)
{
    Blocks b;
    std::vector<std::pair<uint32_t, int>> s = Procs(disc);
    std::sort(s.begin(), s.end());
    uint32_t h = Rd32(disc, 0x1C), sum = 0;
    for (size_t i = 0; i < s.size(); i++)
    {
        // what went in up to the next procedure (its table shift, else the file's growth): this one's head and end blocks
        uint32_t next = i + 1 < s.size() ? Rd32(d, h + 4 * (uint32_t)s[i + 1].second) - Rd32(disc, h + 4 * (uint32_t)s[i + 1].second)
                                         : (uint32_t)(d.size() - disc.size());
        bool end = endN && s[i].first <= endAt && (i + 1 == s.size() || endAt < s[i + 1].first);
        uint32_t head = next - sum - (end ? endN : 0);
        if (head)
            b.push_back({s[i].first, head});
        if (end)
            b.push_back({endAt, endN});
        sum = next;
    }
    return b;
}

// where the disc file's byte o lies in the written one: behind every block that went in at or in front of it
static uint32_t Moved(const Blocks& b, uint32_t o)
{
    uint32_t m = o;
    for (auto& [at, n] : b)
        if (at <= o)
            m += n;
    return m;
}
static uint32_t Moved(const std::vector<uint8_t>& disc, const std::vector<uint8_t>& d, uint32_t o) { return Moved(Inserts(disc, d), o); }

// the bytes inserted at the head of procedure k (0: scd0, 1: scd1)
static uint32_t Inserted(const Blocks& b, const std::vector<uint8_t>& disc, int k)
{
    uint32_t h = Rd32(disc, 0x1C), at = h + Rd32(disc, h + 4 * (uint32_t)k);
    for (auto& [o, n] : b)
        if (o == at)
            return n;
    return 0;
}
static uint32_t Inserted(const std::vector<uint8_t>& disc, const std::vector<uint8_t>& d, int k) { return Inserted(Inserts(disc, d), disc, k); }

// the script table's entries (rooms.cpp InsertBlock's count: up to the first code)
static uint32_t TableEntries(const std::vector<uint8_t>& d)
{
    uint32_t h = Rd32(d, 0x1C), first = Rd32(d, h), n = 0;
    for (uint32_t k = 0; k * 4 < first && h + 4 * k + 4 <= d.size(); k++, n++)
        if (Rd32(d, h + 4 * k) && Rd32(d, h + 4 * k) < first)
            first = Rd32(d, h + 4 * k);
    return n;
}

// every procedure parses to its End (EvtEnd: an event's) without running into the next one (rdx.py disasm_block); its
// instruction offsets into insns
static bool ScriptsParse(const std::vector<uint8_t>& d, std::vector<uint32_t>* insns = nullptr)
{
    std::vector<std::pair<uint32_t, int>> s = Procs(d);
    std::sort(s.begin(), s.end());
    for (size_t i = 0; i < s.size(); i++)
    {
        uint32_t o = s[i].first, next = i + 1 < s.size() ? s[i + 1].first : (uint32_t)d.size();
        std::vector<uint32_t> ends;
        for (;;)
        {
            while (!ends.empty() && ends.back() <= o)
                ends.pop_back();
            int len = o + 2 <= d.size() ? brn::InsnLen(&d[o]) : 0;
            if (len <= 0 || o + (uint32_t)len > next)
                return false;
            if (insns)
                insns->push_back(o);
            uint8_t op = d[o];
            if (op == 1)
                ends.push_back(o + d[o + 1] + 1);
            else if (op == 2)
            {
                if (!ends.empty())
                    ends.pop_back();
                ends.push_back(o + d[o + 1]);
            }
            else if (op == 3 && !ends.empty())
                ends.pop_back();
            o += (uint32_t)len;
            if (ends.empty() && (op == 0 || (op == 0xFF && s[i].second >= 2)))
                break;
        }
    }
    return true;
}

static int DoorIndex(const BjNode* map, const char* room, int id)
{
    int i = 0;
    for (const BjNode* x = bj_get(bj_get(bj_get(map, "rooms"), room), "doors")->kid; x; x = x->next, i++)
    {
        int v = -1;
        bj_fixed(bj_get(x, "id"), 1, &v);
        if (v == id)
            return i;
    }
    return -1;
}

int main(int argc, char** argv)
{
    const char* iso = getenv("RECVX_ISO");
    if (!iso || !fs::exists(fs::u8path(iso)))
    {
        printf("RECVX_ISO not set: skipped\n");
        return 77;
    }
    fs::path dir = argc > 1 ? fs::u8path(argv[1]) : fs::temp_directory_path() / "brn_disc_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    char err[256] = "";
    FILE* disc = pc_disc_open(iso, err, sizeof(err));
    if (!disc)
    {
        printf("FAIL %s: %s\n", iso, err);
        return 1;
    }
    BrnProgress p{};
    const uint32_t seed = 20261219;
    // (doors as the disc has them: this run checks the items and Begin's always-on edits; the door writer has its own case
    // below, on hand-made decisions)
    int r = brn_generate(seed, "{\"doors/random\":false}", Read, disc, dir.u8string().c_str(), &p, nullptr);
    CHECK(r == BRN_OK, "generate: %d %s", r, p.msg);
    fs::path run = fs::u8path(p.msg);
    std::string json = Slurp(run / "run.json");
    char e[160];
    BjNode *rj = bj_parse(json.data(), json.size(), e, sizeof(e)), *map = bj_parse(kMap, sizeof(kMap) - 1, e, sizeof(e));
    CHECK(rj && map, "run.json or the map do not parse");
    if (!rj || !map)
        return 1;
    const BjNode* dec = bj_get(rj, "decisions");
    brn::Catalogue cat = brn::ReadCatalogue(map);

    // the archive and the rooms the run's slots name
    int64_t afs = pc_disc_file(disc, "RDX_LNK.AFS", 0, nullptr, 0);
    std::vector<uint8_t> table(8 + 205 * 8);
    CHECK(pc_disc_file(disc, "RDX_LNK.AFS", 0, table.data(), (int64_t)table.size()) == (int64_t)table.size(), "the AFS table");
    std::map<std::string, Room> rooms;
    auto room = [&](const std::string& rdt) -> Room& {
        auto it = rooms.find(rdt);
        if (it != rooms.end())
            return it->second;
        Room& rm = rooms[rdt];
        std::string name = brn::RoomFile(rdt);
        int idx = -1;
        for (int i = 0; i < 205; i++)
            if (name == kNames[i])
                idx = i;
        uint32_t off = 0, len = 0;
        CHECK(idx >= 0 && pc_afs_entry(table.data(), (uint32_t)idx, (uint64_t)afs, &off, &len), "%s", name.c_str());
        rm.packed.resize(len);
        pc_disc_file(disc, "RDX_LNK.AFS", off, rm.packed.data(), len);
        rm.disc = Expand(rm.packed.data(), len);
        std::string w = Slurp(run / name);
        rm.written = !w.empty();
        rm.d = rm.written ? Expand((const uint8_t*)w.data(), w.size()) : rm.disc;
        CHECK(!rm.d.empty() && !rm.disc.empty(), "%s does not expand", name.c_str());
        return rm;
    };
    auto rd32 = Rd32;
    for (auto& f : fs::directory_iterator(run))   // every room file written (Begin's always-on edits write rooms no slot names)
        if (f.path().extension() == ".RDX")
            room(RdtOf(f.path().filename().u8string()));
    auto record = [&](const std::vector<uint8_t>& d, int rec) { return (size_t)rd32(d, rd32(d, 0x10) + 16) + (size_t)rec * 0x24; };

    // every slot: what run.json says, read back
    int checked = 0, kept = 0, ops = 0, nops = 0, amounts = 0;
    std::map<std::string, std::vector<int>> named;   // per room file the records slots name
    for (const BjNode* rm = bj_get(map, "rooms")->kid; rm; rm = rm->next)
        for (const BjNode* it = bj_get(rm, "items") ? bj_get(rm, "items")->kid : nullptr; it; it = it->next)
        {
            if (!brn::SlotInGame(it, false))
                continue;
            std::string key = brn::SlotKey(it);
            const BjNode* d = nullptr;
            for (const BjNode* x = dec->kid; x; x = x->next)   // (the slot's decision: its identity under its place)
                if (!strncmp(x->key, "items/", 6) && !strcmp(strrchr(x->key, '/') + 1, key[0] == 'f' ? key.c_str() + 1 : key.c_str()))
                    d = x;
            CHECK(d, "slot %s of %s: no decision", key.c_str(), rm->key);
            if (!d)
                continue;
            int item = 0, amount = 0, rec = -1, shown = -1;
            bj_fixed(bj_get(d, "item"), 1, &item);
            bj_fixed(bj_get(d, "amount"), 1, &amount);
            bj_fixed(bj_get(it, "record"), 1, &rec);
            bj_fixed(bj_get(it, "model"), 1, &shown);
            bool keep = bj_get(d, "keep") != nullptr;
            const BjNode* in = bj_get(it, "rdts") ? bj_get(it, "rdts") : bj_get(rm, "rdts");
            for (const BjNode* f = in->kid; f; f = f->next)
            {
                std::string rdt = bj_str(f);
                Room& R = room(rdt);
                if (rec >= 0)
                    named[rdt].push_back(rec);
                if (shown >= 0)
                    named[rdt].push_back(shown);
                if (keep)
                {
                    if (rec >= 0)
                        CHECK(!memcmp(&R.d[record(R.d, rec)], &R.disc[record(R.disc, rec)], 0x24), "%s %s: a kept slot's record changed",
                              rdt.c_str(), key.c_str());
                    kept++;
                    continue;
                }
                if (rec >= 0)
                {
                    size_t o = record(R.d, rec);
                    CHECK(pc_rd16(&R.d[o + 6]) == item && R.d[o + 10] == brn::PickupQuantity(cat, item, amount),
                          "%s %s record %d: type %d wrk_no %d, run.json %d x%d", rdt.c_str(), key.c_str(), rec, pc_rd16(&R.d[o + 6]), R.d[o + 10],
                          item, amount);
                }
                if (shown >= 0 && shown != rec)
                    CHECK(pc_rd16(&R.d[record(R.d, shown) + 6]) == item, "%s %s: record %d shown, not of the item", rdt.c_str(), key.c_str(), shown);
                for (const BjNode* o = bj_get(bj_get(it, "offsets"), rdt.c_str()) ? bj_get(bj_get(it, "offsets"), rdt.c_str())->kid : nullptr; o;
                     o = o->next, ops++)
                {
                    // (an operand behind a block inserted at a script's head moves with it: room 0/0's start inventory, the
                    // door writer's blocks)
                    const uint8_t* s = &R.d[Moved(R.disc, R.d, (uint32_t)strtoul(bj_str(o), nullptr, 16))];
                    int v = s[0] == 0x08 ? s[2] : s[0] == 0x06 ? s[3] : s[0] == 0x11 ? s[1] : s[0] == 0xC7 ? s[2] : s[0] == 0x7C ? s[4] : -1;
                    if ((s[0] == 0x08 && s[1] == 8) || s[0] == 0xC7)   // (its amount, in the byte the game skips: 0 = the game's)
                        CHECK(s[3] == brn::PickupQuantity(cat, item, amount), "%s %s: the script at %s gives %d of item %d, run.json %d", rdt.c_str(), key.c_str(),
                              bj_str(o), s[3], item, amount), amounts++;
                    CHECK(v == item, "%s %s: the script at %s gives %d, run.json %d", rdt.c_str(), key.c_str(), bj_str(o), v, item);
                }
                for (const BjNode* o = bj_get(bj_get(it, "nop"), rdt.c_str()) ? bj_get(bj_get(it, "nop"), rdt.c_str())->kid : nullptr; o;
                     o = o->next, nops++)
                    CHECK(R.d[Moved(R.disc, R.d, (uint32_t)strtoul(bj_str(o), nullptr, 16))] == 0xF4,"%s %s: %s not removed", rdt.c_str(), key.c_str(), bj_str(o));
                checked++;
            }
        }
    printf("slots: %d room-file bindings checked (%d script operands, %d with an amount, %d nops), %d kept\n", checked, ops, amounts, nops, kept);

    // the amount byte of a script-given item is free: 0 in every "sb_id = item" of the disc's rooms
    int gives = 0;
    for (const char* name : kNames)
    {
        std::vector<uint32_t> insns;
        const std::vector<uint8_t> d = room(RdtOf(name)).disc;
        ScriptsParse(d, &insns);
        for (uint32_t o : insns)
            if (d[o] == 0x08 && d[o + 1] == 8 && ++gives)
                CHECK(d[o + 3] == 0, "%s: the disc's script at 0x%X has %d in the amount byte", name, o, d[o + 3]);
    }
    CHECK(gives > 40, "%d script-given items on the disc", gives);

    // the written files: they expand, parse, and change no record no slot names
    int written = 0;
    for (auto& [rdt, R] : rooms)
    {
        if (!R.written)
            continue;
        written++;
        PcRoomItem a[64], b[64];
        int na = pc_room_items(R.disc.data(), (uint32_t)R.disc.size(), a, 64), nb = pc_room_items(R.d.data(), (uint32_t)R.d.size(), b, 64);
        CHECK(nb == na && nb >= 0, "%s: %d item records parse, the disc's %d", rdt.c_str(), nb, na);
        CHECK(ScriptsParse(R.d) && (R.d.size() - R.disc.size()) % 64 == 0, "%s: the scripts do not parse, or a block of %d bytes",
              rdt.c_str(), (int)(R.d.size() - R.disc.size()));
        size_t shift = R.d.size() - R.disc.size();
        for (int i = 0; i < na && i < nb; i++)
            CHECK(a[i].id == b[i].id && a[i].mlen == b[i].mlen && a[i].tlen == b[i].tlen && (b[i].moff == a[i].moff || b[i].moff == a[i].moff + shift),
                  "%s: record %d's model moved", rdt.c_str(), i);
        uint32_t nrec = rd32(R.d, rd32(R.d, 0x10) + 0x80 + 16);
        for (uint32_t k = 0; k < nrec; k++)
            if (std::find(named[rdt].begin(), named[rdt].end(), (int)k) == named[rdt].end())
                CHECK(!memcmp(&R.d[record(R.d, (int)k)], &R.disc[record(R.disc, (int)k)], 0x24), "%s: record %u changed, no slot names it", rdt.c_str(), k);
    }
    int files = 0;
    for (auto& f : fs::directory_iterator(run))
        files += f.path().extension() == ".RDX";
    CHECK(files == written, "%d room files written, %d of them checked", files, written);
    printf("room files: %d written, every one checked\n", written);

    // the start inventory
    {
        Room& R = room("1000");
        std::vector<std::pair<int, int>> want;
        for (const BjNode* x = bj_get(dec, "inventory/items")->kid; x; x = x->next)
        {
            int a = 0, b = 0;
            bj_fixed(bj_at(x, 0), 1, &a);
            bj_fixed(bj_at(x, 1), 1, &b);
            want.push_back({a, b});
        }
        uint32_t at[64];
        int n = pc_startkit_scan(R.d.data(), (uint32_t)R.d.size(), at, 64, Insn);
        CHECK(n == (int)want.size() * 2, "the co-op guest's scan finds %d actions, run.json has %d items", n, (int)want.size());
        for (int k = 0; k + 1 < n && k / 2 < (int)want.size(); k += 2)
        {
            const uint8_t *c7 = &R.d[at[k]], *c9 = &R.d[at[k + 1]];
            CHECK(c7[0] == 0xC7 && c7[1] == (k ? 0 : 145) && c7[2] == want[(size_t)k / 2].first && c9[0] == 0xC9 && c9[1] == c7[2] &&
                      pc_rd16(c9 + 2) == want[(size_t)k / 2].second,
                  "start inventory word %d", k / 2);
        }
        uint32_t hed03 = rd32(R.d, 0x1C);
        CHECK(R.d.size() % 64 == R.disc.size() % 64 && R.d[hed03 + rd32(R.d, hed03)] == 0x01, "the block at the entry script's head");
        printf("start inventory: %d items, %d bytes added to RM_0000\n", (int)want.size(), (int)(R.d.size() - R.disc.size()));
    }

    // Begin's always-on edits (classic's ReCvDoorHelper, without door rando): the first-visit cutscene rooms and the palace
    // hall get their early frame blocks at the head of scd1, 1031 offers Steve's item (the run's for slot g1000), 1010 and
    // 1050 always load 1021 and 1031
    {
        int steve = 9, amount = 0;   // (the map's vanilla type, classic's Handgun placeholder, when the run keeps the slot)
        for (const BjNode* x = dec->kid; x; x = x->next)
            if (!strncmp(x->key, "items/", 6) && !strcmp(strrchr(x->key, '/') + 1, "g1000") && !bj_get(x, "keep"))
                bj_fixed(bj_get(x, "item"), 1, &steve), bj_fixed(bj_get(x, "amount"), 1, &amount);
        amount = brn::PickupQuantity(cat, steve, amount);
        for (const char* rdt : {"1020", "1021", "1030", "1031", "2021"})
        {
            Room& R = room(rdt);
            uint32_t h = rd32(R.d, 0x1C), at = h + rd32(R.d, h + 4);
            CHECK(R.written && Inserted(R.disc, R.d, 1) > 0 && Inserted(R.disc, R.d, 0) == 0 && R.d[at] == 0x01, "%s: no block at scd1's head", rdt);
        }
        Room& S = room("1031");
        uint32_t h = rd32(S.d, 0x1C), at = h + rd32(S.d, h + 4), n = Inserted(S.disc, S.d, 1);
        const uint8_t cmp[4] = {0x06, 0x08, 0x00, (uint8_t)steve}, setb[4] = {0x08, 0x08, (uint8_t)steve, (uint8_t)amount};
        CHECK(std::search(&S.d[at], &S.d[at + n], cmp, cmp + 4) != &S.d[at + n] && std::search(&S.d[at], &S.d[at + n], setb, setb + 4) != &S.d[at + n],
              "1031: Steve's handover is not item %d x%d", steve, amount);
        Room& T = room("1010");
        CHECK(T.d[0x3EF2C] == 0xF4 && T.d[0x3EF50] == 0xF4, "1010: the case choice is not removed");
        printf("door helper: 1020, 1021, 1030, 1031, 2021 have their early blocks, Steve hands over item %d x%d\n", steve, amount);
    }

    // ---------------------------------------------------------------- the door writer, on hand-made door decisions
    {
        brn::ModBuilder mod;
        mod.DoorsRandom = true;
        struct W
        {
            const char* room;
            int id;
            const char* target;
            int entrance, door;   // (door: the target room's door whose entranceId it is)
        };
        const W ws[] = {
            {"1000", 0, "1050", 2, 2},   // a plain trigger door
            {"20E0", 0, "1031", 2, 2},   // a door with script exits (offsets), into a case-1 room
            {"A070", 0, "A0C0", 0, 0},   // a door with a second trigger (altId 1)
            {"1031", 2, "1010", 1, 0},   // a door with a condition (!1:106), in one of its room's two files
            {"1021", 0, "8031", 1, 4},   // a door of a room of two files: 1021 and 1020 (classic's End mirrors it)
            {"5010", 1, "4011", 1, 3},   // three files: a door trigger in 5010, a trigger made a door by script in 5011, offsets in 5012
            {"5050", 0, "2020", 1, 12},   // script exits; 20E0's submarine arrival takes its target ("as")
        };
        for (const W& x : ws)
        {
            int i = DoorIndex(map, x.room, x.id);
            CHECK(i >= 0, "no door %s:%d in the map", x.room, x.id);
            mod.DoorWrites.push_back({x.room, i, x.target, x.entrance});
        }
        std::sort(mod.DoorWrites.begin(), mod.DoorWrites.end(),
                  [](const auto& a, const auto& b) { return std::tie(a.Room, a.Index) < std::tie(b.Room, b.Index); });
        brn::GenLog log;
        brn::ModWriter w((dir / "doors").u8string(), 1);
        int nw = -1;
        try
        {
            w.Begin();
            nw = brn::WriteRooms(brn::Disc{Read, disc}, map, mod, log, w, [] {});
            w.Commit();
        }
        catch (const std::exception& ex)
        {
            CHECK(false, "the door writer: %s", ex.what());
        }
        fs::path out = fs::u8path(w.Folder());
        {   // the number of threads changes nothing: the same files and log lines on one; a cancel or an error comes out of it
            brn::GenLog log1;
            brn::ModWriter w1((dir / "doors").u8string(), 2);
            w1.Begin();
            int n1 = brn::WriteRooms(brn::Disc{Read, disc}, map, mod, log1, w1, [] {}, 1), same = 0;
            w1.Commit();
            for (auto& f : fs::directory_iterator(out))
                same += Slurp(f.path()) == Slurp(fs::u8path(w1.Folder()) / f.path().filename());
            CHECK(n1 == nw && same == nw && log1.Text() == log.Text(), "one thread: %d files, %d the same as with more, of %d", n1, same, nw);
            fs::remove_all(fs::u8path(w1.Folder()));
            for (int threads : {1, 4})
            {
                int calls = 0;
                bool stopped = false;
                w1.Begin();
                try
                {
                    brn::WriteRooms(brn::Disc{Read, disc}, map, mod, log1, w1, [&] { if (++calls == 5) throw std::runtime_error("stop"); }, threads);
                }
                catch (const std::runtime_error& ex)
                {
                    stopped = !strcmp(ex.what(), "stop");
                }
                w1.Abort();
                CHECK(stopped && calls >= 5 && calls < 5 + threads, "a stop at room 5 on %d threads: %s after %d rooms", threads, stopped ? "stopped" : "not stopped", calls);
            }
        }
        {   // its decisions as run.json has them (pc/tests/biorand_leaks.py reads the folder: BRN_DISC_KEEP=1 keeps it)
            std::ofstream rj(out / "run.json", std::ios::binary);
            rj << "{\"decisions\":{";
            for (const W& x : ws)
                rj << (&x == ws ? "" : ",") << "\"doors/" << x.room << ":" << x.id << "\":{\"target\":\"" << x.target << ":" << x.door << "\"}";
            rj << "}}\n";
        }
        std::map<std::string, brn::DoorEdits> plan = brn::PlanDoors(map, cat, mod);
        int files = 0, checkedBytes = 0, wanted = 0;
        for (auto& f : fs::directory_iterator(out))
            if (f.path().extension() == ".RDX")
                CHECK(plan.count(RdtOf(f.path().filename().u8string())), "%s written, no door edit names it", f.path().filename().u8string().c_str()), files++;
        CHECK(files == nw && nw == (int)plan.size(), "%d files written, WriteRooms says %d, %d planned", files, nw, (int)plan.size());
        std::map<std::string, std::vector<uint8_t>> got;
        std::map<std::string, Blocks> blocks;
        int ends = 0;
        for (auto& [rdt, e] : plan)
        {
            const std::vector<uint8_t>& disc0 = room(rdt).disc;
            std::string wf = Slurp(out / brn::RoomFile(rdt));
            std::vector<uint8_t> d = Expand((const uint8_t*)wf.data(), wf.size());
            CHECK(!d.empty(), "%s: not written or does not expand", rdt.c_str());
            if (d.empty())
                continue;
            got[rdt] = d;
            // the blocks (classic's AppendFrameOpcodes): scd1's head the early blocks, the overrides at scd1's end in front
            // of its End when the room has events (else behind the early blocks); scd0's head Begin's flags; each padded
            bool atEnd = TableEntries(disc0) > 2;
            std::vector<uint8_t> early = e.Early, frame = atEnd ? e.Frame : std::vector<uint8_t>(), init = e.Init;
            if (!atEnd)
                early.insert(early.end(), e.Frame.begin(), e.Frame.end());
            for (auto* b : {&early, &frame, &init})
            {
                size_t k = 0, len = b->size();
                while (k < len && brn::InsnLen(&(*b)[k]) > 0)
                    k += (size_t)brn::InsnLen(&(*b)[k]);
                CHECK(k == len, "%s: a block does not parse as instructions (%zu of %zu)", rdt.c_str(), k, len);
                if (!b->empty())
                    brn::PadBlock(*b);
            }
            uint32_t h = Rd32(d, 0x1C), endAt = 0;
            if (!frame.empty())   // (scd1's End: in front of the procedure that follows it)
            {
                uint32_t s1 = Rd32(disc0, h + 4), next = 0;
                for (auto& [at, k] : Procs(disc0))
                    if (at - h > s1 && (!next || at < next))
                        next = at;
                endAt = next - 2;
            }
            Blocks ins = Inserts(disc0, d, endAt, (uint32_t)frame.size());
            blocks[rdt] = ins;
            uint32_t endNew = endAt ? Moved(ins, endAt) : 0;   // (where the End is now; the block right in front of it)
            CHECK(Inserted(ins, disc0, 1) == early.size() && Inserted(ins, disc0, 0) == init.size() &&
                      d.size() == disc0.size() + early.size() + frame.size() + init.size(),
                  "%s: %u+%u bytes inserted at the heads, %zu+%zu planned (%zu at scd1's end)", rdt.c_str(), Inserted(ins, disc0, 0),
                  Inserted(ins, disc0, 1), init.size(), early.size(), frame.size());
            CHECK(early.empty() || !memcmp(&d[h + Rd32(d, h + 4)], early.data(), early.size()), "%s: scd1 does not start with its block", rdt.c_str());
            CHECK(frame.empty() || (!memcmp(&d[endNew - frame.size()], frame.data(), frame.size()) && !d[endNew] && !d[endNew + 1] &&
                                    disc0[endAt] == 0 && disc0[endAt + 1] == 0),
                  "%s: scd1 does not end with the overrides and its End", rdt.c_str());
            CHECK(init.empty() || !memcmp(&d[h + Rd32(d, h)], init.data(), init.size()), "%s: scd0 does not start with its block", rdt.c_str());
            ends += !frame.empty();
            CHECK(ScriptsParse(d), "%s: the scripts do not parse", rdt.c_str());
            PcRoomItem a[64], b[64];
            CHECK(pc_room_items(disc0.data(), (uint32_t)disc0.size(), a, 64) == pc_room_items(d.data(), (uint32_t)d.size(), b, 64),
                  "%s: the item records do not parse as the disc's", rdt.c_str());

            // what may change, from the disc file's offsets: the bytes each edit writes
            std::map<uint32_t, uint8_t> want;
            std::vector<uint32_t> insns;
            ScriptsParse(disc0, &insns);
            for (auto& [o, bytes] : e.Patches)
                for (size_t k = 0; k < bytes.size(); k++)
                    want[o + (uint32_t)k] = bytes[k];
            for (const auto* nops : {&e.Nops, &e.BeginNops})   // (Begin's skip what is no instruction: on this disc every one is)
                for (const std::string& n : *nops)
                    try
                    {
                        for (uint32_t o : brn::Insns(disc0, rdt, n))
                            for (int k = 0; k < brn::InsnLen(&disc0[o]); k++)
                                want[o + (uint32_t)k] = 0xF4;
                    }
                    catch (const std::exception& ex)
                    {
                        CHECK(false, "%s: the nop %s: %s", rdt.c_str(), n.c_str(), ex.what());
                    }
            uint32_t rom = Rd32(disc0, 0x10), etc = Rd32(disc0, rom + 28), netc = Rd32(disc0, rom + 0x80 + 28);
            for (const auto& x : e.Exits)
            {
                for (int id : {x.Id, x.AltId})
                {
                    if (id < 0 || id >= 255)
                        continue;
                    if (x.Offsets.empty() && (uint32_t)id < netc && disc0[etc + (uint32_t)id * 0x24 + 1] == 0)
                        for (int k = 0; k < 3; k++)
                            want[etc + (uint32_t)id * 0x24 + 0x20 + (uint32_t)k] = k == 0 ? x.Stage : k == 1 ? x.Room : x.Entrance;
                    for (uint32_t o : insns)
                        if (disc0[o] == 0x25 && disc0[o + 1] == id && disc0[o + 8] == 0)
                            want[o + 4] = x.Stage, want[o + 5] = x.Room, want[o + 6] = x.Entrance;
                }
                for (const std::string& s : x.Offsets)
                    for (uint32_t o : brn::Insns(disc0, rdt, s))
                    {
                        if (disc0[o] == 0x37 || disc0[o] == 0xB6)
                            want[o + 1] = x.Variant;
                        else
                            want[o + 4] = x.Stage, want[o + 5] = x.Room, want[o + 6] = x.Entrance, want[o + 7] = 0;
                    }
            }
            for (const auto& [o, x] : e.Calls)
                want[o + 4] = x.Stage, want[o + 5] = x.Room, want[o + 6] = x.Entrance;
            // every byte of the disc's file where it is now: the edits as planned, the pointers moved with the blocks,
            // everything else the disc's
            int bad = 0;
            for (uint32_t o = 0; o < disc0.size(); o++)
            {
                uint8_t nb = d[Moved(ins, o)];
                auto wv = want.find(o);
                if (wv != want.end())
                {
                    if (nb != wv->second && bad++ < 5)
                        printf("FAIL %s: 0x%X is %02X, not the edit's %02X\n", rdt.c_str(), o, nb, wv->second);
                    continue;
                }
                if (nb == disc0[o])
                    continue;
                uint32_t wd = o & ~3u, ov = Rd32(disc0, wd), nv = Rd32(d, Moved(ins, wd));
                bool pointer = nv == Moved(ins, ov) || (ov < disc0.size() - h && (nv == Moved(ins, h + ov) - h || nv == Moved(ins, h + ov - 1) + 1 - h));   // (a script table entry: not past its own head's block)
                if (!pointer && bad++ < 5)
                    printf("FAIL %s: 0x%X is %02X, the disc's %02X, and no edit writes it\n", rdt.c_str(), o, nb, disc0[o]);
            }
            CHECK(!bad, "%s: %d bytes differ from the plan", rdt.c_str(), bad);
            checkedBytes += (int)disc0.size(), wanted += (int)want.size();
        }

        // what the doors must have, independent of the plan
        auto trig = [&](const char* rdt, int id) -> const uint8_t* {
            const std::vector<uint8_t>& d = got[rdt];
            uint32_t rom = Rd32(d, 0x10);
            return d.empty() ? nullptr : &d[Rd32(d, rom + 28) + (uint32_t)id * 0x24];
        };
        auto at = [&](const char* rdt, uint32_t o) -> const uint8_t* { return got[rdt].empty() ? nullptr : &got[rdt][Moved(blocks[rdt], o)]; };
        const uint8_t* t = trig("1000", 0);
        CHECK(t && t[0x20] == 0 && t[0x21] == 5 && t[0x22] == 2, "1000 trigger 0 does not lead to 1050 pos 2");
        for (int id : {0, 1})
            CHECK((t = trig("A070", id)) && (t[1] != 0 || (t[0x20] == 9 && t[0x21] == 0x0C && t[0x22] == 0)), "A070 trigger %d does not lead to A0C0", id);
        CHECK(plan["A070"].Frame.size() == 2 * 32, "A070: not two overrides (its trigger and its altId)");
        const std::vector<uint8_t>& f31 = plan["1031"].Frame;
        CHECK(f31.size() >= 40 && f31[0] == 0x01 && f31[1] == 40 && !memcmp(&f31[2], "\x04\x01\x6A\x00\x00\x00", 6) && f31[8] == 0x01 && f31[9] == 0x1E &&
                  f31[38] == 0x03,
              "1031: the override of door 2 is not under ev_flg 106 (!1:106)");
        CHECK(plan["1031"].Exits.size() == 1 && plan["1030"].Exits.empty(), "1031's door 2 is in 1031 only");
        CHECK((t = trig("1021", 0)) && t[0x20] == 7 && t[0x21] == 3 && t[0x22] == 1, "1021 trigger 0 does not lead to 8031");
        CHECK((t = trig("1020", 0)) && (t[1] != 0 || (t[0x20] == 7 && t[0x21] == 3 && t[0x22] == 1)), "1020 trigger 0 does not lead to 8031");
        CHECK(!plan["1020"].Frame.empty() && plan["1020"].Exits.size() == 1, "1020 does not get 1021's door");
        // 5010's door 1: a door trigger in 5010; in 5011 an examine trigger a script makes a door (its record stays, the
        // override and the EtcAtariSet2s take the target); in 5012 its script exits
        CHECK((t = trig("5010", 1)) && t[1] == 0 && t[0x20] == 3 && t[0x21] == 1 && t[0x22] == 1, "5010 trigger 1 does not lead to 4011");
        const std::vector<uint8_t>& d11 = room("5011").disc;
        CHECK((t = trig("5011", 1)) && t[1] != 0 && !memcmp(t, &d11[Rd32(d11, Rd32(d11, 0x10) + 28) + 0x24], 0x24), "5011 trigger 1 (no door on the disc) changed");
        CHECK(!plan["5011"].Frame.empty() && plan["5012"].Frame.empty() && plan["5012"].Exits.size() == 1 && plan["5012"].Exits[0].Offsets.size() == 4,
              "5010's door 1: the override in 5011, the script exits in 5012");
        const uint8_t* c = at("5012", 0x16ABA6);
        CHECK(c && ((c[0] == 0x33 && c[4] == 3 && c[5] == 1 && c[6] == 1 && c[7] == 0) || ((c[0] == 0x37 || c[0] == 0xB6) && c[1] == 1)),
              "5012: door 1's script exit at 0x16ABA6");
        c = at("20E0", 0x52D00);
        CHECK(c && c[0] == 0x33 && c[4] == 1 && c[5] == 2 && c[6] == 1 && c[7] == 0x10, "20E0's submarine arrival does not take 5050:0's target");
        CHECK((c = at("20E0", 0x5276E)) && ((c[0] == 0x33 && c[4] == 0 && c[5] == 3 && c[6] == 2) || ((c[0] == 0x37 || c[0] == 0xB6) && c[1] == 1)),
              "20E0's door 0: its script exit at 0x5276E");
        CHECK((c = at("1010", 0x3EF2A)) && c[0] == 0xF4, "1010: the room's door rando nop");
        CHECK(plan["20E0"].Init.size() == 6 && plan["4080"].Init.size() == 6 && plan["6000"].Init.size() == 12 && plan["8080"].Init.size() == 12,
              "Begin's flags (door rando)");
        CHECK(plan["A1C0"].Patches.size() == 1 && plan["3060"].Patches.empty(), "Begin's door rando patches");
        printf("door writer: %d room files (%d with the overrides at scd1's end), %d bytes compared, %d edited as planned; 1000, 20E0, A070 (altId), 1031 (condition), "
               "1021/1020, 5010/5011/5012, 5050 and 20E0's arrival\n",
               files, ends, checkedBytes, wanted);
    }

    // the compression on every room file of the disc
    const char* all = getenv("LZ_ALL");
    int step = all && !strcmp(all, "0") ? 8 : 1, nlz = 0;
    uint64_t in = 0, out = 0;
    for (int i = 0; i < 205; i++)
    {
        uint32_t off, len;
        pc_afs_entry(table.data(), (uint32_t)i, (uint64_t)afs, &off, &len);
        std::vector<uint8_t> packed(len), sp;
        pc_disc_file(disc, "RDX_LNK.AFS", off, packed.data(), len);
        std::vector<uint8_t> d = Expand(packed.data(), len);
        CHECK(!d.empty() && brn::LzSplice(packed.data(), len, d.data(), d.data(), d.size(), sp) && sp.size() <= len &&
                  !memcmp(sp.data(), packed.data(), sp.size()),
              "%s: the splice of the unchanged room is not the disc's stream", kNames[i]);
        if (i % step)
            continue;
        std::vector<uint8_t> c;
        brn::LzCompress(d.data(), d.size(), c);
        CHECK(Expand(c.data(), c.size()) == d, "%s: LzCompress does not expand back", kNames[i]);
        nlz++, in += len, out += c.size();
    }
    printf("lz: 205 rooms spliced back to the disc's bytes; %d compressed and expanded back, %.1f%% of the disc's size\n", nlz,
           in ? 100.0 * (double)out / (double)in : 0.0);

    bj_free(rj);
    bj_free(map);
    pc_disc_close(disc);
    if (!getenv("BRN_DISC_KEEP"))
        fs::remove_all(dir, ec);
    printf("%s (%d failed)\n", fails ? "FAIL" : "ok", fails);
    return fails ? 1 : 0;
}
