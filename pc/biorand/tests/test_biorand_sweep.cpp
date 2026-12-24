// ctest biorand_sweep: the item stages' proportionality and independence (REQUIREMENTS.md §10, plan §3.4 and §6 M5).
// Each option of the inventory and item pages moved one step (up, or down at its top) on SEEDS seeds against the
// defaults, the decisions compared:
//  - independence: doors, locks, keys and the seeds never move; an item option moves no inventory decision;
//  - proportionality, reported: what one step of every option moves. Which slots an item gets is stable (a key per slot
//    and kind, not a shared draw sequence, which moved 246 of 256): the guard is at most 10% of the randomized slots for
//    a step of one rate. A stack size step changes no slot's item, only amounts of that kind; every other option is
//    reported (a weapon on or off, the start inventory: allowed knock-on effects);
//  - rates: a kind's rate raised in steps never gets it fewer slots, in no run (tolerance: none; until 0.8.0 the counts
//    were staging's, where the last item paid for the others' rounding up: a Green Herb rate of 0.6 gave 1.4%, 0.5 gave
//    5.0%), rate 0 none at all; equal rates give equal shares, so every weapon carried or found has its ammo: at least
//    half a kind's even share in every run, also for a weapon only the start inventory gives.
// The lock options (M7) are swept at the end, with the lock randomizer on, then the door options (M8: door rando is on
// by default): one step of doors/rooms each way and one segment less move no inventory decision and no seed; the doors,
// locks, keys and items they move are reported (the door stage grows each segment step by step: its knock-on effects
// stay inside it and the stages after it, REQUIREMENTS §10's exception).
// The options the game itself plays (M9: enemies, cast, voices, looks) move no decision of the run: they only reach
// mod.ini. A look on Random is written down as a decision of its own (looks/<role>, cast/monsters); only those records may come.
// Usage: test_biorand_sweep [SEEDS] (default 40; the proof used 200)
#include "../capi.h"
#include "../core/brn_config.h"
#include "../core/items.h"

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
static const char kMap[] = {
#include "cvx_map.inc"
};

static int fails;

static std::string Decisions(uint32_t seed, const std::string& cfg)
{
    std::vector<char> out(1 << 17);
    int n = brn_decisions(seed, cfg.c_str(), out.data(), (int)out.size());
    return n < 0 ? std::string() : std::string(out.data(), (size_t)n);
}

// run.json's decisions: name -> its value's text
static std::map<std::string, std::string> Split(const std::string& j)
{
    std::map<std::string, std::string> m;
    size_t p = j.find("\"decisions\":{");
    if (p == std::string::npos)
        return m;
    p += 13;
    while (p < j.size() && j[p] == '"')
    {
        size_t k = j.find('"', p + 1);
        std::string name = j.substr(p + 1, k - p - 1);
        size_t v = k + 2, q = v;
        int depth = 0;
        bool str = false;
        for (; q < j.size(); q++)
        {
            char c = j[q];
            if (str)
            {
                if (c == '\\')
                    q++;
                else if (c == '"')
                    str = false;
                continue;
            }
            if (c == '"')
                str = true;
            else if (c == '{' || c == '[')
                depth++;
            else if (c == '}' || c == ']')
            {
                if (!depth)
                    break;
                depth--;
            }
            else if (c == ',' && !depth)
                break;
        }
        m[name] = j.substr(v, q - v);
        p = q + 1;
    }
    return m;
}

static std::map<std::string, std::string> NoLooks(std::map<std::string, std::string> m)   // without the looks' own records
{
    for (auto it = m.begin(); it != m.end();)
        it = !it->first.compare(0, 6, "looks/") || it->first == "cast/monsters" ? m.erase(it) : std::next(it);
    return m;
}

static std::string ItemOf(const std::string& v)   // a slot's item ("" for anything else)
{
    size_t p = v.find("\"item\":");
    return p == std::string::npos ? "" : v.substr(p + 7, v.find_first_of(",}", p) - p - 7);
}

