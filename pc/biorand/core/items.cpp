// The start inventory and the items: classic staging's InventoryRandomizer and ItemRandomizer (CS/ at 9f86215, MIT,
// Ted John) ported as they are onto the CVX map. Only their random numbers are the native generator's (REQUIREMENTS.md
// §10, plan §3): every draw comes from a stream named by its decision (inventory/..., items/<place>/<flag>/amount), a
// shuffle is an order by per-entity keys (Priority), and there is no floating point (percents permyriad, the C#'s
// Math.Round and Math.Ceil as integer rounding). Where CVX forces something else (each listed in docs/BIORAND_INGAME.md
// "M5"):
//  - the bag has 8 cells and a two-cell weapon takes two (staging counts entries); an item has one word at most: the
//    start inventory's PlItemTamaSet gives its count to the first word holding the item, so a second word would keep
//    count 0 (a health item of count 0 heals and stays: sub1.c's use only takes it away when its count runs out).
//    Stackable items (ammo, ink ribbons, gunpowder: one word holds up to 999) add up in their word; of a health item
//    the start inventory has one or none (its options range 0..1, staging's 0..10), as classic's CVX inventory;
//  - key items, documents, the side pack and slots marked "fixed" keep what the disc has (keys move in milestone M6;
//    documents stay, as classic's CVX controller turns them off);
//  - one it_flg is one slot wherever the map lists it (the flag is the game's, global);
//  - a start inventory stack of an item without a largest stack in the catalogue (the health items) is one (staging's
//    Math.Min with 0 would add count-0 words until the bag is full);
//  - a weapon placed keeps the game's own load (classic writes no amount for a CVX weapon; the room format's wrk_no is
//    ignored for two-cell weapons), so staging's items/weapon/initial options are not offered.
#include "items.h"

#include "classic_randomizer.h"
#include "rng.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <set>

namespace brn
{
    bool StartsWith(const std::string& s, const char* prefix) { return s.compare(0, strlen(prefix), prefix) == 0; }

    static int Int(const BjNode* o, const char* key, int dflt)
    {
        int v;
        return bj_fixed(bj_get(o, key), 1, &v) ? dflt : v;
    }
    static std::string Str(const BjNode* o, const char* key)
    {
        const char* s = bj_str(bj_get(o, key));
        return s ? s : "";
    }
    static std::string Group(const std::string& kind) { return kind.substr(kind.find('/') + 1); }   // weapon/handgun: handgun
    static bool Stackable(const std::string& kind) { return StartsWith(kind, "ammo/") || kind == "ink" || StartsWith(kind, "gunpowder/"); }

    Catalogue ReadCatalogue(const BjNode* map)
    {
        Catalogue cat;
        const BjNode* items = bj_get(map, "items");
        for (const BjNode* n = items ? items->kid : nullptr; n; n = n->next)
        {
            ItemDef d;
            d.Id = atoi(n->key);
            d.Name = Str(n, "name");
            d.Kind = Str(n, "kind");
            d.Max = Int(n, "max", 0);
            d.Size = Int(n, "size", 1);
            d.Weapon = bj_get(n, "weapon") && bj_get(n, "weapon")->type == BJ_BOOL && bj_get(n, "weapon")->b;
            const BjNode* a = bj_get(n, "ammo");
            for (const BjNode* x = a ? a->kid : nullptr; x; x = x->next)
            {
                int v;
                if (!bj_fixed(x, 1, &v))
                    d.Ammo.push_back(v);
            }
            cat[d.Id] = d;
        }
        return cat;
    }

    std::string SlotKey(const BjNode* item)
    {
        int v;
        if (!bj_fixed(bj_get(item, "itFlg"), 1, &v))
            return "f" + std::to_string(v);
        if (!bj_fixed(bj_get(item, "globalId"), 1, &v))
            return "g" + std::to_string(v);
        return "";
    }

    bool SlotInGame(const BjNode* item, bool doors)
    {
        const BjNode* f = bj_get(item, "doorRando");
        return !f || f->type != BJ_BOOL || f->b == (int)doors;
    }

