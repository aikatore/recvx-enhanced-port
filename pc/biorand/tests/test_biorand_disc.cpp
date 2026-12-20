// ctest biorand_disc (RECVX_ISO: the user's disc, read only; skipped without it): native BioRand's room pass on the disc.
//  - a run generated from the disc: every room file it wrote expands, its item and model tables parse (pc_room_items,
//    the reader "Show Randomized Item Models" uses) and differ from the disc's only where the run says;
//  - read back from the written files, every slot gives what run.json says: the record's type and wrk_no, the record
//    shown, the script operands, the nops; a kept slot and every record no slot names are untouched;
//  - room 0/0's entry script starts with the start inventory's block, the items of run.json in order, and the co-op
//    guest's scan (pc_startkit_scan) finds them;
//  - the compression on all 205 room files: LzSplice of an unchanged room gives the disc's own bytes, LzCompress expands
//    back to the room (every room; LZ_ALL=0 in the environment: every 8th, for a quick run).
// Usage: test_biorand_disc WORK_DIR
#include "../capi.h"
#include "../core/brn_json.h"
#include "../core/items.h"
#include "../cvx/lz.h"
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
    return d;
}

struct Room
{
    std::vector<uint8_t> packed, disc, d;   // the disc's packed and expanded file; d: the run's (or the disc's) expanded
    bool written = false;
};

static int Insn(const uint8_t* p) { return brn::InsnLen(p); }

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
    int r = brn_generate(seed, "{}", Read, disc, dir.u8string().c_str(), &p, nullptr);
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
    auto rd32 = [](const std::vector<uint8_t>& d, size_t o) { return o + 4 <= d.size() ? pc_rd32(d.data() + o) : 0u; };
    auto record = [&](const std::vector<uint8_t>& d, int rec) { return (size_t)rd32(d, rd32(d, 0x10) + 16) + (size_t)rec * 0x24; };

    // every slot: what run.json says, read back
    int checked = 0, kept = 0, ops = 0, nops = 0;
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
                    // (room 0/0: an operand behind the start inventory's block, inserted at the entry script's head, moved with
                    // it; a key slot there, the Lockpick's, is randomized since M6)
                    size_t at = strtoul(bj_str(o), nullptr, 16), x = rd32(R.disc, 0x1C) + rd32(R.disc, rd32(R.disc, 0x1C));
                    if (R.d.size() != R.disc.size() && at >= x)
                        at += R.d.size() - R.disc.size();
                    const uint8_t* s = &R.d[at];
                    int v = s[0] == 0x08 ? s[2] : s[0] == 0x06 ? s[3] : s[0] == 0x11 ? s[1] : s[0] == 0xC7 ? s[2] : s[0] == 0x7C ? s[4] : -1;
                    CHECK(v == item, "%s %s: the script at %s gives %d, run.json %d", rdt.c_str(), key.c_str(), bj_str(o), v, item);
                }
                for (const BjNode* o = bj_get(bj_get(it, "nop"), rdt.c_str()) ? bj_get(bj_get(it, "nop"), rdt.c_str())->kid : nullptr; o;
                     o = o->next, nops++)
                    CHECK(R.d[strtoul(bj_str(o), nullptr, 16)] == 0xF4, "%s %s: %s not removed", rdt.c_str(), key.c_str(), bj_str(o));
                checked++;
            }
        }
    printf("slots: %d room-file bindings checked (%d script operands, %d nops), %d kept\n", checked, ops, nops, kept);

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
        std::vector<uint8_t> c = brn::LzCompress(d.data(), d.size());
        CHECK(Expand(c.data(), c.size()) == d, "%s: LzCompress does not expand back", kNames[i]);
        nlz++, in += len, out += c.size();
    }
    printf("lz: 205 rooms spliced back to the disc's bytes; %d compressed and expanded back, %.1f%% of the disc's size\n", nlz,
           in ? 100.0 * (double)out / (double)in : 0.0);

    bj_free(rj);
    bj_free(map);
    pc_disc_close(disc);
    fs::remove_all(dir, ec);
    printf("%s (%d failed)\n", fails ? "FAIL" : "ok", fails);
    return fails ? 1 : 0;
}