int main(int argc, char** argv)
{
    int seeds = argc > 1 ? atoi(argv[1]) : 40;
    BrnDef def;
    char err[160];
    if (brn_def_load(&def, kDefinition, sizeof(kDefinition) - 1, err, sizeof(err)))
    {
        printf("FAIL the definition: %s\n", err);
        return 1;
    }
    BjNode* map = bj_parse(kMap, sizeof(kMap) - 1, err, sizeof(err));
    const brn::Catalogue cat = brn::ReadCatalogue(map);
    bj_free(map);
    std::vector<int> v0(BRN_ITEMS);
    brn_cfg_defaults(&def, v0.data());
    std::vector<char> buf(BRN_CFG_MAX);
    brn_cfg_write(&def, v0.data(), buf.data(), buf.size());
    std::string base_cfg = buf.data();
    std::vector<std::map<std::string, std::string>> base;
    for (int s = 1; s <= seeds; s++)
        base.push_back(Split(Decisions((uint32_t)s, base_cfg)));

    printf("%-48s %6s %6s %6s %6s  (slots changed per run of ~%d randomized; items changed only by amount)\n", "option one step", "mean", "median",
           "max", "amount", (int)std::count_if(base[0].begin(), base[0].end(), [](const auto& d) {
               return !d.first.compare(0, 6, "items/") && d.second.find("keep") == std::string::npos && d.second[0] == '{';
           }));
    for (int i = 0; i < def.n; i++)
    {
        const BrnItem& it = def.item[i];
        if (strncmp(it.id, "items/", 6) && strncmp(it.id, "inventory/", 10))
            continue;
        std::vector<int> v = v0;
        v[i] = v[i] + 1 < it.count ? v[i] + 1 : v[i] - 1;
        brn_cfg_write(&def, v.data(), buf.data(), buf.size());
        std::vector<int> moved;
        int amounts = 0, randomized = 0;
        bool item_opt = !strncmp(it.id, "items/", 6);
        for (int s = 1; s <= seeds; s++)
        {
            auto now = Split(Decisions((uint32_t)s, buf.data()));
            const auto& was = base[(size_t)s - 1];
            int n = 0;
            for (const auto& [name, val] : now)
            {
                auto w = was.find(name);
                bool same = w != was.end() && w->second == val;
                // (items/random switches the key stage too, as staging; the key route depends on no other option of these
                // pages: a slot holding a key keeps it)
                bool stage = !strcmp(it.id, "items/random");
                auto isKey = [&](const std::string& v) {
                    auto d = cat.find(atoi(ItemOf(v).c_str()));
                    return !ItemOf(v).empty() && d != cat.end() && !d->second.Kind.compare(0, 4, "key/");
                };
                // (door rando's layouts move only when the key stage fails every attempt of one, as items/random can make it)
                bool independent = !name.compare(0, 6, "seeds/") || (!name.compare(0, 5, "doors") && !stage) || name == "locks" || (name == "keys" && !stage) ||
                                   (item_opt && !name.compare(0, 10, "inventory/")) ||
                                   (!stage && !name.compare(0, 6, "items/") && w != was.end() && (isKey(w->second) || isKey(val)));
                if (independent && !same)
                {
                    printf("FAIL %s: seed %d: %s moved (%s -> %s)\n", it.id, s, name.c_str(), w == was.end() ? "-" : w->second.c_str(), val.c_str());
                    fails++;
                }
                if (name.compare(0, 6, "items/") || same || w == was.end())
                    continue;
                if (ItemOf(val) == ItemOf(w->second))
                    amounts++;
                else
                    n++;
            }
            randomized = (int)std::count_if(now.begin(), now.end(), [](const auto& d) {
                return !d.first.compare(0, 6, "items/") && d.second.find("keep") == std::string::npos && d.second[0] == '{';
            });
            moved.push_back(n);
        }
        std::sort(moved.begin(), moved.end());
        long long sum = 0;
        for (int n : moved)
            sum += n;
        int median = moved[moved.size() / 2], max = moved.back();
        bool ratio = !strncmp(it.id, "items/distribution/", 19), stack = !strncmp(it.id, "items/stack/", 12);
        const char* verdict = "";
        if (ratio && randomized && max * 100 > 10 * randomized)
            verdict = "  FAIL: over 10% of the slots", fails++;
        if (stack && max)
            verdict = "  FAIL: a stack size moved an item", fails++;
        printf("%-48s %6.1f %6d %6d %6d%s\n", it.id, (double)sum / (double)moved.size(), median, max, amounts, verdict);
    }

    // the rates: slots per kind the distribution filled
    {
        const std::string rate = "items/distribution/";
        const int few = std::max(10, seeds / 4);   // (108 configurations)
        auto kindOf = [&](const std::string& v) { return ItemOf(v).empty() ? std::string() : cat.at(atoi(ItemOf(v).c_str())).Kind; };
        auto counts = [&](const std::map<std::string, std::string>& run) {
            std::map<std::string, int> n;
            for (const auto& [name, val] : run)
                if (!name.compare(0, 6, "items/") && val.find("keep") == std::string::npos && brn_def_find(&def, (rate + kindOf(val)).c_str()) >= 0)
                    n[kindOf(val)]++;
            return n;
        };
        printf("%-48s  slots per run at rate 0, 0.25, 0.5, 0.6, 0.75, 1\n", "one rate, the others 0.5");
        for (int i = 0; i < def.n; i++)
        {
            if (strncmp(def.item[i].id, rate.c_str(), rate.size()))
                continue;
            std::vector<int> v = v0, was((size_t)few, 0);
            printf("%-48s", def.item[i].id);
            for (int step : {0, 5, 10, 12, 15, 20})
            {
                int sum = 0, fewer = 0;
                v[(size_t)i] = step;
                brn_cfg_write(&def, v.data(), buf.data(), buf.size());
                for (int s = 1; s <= few; s++)
                {
                    int n = counts(Split(Decisions((uint32_t)s, buf.data())))[def.item[i].id + rate.size()];
                    fewer += n < was[(size_t)s - 1] || (!step && n) || (step && !n);
                    sum += was[(size_t)s - 1] = n;
                }
                printf(" %5.1f", (double)sum / few);
                if (fewer)
                    printf(" FAIL: wrong in %d runs", fewer), fails++;
            }
            printf("\n");
        }
        for (int own = 0; own < 2; own++)   // the ammo of every weapon there is; then of one that is only carried
        {
            std::vector<int> v = v0;
            for (int i = 0; own && i < def.n; i++)
                if (!strncmp(def.item[i].id, "items/weapon/enabled/", 21))
                    v[(size_t)i] = 0;
                else if (!strncmp(def.item[i].id, "inventory/weapons/pool/", 23))
                    v[(size_t)i] = !strcmp(def.item[i].id + 23, "assaultrifle");
                else if (!strcmp(def.item[i].id, "inventory/weapons/count"))
                    v[(size_t)i] = 2;   // (one)
            brn_cfg_write(&def, v.data(), buf.data(), buf.size());
            int bad = 0, checked = 0;
            for (int s = 1; s <= seeds; s++)
            {
                auto run = Split(Decisions((uint32_t)s, buf.data()));
                auto n = counts(run);
                std::set<std::string> want;
                int all = 0;
                for (const auto& [kind, k] : n)
                    all += k;
                for (const auto& [id, d] : cat)
                {
                    bool there = own ? d.Kind == "weapon/assaultrifle" : false;
                    for (const auto& [name, val] : run)
                        there |= !d.Kind.compare(0, 7, "weapon/") && !name.compare(0, 6, "items/") && val.find("keep") == std::string::npos && ItemOf(val) == std::to_string(id);
                    for (int a : d.Ammo)
                        if (there && brn_def_find(&def, (rate + cat.at(a).Kind).c_str()) >= 0)
                            want.insert(cat.at(a).Kind);
                }
                for (const std::string& kind : want)
                    checked++, bad += n[kind] * 2 * (int)n.size() < all;
            }
            printf("%-48s %d of %d too rare%s\n", own ? "ammo of a weapon only carried" : "ammo of the weapons found", bad, checked, bad || checked < seeds ? "  FAIL" : "");
            fails += bad || checked < seeds;
        }
    }

    // the game's own options (M9): every decision stays, but for the looks' own records
    for (int i = 0; i < def.n; i++)
    {
        const BrnItem& it = def.item[i];
        if (strncmp(it.id, "enemies/", 8) && strncmp(it.id, "cast/", 5) && strncmp(it.id, "voices/", 7) && strncmp(it.id, "looks/", 6))
            continue;
        std::vector<int> v = v0;
        if (it.type == BRN_MODEL)   // (its values are texts: Random, for a list another one with every look on Random)
        {
            bool pool = strlen(it.id) > 5 && !strcmp(it.id + strlen(it.id) - 5, "/pool");
            for (int k = 0; pool && k < def.n; k++)
                if (def.item[k].type == BRN_MODEL && k != i && !strstr(def.item[k].id, "/pool"))
                    v[k] = brn_cfg_model(&def.item[k], "random");
            v[i] = brn_cfg_model(&it, pool ? "cvx/steve cvx/claire" : "random");
        }
        else
            v[i] = v[i] + 1 < it.count ? v[i] + 1 : v[i] - 1;
        brn_cfg_write(&def, v.data(), buf.data(), buf.size());
        if (base_cfg == buf.data())
            printf("%-48s FAIL: nothing was changed\n", it.id), fails++;
        int n = 0;
        for (int s = 1; s <= seeds; s++)
            n += NoLooks(Split(Decisions((uint32_t)s, buf.data()))) != NoLooks(base[(size_t)s - 1]) || NoLooks(base[(size_t)s - 1]).empty();
        fails += n;
        printf("%-48s %6d of %d runs moved%s\n", it.id, n, seeds, n ? "  FAIL" : "");
    }

    // the lock stage (M7): with the lock randomizer on, its ratio one step each way. No
    // inventory decision, door or seed moves; an item decision moves only through the keys (plan §6 M7): a run whose
    // key slots stayed keeps every other slot too. Reported: locks, key slots and other slots changed per run.
    {
        auto set = [&](std::vector<int>& v, const char* id, int d) {
            int i = brn_def_find(&def, id);
            v[(size_t)i] = std::max(0, std::min(def.item[i].count - 1, v[(size_t)i] + d));
        };
        std::vector<int> lv = v0;
        set(lv, "locks/random", 1);
        set(lv, "doors/random", -1);   // (M7's measure, without door rando: with it a lock layout no key route fits moves the doors too)
        brn_cfg_write(&def, lv.data(), buf.data(), buf.size());
        std::vector<std::map<std::string, std::string>> lbase;
        for (int s = 1; s <= seeds; s++)
            lbase.push_back(Split(Decisions((uint32_t)s, buf.data())));
        printf("%-48s %6s %6s %6s  (per run, mean / max)\n", "lock option one step", "locks", "keys", "others");
        for (int c = 0; c < 2; c++)
        {
            std::vector<int> v = lv;
            const char* what = c == 0 ? "locks/ratio +0.05" : "locks/ratio -0.05";
            set(v, "locks/ratio", c ? -1 : 1);
            brn_cfg_write(&def, v.data(), buf.data(), buf.size());
            long long sl = 0, sk = 0, so = 0;
            int ml = 0, mk = 0, mo = 0;
            for (int s = 1; s <= seeds; s++)
            {
                auto now = Split(Decisions((uint32_t)s, buf.data()));
                const auto& was = lbase[(size_t)s - 1];
                if (now.empty() || was.empty())
                {
                    printf("FAIL %s: seed %d did not generate\n", what, s);
                    fails++;
                    continue;
                }
                auto isKey = [&](const std::string& v) {
                    auto d = cat.find(atoi(ItemOf(v).c_str()));
                    return !ItemOf(v).empty() && d != cat.end() && !d->second.Kind.compare(0, 4, "key/");
                };
                int nl = 0, nk = 0, no = 0;
                std::set<std::string> names;
                for (const auto& d : now)
                    names.insert(d.first);
                for (const auto& d : was)
                    names.insert(d.first);
                for (const std::string& name : names)
                {
                    auto w = was.find(name);
                    auto n = now.find(name);
                    if (w != was.end() && n != now.end() && w->second == n->second)
                        continue;
                    if (!name.compare(0, 5, "locks"))
                        nl++;
                    else if (!name.compare(0, 6, "items/") && w != was.end() && n != now.end())
                        (isKey(w->second) || isKey(n->second) ? nk : no)++;
                    else
                    {
                        printf("FAIL %s: seed %d: %s moved\n", what, s, name.c_str());
                        fails++;
                    }
                }
                if (no && !nk)
                {
                    printf("FAIL %s: seed %d: %d item slots moved with every key slot kept\n", what, s, no);
                    fails++;
                }
                sl += nl, sk += nk, so += no;
                ml = std::max(ml, nl), mk = std::max(mk, nk), mo = std::max(mo, no);
            }
            printf("%-48s %3lld/%-3d %3lld/%-3d %3lld/%-3d\n", what, sl / seeds, ml, sk / seeds, mk, so / seeds, mo);
        }
    }
    // the door stage (M8): door rando on (the default)
    {
        auto set = [&](std::vector<int>& v, const char* id, int d) {
            int i = brn_def_find(&def, id);
            v[(size_t)i] = std::max(0, std::min(def.item[i].count - 1, v[(size_t)i] + d));
        };
        printf("%-48s %6s %6s %6s %6s  (per run, mean / max)\n", "door option one step", "doors", "locks", "keys", "others");
        for (int c = 0; c < 3; c++)
        {
            std::vector<int> v = v0;
            const char* what = c == 0 ? "doors/rooms +0.05" : c == 1 ? "doors/rooms -0.05" : "doors/segments -1";
            set(v, c < 2 ? "doors/rooms" : "doors/segments", c == 0 ? 1 : -1);
            brn_cfg_write(&def, v.data(), buf.data(), buf.size());
            long long sd = 0, sl = 0, sk = 0, so = 0;
            int md = 0, ml = 0, mk = 0, mo = 0;
            for (int s = 1; s <= seeds; s++)
            {
                auto now = Split(Decisions((uint32_t)s, buf.data()));
                const auto& was = base[(size_t)s - 1];
                if (now.empty() || was.empty())
                {
                    printf("FAIL %s: seed %d did not generate\n", what, s);
                    fails++;
                    continue;
                }
                auto isKey = [&](const std::string& v) {
                    auto d = cat.find(atoi(ItemOf(v).c_str()));
                    return !ItemOf(v).empty() && d != cat.end() && !d->second.Kind.compare(0, 4, "key/");
                };
                int nd = 0, nl = 0, nk = 0, no = 0;
                std::set<std::string> names;
                for (const auto& d : now)
                    names.insert(d.first);
                for (const auto& d : was)
                    names.insert(d.first);
                for (const std::string& name : names)
                {
                    auto w = was.find(name);
                    auto n = now.find(name);
                    if (w != was.end() && n != now.end() && w->second == n->second)
                        continue;
                    if (!name.compare(0, 5, "doors"))
                        nd++;
                    else if (!name.compare(0, 5, "locks"))
                        nl++;
                    else if (!name.compare(0, 6, "items/"))   // (a slot of a room the layout adds or removes too)
                        ((w != was.end() && isKey(w->second)) || (n != now.end() && isKey(n->second)) ? nk : no)++;
                    else
                    {
                        printf("FAIL %s: seed %d: %s moved\n", what, s, name.c_str());
                        fails++;
                    }
                }
                sd += nd, sl += nl, sk += nk, so += no;
                md = std::max(md, nd), ml = std::max(ml, nl), mk = std::max(mk, nk), mo = std::max(mo, no);
            }
            printf("%-48s %3lld/%-3d %3lld/%-3d %3lld/%-3d %3lld/%-3d\n", what, sd / seeds, md, sl / seeds, ml, sk / seeds, mk, so / seeds, mo);
        }
    }
    brn_def_free(&def);
    printf("%s (%d failed)\n", fails ? "FAIL" : "ok", fails);
    return fails ? 1 : 0;
}