    int PickupQuantity(const Catalogue& cat, int item, int amount)
    {
        auto d = cat.find(item);
        return d != cat.end() && Stackable(d->second.Kind) ? std::min(std::max(amount, 0), 255) : 0;
    }

    const ItemDef& ItemOf(const Catalogue& cat, int id)
    {
        static const ItemDef none;
        auto d = cat.find(id);
        return d == cat.end() ? none : d->second;
    }

    std::vector<Slot> ReadSlots(const BjNode* map, const Catalogue& cat, bool doors)
    {
        std::map<std::string, Slot> by;
        const BjNode* rooms = bj_get(map, "rooms");
        for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
        {
            const BjNode* items = bj_get(r, "items");
            for (const BjNode* e = items ? items->kid : nullptr; e; e = e->next)
            {
                std::string key = SlotKey(e);
                if (key.empty() || !SlotInGame(e, doors))
                    continue;
                auto it = by.find(key);
                Slot& s = by[key];
                if (it == by.end())
                {
                    s.Key = key, s.Place = r->key, s.Room = Str(r, "name");
                    s.Item = Int(e, "type", 0), s.Amount = Int(e, "amount", 0);
                }
                else if (strcmp(r->key, s.Place.c_str()) < 0)
                    s.Place = r->key, s.Room = Str(r, "name");
                s.Entries.push_back({r->key, e});
                std::string pr = Str(e, "priority");
                s.Low |= pr == "low";
                s.Fixed |= pr == "fixed";
            }
        }
        std::vector<Slot> out;
        for (auto& [k, s] : by)
        {
            const std::string& kind = ItemOf(cat, s.Item).Kind;
            s.Name = "items/" + s.Place + "/" + (k[0] == 'f' ? k.substr(1) : k);
            if (s.Fixed)
                s.Keep = "fixed";
            else if (kind == "document" || kind == "special" || kind == "none" || kind.empty())
                s.Keep = kind.empty() ? "unknown item" : kind;
            out.push_back(s);
        }
        std::sort(out.begin(), out.end(), [](const Slot& a, const Slot& b) { return a.Name < b.Name; });
        return out;
    }

    namespace
    {
        const ItemDef& Of(const Catalogue& cat, int id) { return ItemOf(cat, id); }

        // the start inventory: words in the order they are given, at most the bag's 8 cells
        struct Bag
        {
            enum { Cells = 8 };
            const Catalogue& Cat;
            int Capacity, Used = 0;
            std::vector<Given> Words;

            bool Full() const { return Used >= Capacity; }
            void Add(int item, int count)
            {
                const ItemDef& d = Of(Cat, item);
                for (Given& w : Words)
                    if (w.Item == item)
                    {
                        if (Stackable(d.Kind))
                            w.Amount = std::min(999, w.Amount + count);
                        return;   // (a second word of an item would keep count 0: PlItemTamaSet counts the first)
                    }
                if (Used + d.Size > Cells)
                    return;
                Words.push_back({item, std::min(count, 999)});
                Used += d.Size;
            }
            // two-cell items first (the game's bag sorts them to the front; classic's ItemRandomiser puts them there)
            std::vector<Given> Build() const
            {
                std::vector<Given> w = Words;
                std::stable_partition(w.begin(), w.end(), [&](const Given& g) { return Of(Cat, g.Item).Size == 2; });
                return w;
            }
        };

        std::string GivenJson(int item, int amount, const std::string& keep)
        {
            std::string s = "{\"amount\":" + std::to_string(amount) + ",\"item\":" + std::to_string(item);
            return s + (keep.empty() ? "" : ",\"keep\":" + JsonString(keep)) + "}";
        }

        // the smallest key wins; ties (practically never) to the lower label
        template <class T> const T* Pick(const std::vector<std::pair<uint64_t, T>>& c)
        {
            const std::pair<uint64_t, T>* best = nullptr;
            for (const auto& x : c)
                if (!best || x.first < best->first || (x.first == best->first && x.second < best->second))
                    best = &x;
            return best ? &best->second : nullptr;
        }
    }

