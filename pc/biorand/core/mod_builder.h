// What a run decided (plan §1.1 mod_builder, after CS/ModBuilder.cs): one entry per decision, keyed by the decision's
// stable name ("doors", "seeds/enemies", later "items/<place>/<itFlg>" ...), its value as JSON text. Kept in a sorted
// map, so run.json lists the decisions in byte order of their names whatever order the stages made them in: run.json is
// canonical, and its digest is what the golden test compares across platforms (ctest biorand_golden).
// run.json holds no game data (seed, configuration, generator version, decisions only), so a run can be shared.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace brn
{
    struct Given   // an item and its amount (0: the game's own amount)
    {
        int Item = 0, Amount = 0;
    };

    class ModBuilder
    {
    public:
        // what the room writer (cvx/) needs besides the decisions' text: the start inventory's words in order (two-cell
        // items first) and, by slot identity ("f<it_flg>", "g<globalId>": items.cpp SlotKey), what a randomized slot gives
        std::vector<Given> Inventory;
        std::map<std::string, Given> Slots;
        int LugersRounds = 0;              // the Gold Lugers' rounds at their pickup (mod.ini [run] gold_lugers), 0 none placed
        std::set<std::string> KeySlots;   // the slots the key stage decided (a key, or its own key kept): not the item stage's
        std::string LookLines;                // mod.ini [run]'s looks (brn_looks_ini), "" none
        std::vector<std::string> LockLines;   // mod.ini [locks] (host/modpack.h): "<rdt>:<trigger> = key <item> <flag> <hold>", ...
        // the door randomizer (core/doors.cpp; the room writer cvx/doors.cpp writes them): on, and each door whose exit
        // leads elsewhere now. A door is the map's (data/cvx_map.json, as the generator read it): its room's key and its
        // index in that room's "doors"; Target the key of the room it leads to (its first room file: the case is its
        // last digit), Entrance the entry position there (the target door's entranceId). A door rando leaves unconnected
        // keeps its exit and gets a "blocked" lock (LockLines); the rooms no segment uses are never entered.
        struct DoorWrite
        {
            std::string Room;
            int Index = -1;
            std::string Target;
            int Entrance = -1;
        };
        bool DoorsRandom = false;
        std::vector<DoorWrite> DoorWrites;   // in (Room, Index) order

        void Set(const std::string& name, const std::string& json) { _decisions[name] = json; }
        void SetText(const std::string& name, const std::string& text);
        void SetNumber(const std::string& name, uint64_t v) { _decisions[name] = std::to_string(v); }
        void Erase(const std::string& prefix)   // the decision named prefix and every one under prefix + "/"
        {
            for (auto d = _decisions.lower_bound(prefix); d != _decisions.end() && !d->first.compare(0, prefix.size(), prefix);)
                d = d->first.size() == prefix.size() || d->first[prefix.size()] == '/' ? _decisions.erase(d) : std::next(d);
        }
        const std::map<std::string, std::string>& Decisions() const { return _decisions; }

        // {"config":<canonical>,"decisions":{...},"generator":"<version>","id":"<16 hex>","seed":<n>} and a newline
        std::string RunJson(const std::string& version, uint32_t seed, uint64_t id, const std::string& config) const;

    private:
        std::map<std::string, std::string> _decisions;
    };

    std::string JsonString(const std::string& s);   // s as a JSON string literal
    std::string Hex64(uint64_t v);                   // 16 lowercase hex digits
}
