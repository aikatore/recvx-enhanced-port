// The map's items as the item stages and the room writer read them (data/cvx_map.json "items" and rooms.<key>.items[];
// its "about" has the schema): the catalogue by item id, and a slot's identity.
// A slot is one pickup in the game: its it_flg bit names it ("f<bit>"), or classic's globalId for an item a script gives
// without one ("g<id>"). The flag is the game's, global: one bit picked up is gone everywhere, so the entries of a flag
// in two places (a room seen again later in the story: 4000 and 80C0, 7010 and A010) are one slot, decided once, under
// the first place's key: items/<place>/<it_flg> (items/<place>/g<globalId>).
#pragma once

#include "brn_json.h"

#include <map>
#include <string>
#include <vector>

namespace brn
{
    struct ItemDef
    {
        int Id = 0;
        std::string Name, Kind;   // ReCvItemIds' name; weapon/<k>, ammo/<k>, health/<k>, ink, gunpowder/<k>, key/..., ...
        int Max = 0, Size = 1;    // the largest stack (0: none given); inventory cells
        bool Weapon = false;      // a key that is also a weapon (the Gold Lugers: they fire; loaded at the pickup)
        std::vector<int> Ammo;    // a weapon's ammo items
    };
    using Catalogue = std::map<int, ItemDef>;

    Catalogue ReadCatalogue(const BjNode* map);
    bool StartsWith(const std::string& s, const char* prefix);
    // the slot's identity ("f207", "g1002"), "" when the entry has none
    std::string SlotKey(const BjNode* item);
    // the entry is in the game with doors randomized or not (its doorRando filter)
    bool SlotInGame(const BjNode* item, bool doors);
    // the pickup's amount for a generated record's wrk_no (docs/modding/ROOM_FORMAT.md "Generated pickups"): ammo, ink
    // ribbons and gunpowder their amount, anything else 0 (the game's own: a weapon's load, one herb), as classic's
    // Rdt.GetCvPickupQuantity
    int PickupQuantity(const Catalogue& cat, int item, int amount);

    // A slot (items.cpp ReadSlots): every map entry of one identity (in the game with or without door rando), named by
    // its first place
    struct Slot
    {
        std::string Key, Place, Name, Room;   // Name: the decision (items/<place>/<flag>)
        int Item = 0, Amount = 0;             // the disc's
        bool Low = false;                     // priority low: weapons go to the others first
        bool Fixed = false;                   // priority fixed: never changed
        std::string Keep;                     // why the item stage keeps the disc's item, "" randomized
        std::vector<std::pair<std::string, const BjNode*>> Entries;   // its map entries: place, entry
    };
    // the slots in name order; Keep set for fixed slots, documents, special and unknown items (key items: the key stage)
    std::vector<Slot> ReadSlots(const BjNode* map, const Catalogue& cat, bool doors);
    const ItemDef& ItemOf(const Catalogue& cat, int id);   // (an empty one for an id the catalogue lacks)
}