    // CS/InventoryRandomizer.cs Randomize
    void ClassicRandomizer::Inventory()
    {
        const Catalogue cat = ReadCatalogue(Map());
        const uint32_t seed = _in.Seed;
        auto choice = [&](const char* id, const char* dflt) {
            int i = _in.Def ? brn_def_find(_in.Def, id) : -1;
            return std::string(i >= 0 ? _in.Def->item[i].opt[_in.Values[i]] : dflt);
        };
        int lo = Value("inventory/min", 1, 0), hi = std::max(lo, Value("inventory/max", 1, 8));
        Bag bag{cat, lo + (int)Rng(seed, {"inventory/size"}).Below((uint32_t)(hi - lo + 1))};
        _mod.SetNumber("inventory/size", (uint64_t)bag.Capacity);
        _log.Linef("inventory/size: %d of the bag's 8 cells (%d..%d)", bag.Capacity, lo, hi);

        std::string knife = choice("inventory/weapon/knife", "Always");
        bool withKnife = knife == "Always" || (knife == "Random" && Rng(seed, {"inventory/knife"}).Below(2));
        _mod.Set("inventory/knife", withKnife ? "true" : "false");
        _log.Linef("inventory/knife: %s (%s)", withKnife ? "yes" : "no", knife.c_str());
        if (withKnife)
            for (const auto& [id, d] : cat)
                if (d.Kind == "weapon/knife")
                {
                    bag.Add(id, d.Max);
                    break;
                }

        // two weapon slots, each none or a weapon of the pool (never one of the other slot's group), its rounds a share of a
        // full load, beyond that extra ammo of one of its kinds. "Random": none is one more candidate of either slot; a
        // number: that many slots draw a weapon, the rest none
        std::string count = choice("inventory/weapons/count", "Random");
        int wanted = count == "Random" ? -1 : atoi(count.c_str());
        _log.Linef("inventory/weapons/count: %s", count.c_str());
        auto weapon = [&](const char* slot, int nth, const std::string& exclude) {
            std::string prefix = std::string("inventory/") + slot;
            std::vector<std::pair<uint64_t, int>> pool;
            if (wanted <= nth)
                pool.push_back({Priority(seed, {"inventory", slot, "none"}), 0});
            for (const auto& [id, d] : cat)
                if ((wanted < 0 || wanted > nth) && StartsWith(d.Kind, "weapon/") && Group(d.Kind) != exclude
                    && Switch("inventory/weapons/pool/" + d.Kind.substr(7)))
                    pool.push_back({Priority(seed, {"inventory", slot, d.Name}), id});
            const int* pick = Pick(pool);
            if (!pick || !*pick)
            {
                _mod.SetText(prefix, "none");
                _log.Linef("%s: none (%d to choose from)", prefix.c_str(), (int)pool.size());
                return std::string();
            }
            const ItemDef& d = Of(cat, *pick);
            int pmin = Value("inventory/weapons/ammo/min", 10000, 0), pmax = Value("inventory/weapons/ammo/max", 10000, 0);
            int amin = (pmin * d.Max + 5000) / 10000, amax = std::max(amin, (pmax * d.Max + 5000) / 10000);
            int total = amin + (int)Rng(seed, {"inventory", slot, "ammo"}).Below((uint32_t)(amax - amin + 1));
            int load = std::min(total, d.Max), extra = total - load, extraItem = 0;
            bag.Add(d.Id, load);
            if (!d.Ammo.empty() && extra > 0)
            {
                extraItem = d.Ammo[Rng(seed, {"inventory", slot, "ammo-type"}).Below((uint32_t)d.Ammo.size())];
                int stack = std::max(1, Of(cat, extraItem).Max);
                for (int left = extra; left > 0; left -= stack)
                    bag.Add(extraItem, std::min(left, stack));
            }
            _mod.Set(prefix, "{\"extra\":" + std::to_string(extraItem ? extra : 0) + ",\"extraItem\":" + std::to_string(extraItem) +
                                 ",\"item\":" + std::to_string(d.Id) + ",\"load\":" + std::to_string(load) + "}");
            _log.Linef("%s: %s with %d of %d rounds, %d to choose from%s%s x%d", prefix.c_str(), d.Name.c_str(), load, d.Max, (int)pool.size(),
                       extraItem ? "; extra ammo " : "", extraItem ? Of(cat, extraItem).Name.c_str() : "", extraItem ? extra : 0);
            return Group(d.Kind);
        };
        std::string primary = weapon("primary", 0, "");
        weapon("secondary", 1, primary);

        // health items and ink ribbons: per kind an amount in its range, taken a stack at a time from a group in turn
        struct Pool
        {
            std::string Name;
            std::vector<Given> Items;
        };
        std::vector<Pool> groups;
        for (const char* prefix : {"health/", "ink"})
        {
            Pool g{prefix, {}};
            for (const auto& [id, d] : cat)
            {
                if (!StartsWith(d.Kind, prefix))
                    continue;
                int a = Value(("inventory/" + d.Kind + "/min").c_str(), 1, 0), b = std::max(a, Value(("inventory/" + d.Kind + "/max").c_str(), 1, 0));
                int n = a + (int)Rng(seed, {"inventory/pool", d.Kind}).Below((uint32_t)(b - a + 1));
                if (n > 0)
                    g.Items.push_back({id, n});
            }
            if (!g.Items.empty())
                groups.push_back(g);
        }
        for (int next = -1, round = 0, step = 0; !bag.Full();)
        {
            if (next < 0 || next >= (int)groups.size())
            {
                if (groups.empty())
                    break;
                std::stable_sort(groups.begin(), groups.end(), [&](const Pool& a, const Pool& b) {
                    return Priority(seed, {"inventory/pool/round", round, a.Name}) < Priority(seed, {"inventory/pool/round", round, b.Name});
                });
                round++, next = 0;
            }
            Pool& g = groups[(size_t)next];
            size_t k = Rng(seed, {"inventory/pool/take", step++}).Below((uint32_t)g.Items.size());
            Given it = g.Items[k];
            int take = std::min(it.Amount, std::max(1, Of(cat, it.Item).Max));
            if ((g.Items[k].Amount -= take) <= 0)
            {
                g.Items.erase(g.Items.begin() + (long)k);
                if (g.Items.empty())
                    groups.erase(groups.begin() + next);
            }
            next++;   // (staging's: past a group just emptied too)
            bag.Add(it.Item, take);
        }

        _mod.Inventory = bag.Build();
        std::string items = "[", line;
        for (const Given& w : _mod.Inventory)
        {
            items += (items.size() > 1 ? ",[" : "[") + std::to_string(w.Item) + "," + std::to_string(w.Amount) + "]";
            line += (line.empty() ? "" : ", ") + Of(cat, w.Item).Name + " x" + std::to_string(w.Amount);
        }
        _mod.Set("inventory/items", items + "]");
        _log.Linef("inventory/items: %s (%d cells used)", line.empty() ? "nothing (the disc's start inventory)" : line.c_str(), bag.Used);
    }

