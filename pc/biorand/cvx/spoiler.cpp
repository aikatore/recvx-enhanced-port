#include "spoiler.h"

#include "../core/items.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace brn
{
    namespace
    {
        struct Json   // a decision's value, parsed
        {
            BjNode* n = nullptr;
            explicit Json(const std::string& t)
            {
                char err[96];
                n = bj_parse(t.c_str(), t.size(), err, sizeof(err));
            }
            ~Json() { bj_free(n); }
            Json(const Json&) = delete;
            Json& operator=(const Json&) = delete;
        };

        int Int(const BjNode* o, const char* key, int dflt)
        {
            int v;
            return bj_fixed(bj_get(o, key), 1, &v) ? dflt : v;
        }
        std::string Str(const BjNode* o, const char* key)
        {
            const char* s = bj_str(bj_get(o, key));
            return s ? s : "";
        }
        bool InGame(const BjNode* e, bool doors)   // (a map entry's doorRando filter, as items.cpp SlotInGame)
        {
            const BjNode* f = bj_get(e, "doorRando");
            return !f || f->type != BJ_BOOL || f->b == (int)doors;
        }

        struct View   // the run as the spoiler needs it
        {
            const ModBuilder& mod;
            const BjNode* map;
            Catalogue cat;
            bool doors = false;
            std::set<std::string> removed;
            View(const ModBuilder& m, const BjNode* mp) : mod(m), map(mp), cat(ReadCatalogue(mp))
            {
                auto r = mod.Decisions().find("doors/removed");
                doors = mod.DoorsRandom;
                if (r != mod.Decisions().end())
                {
                    Json j(r->second);
                    for (const BjNode* x = j.n && j.n->type == BJ_ARR ? j.n->kid : nullptr; x; x = x->next)
                        if (bj_str(x))
                            removed.insert(bj_str(x));
                }
            }
            std::string Name(int item) const
            {
                auto d = cat.find(item);
                return d != cat.end() && !d->second.Name.empty() ? d->second.Name : "Item" + std::to_string(item);
            }
            bool Key(int item) const
            {
                auto d = cat.find(item);
                return d != cat.end() && StartsWith(d->second.Kind, "key");
            }
            const std::string* Decision(const std::string& name) const
            {
                auto d = mod.Decisions().find(name);
                return d == mod.Decisions().end() ? nullptr : &d->second;
            }
        };

        // a slot as the run left it: its item and amount, whether the key stage placed it there (a key), kept as the disc
        struct Placed
        {
            const Slot* slot;
            int item, amount;
            bool kept, key;
        };
        std::vector<Placed> Placements(const View& v, const std::vector<Slot>& slots)
        {
            std::vector<Placed> out;
            // the decisions by the slot alone ("items/<place>/<slot>"): the generator names a slot after its first room in
            // the game, the whole map here may have one before it that door rando took out
            std::map<std::string, const std::string*> made;
            for (auto it = v.mod.Decisions().lower_bound("items/"); it != v.mod.Decisions().end() && StartsWith(it->first, "items/"); ++it)
                made[it->first.substr(it->first.rfind('/'))] = &it->second;
            for (const Slot& s : slots)
            {
                auto d = made.find(s.Name.substr(s.Name.rfind('/')));
                Placed p{&s, s.Item, s.Amount, true, false};
                if (d != made.end())
                {
                    Json j(*d->second);
                    if (j.n && j.n->type == BJ_OBJ)
                    {
                        p.item = Int(j.n, "item", s.Item);
                        p.amount = Int(j.n, "amount", s.Amount);
                        p.kept = bj_get(j.n, "keep") != nullptr;
                    }
                }
                p.key = v.Key(p.item) && (v.mod.KeySlots.count(s.Key) || p.kept);
                out.push_back(p);
            }
            return out;
        }

        // an entry's place in the log: the room file it is in (a map room of several files names them: "rdts"), and its id
        std::string Spot(const std::string& room, const BjNode* entry)
        {
            const BjNode* r = bj_get(entry, "rdts");
            const char* file = r && r->type == BJ_ARR && r->kid ? bj_str(r->kid) : nullptr;
            return (file ? file : room) + ":" + std::to_string(Int(entry, "id", 0));
        }
        std::string Stack(const View& v, int item, int amount) { return v.Name(item) + " x" + std::to_string(std::max(amount, 1)); }

        // a door of the run: its room, id, where it leads ("ROOM:id"; "" sealed or nowhere), its keys, door rando's lock
        struct Door
        {
            std::string room, target, kind;
            int id = 0, lock = 0;
            std::vector<int> keys;
            std::string Identity() const { return room + ":" + std::to_string(id); }
        };
        // the run locks this door (a [locks] line of one of its room files: "1000:3 = side 470")
        bool Locked(const View& v, const BjNode* room, const BjNode* door, int id)
        {
            const BjNode* rdts = bj_get(door, "rdts") ? bj_get(door, "rdts") : bj_get(room, "rdts");
            for (const BjNode* x = rdts ? rdts->kid : nullptr; x; x = x->next)
                for (const std::string& l : v.mod.LockLines)
                    if (bj_str(x) && StartsWith(l, (std::string(bj_str(x)) + ":" + std::to_string(id) + " = ").c_str()))
                        return true;
            return false;
        }
        std::map<std::string, Door> Doors(const View& v)
        {
            std::map<std::string, Door> out;
            const BjNode* rooms = bj_get(v.map, "rooms");
            for (const BjNode* r = rooms ? rooms->kid : nullptr; r; r = r->next)
            {
                if (v.removed.count(r->key))
                    continue;
                const BjNode* ds = bj_get(r, "doors");
                for (const BjNode* e = ds ? ds->kid : nullptr; e; e = e->next)
                {
                    int id = Int(e, "id", -1);
                    if (!InGame(e, v.doors) || id < 0 || id >= 255)   // (script-only doors: no trigger, kept by every stage)
                        continue;
                    Door d;
                    d.room = r->key, d.id = id, d.target = Str(e, "target"), d.kind = Str(e, "kind");
                    if (d.kind == "blocked")
                        d.target.clear();
                    const BjNode* req = bj_get(e, "requires2");
                    for (const BjNode* x = req ? req->kid : nullptr; x; x = x->next)
                        if (bj_str(x) && !strncmp(bj_str(x), "item(", 5))
                            d.keys.push_back(atoi(bj_str(x) + 5));
                    if (const std::string* dec = v.Decision("doors/" + d.Identity()))
                    {
                        Json j(*dec);
                        if (j.n && j.n->type == BJ_STR)   // "sealed"
                            d.target.clear(), d.kind = "sealed";
                        else if (j.n && j.n->type == BJ_OBJ)
                            d.target = Str(j.n, "target"), d.kind = Str(j.n, "kind"), d.lock = Int(j.n, "lock", 0);
                        if (d.kind == "locked" && !Locked(v, r, e, id))   // (locks.cpp took the lock off again: a box route kept clear)
                            d.kind.clear();
                    }
                    if (d.target.find(':') == std::string::npos || v.removed.count(d.target.substr(0, d.target.find(':'))))
                        d.target.clear();   // (a room only: a story room's exit; or a room out of the game)
                    out[d.Identity()] = d;   // (two entries of one door, door rando and not: InGame keeps one)
                }
            }
            // the lock randomizer's locks: their key on both doors
            for (auto it = v.mod.Decisions().lower_bound("locks/"); it != v.mod.Decisions().end() && StartsWith(it->first, "locks/"); ++it)
            {
                Json j(it->second);
                const BjNode* ds = j.n ? bj_get(j.n, "doors") : nullptr;
                int key = j.n ? Int(j.n, "key", 0) : 0;
                for (const BjNode* x = ds ? ds->kid : nullptr; x && key; x = x->next)
                    if (bj_str(x) && out.count(bj_str(x)))
                        out[bj_str(x)].keys.push_back(key);
            }
            return out;
        }

        std::string Keys(const View& v, const std::vector<int>& keys)
        {
            std::string s;
            for (int k : keys)
                s += (s.empty() ? "" : ", ") + v.Name(k);
            return s.empty() ? "" : " [" + s + "]";
        }

        // "Prison: Cell block (start)" -> "Prison"
        std::string Area(const std::string& room) { return room.substr(0, room.find(':')); }
        std::string Html(const std::string& s)
        {
            std::string o;
            for (char c : s)
                o += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
            return o;
        }
    }

    std::string SpoilerLog(const ModBuilder& mod, const BjNode* map, uint32_t seed, const std::string& version)
    {
        View v(mod, map);
        std::string o = "BioRand native " + version + "\n";
        o += "    Seed: " + std::to_string(seed) + "\n    Player: 0 Claire\n";
        if (v.doors)
        {
            std::map<std::string, Door> doors = Doors(v);
            std::vector<std::pair<std::string, std::set<std::string>>> segs;   // "from S to E", its rooms
            for (int n = 1;; n++)
            {
                const std::string* seg = v.Decision("doors/segment/" + std::to_string(n));
                if (!seg)
                    break;
                Json j(*seg);
                std::set<std::string> rooms;
                const BjNode* rs = j.n ? bj_get(j.n, "rooms") : nullptr;
                for (const BjNode* x = rs ? rs->kid : nullptr; x; x = x->next)
                    if (bj_str(x))
                        rooms.insert(bj_str(x));
                segs.push_back({Str(j.n, "start") + " to " + Str(j.n, "end"), rooms});
            }
            // each connection once, in the first segment that has both its rooms (else its first room)
            std::vector<std::vector<std::string>> lines(segs.size());
            std::set<std::string> done;
            for (auto& [id, d] : doors)
            {
                if (done.count(id))
                    continue;
                auto back = d.target.empty() ? doors.end() : doors.find(d.target);
                bool pair = back != doors.end() && back->second.target == id;
                std::string other = d.target.substr(0, d.target.find(':'));
                size_t s = segs.size();
                for (size_t k = 0; k < segs.size() && s == segs.size(); k++)
                    if (segs[k].second.count(d.room) && (d.target.empty() || segs[k].second.count(other)))
                        s = k;
                for (size_t k = 0; k < segs.size() && s == segs.size(); k++)
                    if (segs[k].second.count(d.room))
                        s = k;
                if (s == segs.size())
                    continue;   // (a room no segment uses: not in the game)
                done.insert(id);
                if (d.target.empty())   // sealed (or leading out of the game): shown as a door into its own room, no way
                {
                    lines[s].push_back("Connected " + id + " to " + id);
                    continue;
                }
                const Door* a = &d;
                const Door* b = pair ? &back->second : nullptr;
                if (b && a->kind == "locked")   // B's side "(locked": it opens from A's side first
                    std::swap(a, b);
                done.insert(a->Identity());
                std::string line = "Connected " + a->Identity() + Keys(v, a->keys) + " to " + a->target;
                if (!b)
                    line += " (always)";   // (no way back through it)
                else
                {
                    done.insert(b->Identity());
                    line += Keys(v, b->keys);
                    if (b->kind == "locked")
                        line += " (locked #" + std::to_string(b->lock ? b->lock : a->lock) + ")";
                    else if (b->kind == "blocked" || b->kind == "noreturn")
                        line += " (always)";
                }
                lines[s].push_back(line);
            }
            for (size_t k = 0; k < segs.size(); k++)
            {
                o += "    Creating segment from " + segs[k].first + ":\n";
                for (const std::string& l : lines[k])
                    o += "        " + l + "\n";
            }
        }
        o += "    Randomizing Inventory\n";
        for (const Given& g : mod.Inventory)
            o += "        Adding " + Stack(v, g.Item, g.Amount) + "\n";
        o += "    Randomizing Items\n";
        std::vector<Slot> slots = ReadSlots(map, v.cat, v.doors);
        std::set<std::string> spots;   // (an item once at a place, whatever the place's cases)
        for (const Placed& p : Placements(v, slots))
            for (auto& [room, e] : p.slot->Entries)
            {
                std::string at = Spot(room, e);
                if (v.removed.count(room) || !spots.insert(at + " " + p.slot->Key).second)
                    continue;
                if (!p.kept)
                    o += "        Replaced " + at + " [" + Stack(v, p.slot->Item, p.slot->Amount) + "] with " + at + " [" + Stack(v, p.item, p.amount) + "]\n";
                if (p.key)
                    o += "        Placing key item (" + Stack(v, p.item, 1) + ") in " + at + "\n";
            }
        return o;
    }

    std::string HintSheet(const ModBuilder& mod, const BjNode* map, uint32_t seed, const std::string& version)
    {
        View v(mod, map);
        std::vector<Slot> slots = ReadSlots(map, v.cat, v.doors);
        std::map<std::string, std::vector<std::pair<std::string, std::string>>> areas;   // area -> (room, key item)
        std::vector<std::string> order;
        for (const Placed& p : Placements(v, slots))
        {
            if (!p.key)
                continue;
            std::set<std::string> seen;   // (a flag in two rooms of one area: once)
            for (auto& [room, e] : p.slot->Entries)
            {
                (void)e;
                const BjNode* r = bj_get(bj_get(map, "rooms"), room.c_str());
                std::string name = Str(r, "name");
                if (v.removed.count(room) || !seen.insert(name).second)
                    continue;
                if (!areas.count(Area(name)))
                    order.push_back(Area(name));
                areas[Area(name)].push_back({name, v.Name(p.item)});
            }
        }
        std::sort(order.begin(), order.end());
        std::string o = "<!doctype html>\n<html><head><meta charset=\"utf-8\"><title>BioRand " + std::to_string(seed) +
                        " - hints</title>\n<style>body{font-family:sans-serif;max-width:48em;margin:1em auto;padding:0 1em;background:#fff;color:#111}"
                        "@media(prefers-color-scheme:dark){body{background:#111;color:#ddd}}summary{cursor:pointer;font-weight:bold}"
                        "details{margin:.4em 0}ul{margin:.2em 0}</style></head><body>\n";
        o += "<h1>BioRand " + std::to_string(seed) + "</h1>\n<p>Native BioRand " + Html(version) +
             ". The key items of this run by area: open a hint only when you are stuck.</p>\n";
        o += "<h2>Hints</h2>\n";
        for (const std::string& a : order)
        {
            std::set<std::string> keys;
            for (auto& [room, item] : areas[a])
                keys.insert(item);
            o += "<details><summary>" + Html(a) + " (" + std::to_string(keys.size()) + ")</summary><ul>\n";
            for (const std::string& k : keys)
                o += "<li>" + Html(k) + "</li>\n";
            o += "</ul></details>\n";
        }
        o += "<h2>Full</h2>\n";
        for (const std::string& a : order)
        {
            auto rows = areas[a];
            std::sort(rows.begin(), rows.end());
            o += "<details><summary>" + Html(a) + "</summary><ul>\n";
            for (auto& [room, item] : rows)
                o += "<li>" + Html(room) + ": " + Html(item) + "</li>\n";
            o += "</ul></details>\n";
        }
        return o + "</body></html>\n";
    }
}