    // CS/ItemRandomizer.cs Randomize (after the key stage, which takes key slots first from milestone M6)
    void ClassicRandomizer::Items()
    {
        if (!Switch("items/random"))
        {
            Vanilla("items", "off");
            return;
        }
        const Catalogue cat = ReadCatalogue(Map());
        const uint32_t seed = _in.Seed;
        std::vector<Slot> slots = ReadSlots(Map(), cat, DoorRando());
        std::vector<int> give(slots.size(), -1), amount(slots.size(), 0);   // -1: not decided yet
        for (Slot& s : slots)   // (the key stage's: decided there)
            if (_mod.KeySlots.count(s.Key))
                s.Keep = "key stage";

        // weapons: one of each enabled group the start inventory does not have, to normal-priority slots first
        std::set<std::string> groups;
        std::vector<const ItemDef*> placed;
        std::vector<Given> have = _mod.Inventory;   // (and a weapon the key stage placed: the Shotgun a door requires)
        for (const Slot& s : slots)
            if (_mod.KeySlots.count(s.Key) && _mod.Slots.count(s.Key))
                have.push_back(_mod.Slots[s.Key]);
        for (const Given& w : have)
            if (StartsWith(Of(cat, w.Item).Kind, "weapon/"))
            {
                placed.push_back(&Of(cat, w.Item));
                groups.insert(Group(Of(cat, w.Item).Kind));
            }
        // the slots in one random order (staging's one shuffle of every slot, a key per slot), split into staging's normal
        // and low-priority queues: weapons take the normal queue's front first (DequeueNormalFirst); everything else then
        // takes the slots left in that order (DequeueAny: the front of the queue of a slot drawn at random, which is the
        // same as the next slot of the one order)
        std::vector<std::pair<uint64_t, int>> weapons, order;
        for (const auto& [id, d] : cat)
            if (StartsWith(d.Kind, "weapon/"))
                weapons.push_back({Priority(seed, {"items/weapons", d.Name}), id});
        std::sort(weapons.begin(), weapons.end());
        for (size_t i = 0; i < slots.size(); i++)
            if (slots[i].Keep.empty())
                order.push_back({Priority(seed, {"items/order", slots[i].Name}), (int)i});
        std::sort(order.begin(), order.end());
        std::vector<int> queue;   // normal first, then low (each in the one order)
        for (int low = 0; low < 2; low++)
            for (const auto& [k, i] : order)
                if (slots[(size_t)i].Low == (bool)low)
                    queue.push_back(i);
        size_t taken = 0, nweapons = 0;
        for (const auto& [k, id] : weapons)
        {
            const ItemDef& w = Of(cat, id);
            if (!Switch("items/weapon/enabled/" + w.Kind) || !groups.insert(Group(w.Kind)).second)
                continue;
            if (taken >= queue.size())
                break;
            int s = queue[taken++];
            give[(size_t)s] = id, amount[(size_t)s] = 0;   // (the game's own load: staging's initial amount is not written)
            placed.push_back(&w);
            nweapons++;
            _log.Linef("%s: weapon %s (%s, %s priority)", slots[(size_t)s].Name.c_str(), w.Name.c_str(), slots[(size_t)s].Room.c_str(),
                       slots[(size_t)s].Low ? "low" : "normal");
        }

        // everything else by the distribution (ammo only for a weapon placed or carried; one whose "can be found" switch is
        // off still wants it when the player starts with it: staging gave it none). A rate is a kind's share: the slots left
        // are dealt out one by one, each to the kind whose rate is highest for what it holds (Sainte-Lague: rate / (2n + 1);
        // the first one before any second), so the shares follow the rates, all slots are used and a higher rate never gets
        // fewer. Staging counts per item ceil(w / total * slots), the items with the fewest first, the last ones what is
        // left: every rounding up was taken from the last item, the one with the highest rate or number (more Green Herbs
        // asked for: hardly any; Assault Rifle bullets, the highest number: none in most runs), and the four grenades had a
        // kind's rate each. Equal claims go by a key per kind. Which slots: staging draws each one at random from
        // the slots left (DequeueAny); here every (slot, kind) pair has a key of its own stream and, walking the pairs by
        // key, a pair wins when its slot is free and its kind has count left - the same counts and the same chance for
        // every slot, but a slot's item depends on its own keys, so one step of a ratio moves only the slots near the
        // counts that changed (a shared draw sequence would move nearly all)
        struct KindRate
        {
            std::string Kind;
            long long Rate, Quota;   // permyriad; slots
            uint64_t Key;
            std::vector<int> Items;
        };
        std::vector<KindRate> kinds;
        for (const auto& [id, d] : cat)
        {
            int w = Value(("items/distribution/" + d.Kind).c_str(), 10000, 0);
            if (w <= 0)
                continue;
            if (StartsWith(d.Kind, "ammo/") &&
                std::none_of(placed.begin(), placed.end(), [&, id = id](const ItemDef* p) {
                    return std::find(p->Ammo.begin(), p->Ammo.end(), id) != p->Ammo.end();
                }))
                continue;
            auto k = std::find_if(kinds.begin(), kinds.end(), [&, &d = d](const KindRate& x) { return x.Kind == d.Kind; });
            if (k == kinds.end())
                k = kinds.insert(k, {d.Kind, w, 0, Priority(seed, {"items/distribution", d.Kind}), {}});
            k->Items.push_back(id);
        }
        std::vector<int> rest;
        for (const auto& [k, i] : order)
            if (give[(size_t)i] < 0)
                rest.push_back(i);
        for (size_t n = 0; n < rest.size() && !kinds.empty(); n++)
            std::min_element(kinds.begin(), kinds.end(), [](const KindRate& x, const KindRate& y) {   // (min: who comes first)
                auto held = [](const KindRate& k) { return k.Quota ? 2 * k.Quota + 1 : 0; };
                long long a = x.Rate * held(y), b = y.Rate * held(x);
                return a != b ? a > b : x.Rate != y.Rate ? x.Rate > y.Rate : x.Key < y.Key;
            })->Quota++;
        struct Pair
        {
            uint64_t Key;
            int Slot, Type;
        };
        std::vector<Pair> pairs;
        pairs.reserve(rest.size() * kinds.size());
        for (int s : rest)
            for (size_t t = 0; t < kinds.size(); t++)
                pairs.push_back({Priority(seed, {slots[(size_t)s].Name, "item", kinds[t].Kind}), s, (int)t});
        std::sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y) {
            return x.Key != y.Key ? x.Key < y.Key : x.Slot != y.Slot ? x.Slot < y.Slot : x.Type < y.Type;
        });
        for (const Pair& pr : pairs)
            if (KindRate& k = kinds[(size_t)pr.Type]; give[(size_t)pr.Slot] < 0 && k.Quota > 0)
            {
                k.Quota--;
                const ItemDef& d = Of(cat, k.Items[Rng(seed, {slots[(size_t)pr.Slot].Name, "which"}).Below((uint32_t)k.Items.size())]);   // (which grenades)
                int lo = std::max(1, std::min(d.Max, Value(("items/stack/min/" + d.Kind).c_str(), 1, 1)));
                int hi = std::max(lo, std::min(d.Max, Value(("items/stack/max/" + d.Kind).c_str(), 1, d.Max)));
                give[(size_t)pr.Slot] = d.Id;
                amount[(size_t)pr.Slot] = lo + (int)Rng(seed, {slots[(size_t)pr.Slot].Name, "amount"}).Below((uint32_t)(hi - lo + 1));
            }

        int moved = 0, kept = 0, keys = 0;
        for (size_t i = 0; i < slots.size(); i++)
        {
            const Slot& s = slots[i];
            if (_mod.KeySlots.count(s.Key))
            {
                keys++;
                continue;
            }
            std::string keep = !s.Keep.empty() ? s.Keep : give[i] < 0 ? "nothing to place" : "";
            if (!keep.empty())
            {
                _mod.Set(s.Name, GivenJson(s.Item, s.Amount, keep));
                _log.Linef("%s: %s x%d kept (%s; %s)", s.Name.c_str(), Of(cat, s.Item).Name.c_str(), s.Amount, keep.c_str(), s.Room.c_str());
                kept++;
                continue;
            }
            _mod.Set(s.Name, GivenJson(give[i], amount[i], ""));
            _mod.Slots[s.Key] = {give[i], amount[i]};
            _log.Linef("%s: %s x%d -> %s x%d (%s)", s.Name.c_str(), Of(cat, s.Item).Name.c_str(), s.Amount, Of(cat, give[i]).Name.c_str(), amount[i],
                       s.Room.c_str());
            moved++;
        }
        _log.Linef("items: %d slots, %d randomized (%d weapons), %d kept, %d the key stage's; %d item kinds by the distribution", (int)slots.size(),
                   moved, (int)nweapons, kept, keys, (int)kinds.size());
    }
}
