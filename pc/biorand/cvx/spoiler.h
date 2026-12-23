// A run's spoiler (plan §5.8, docs/BIORAND_INGAME.md "M9"): spoiler.txt in the legacy BioRand log's syntax, which the
// game's spoiler screen (F8) and door map read as they read a legacy pack's log_pl0.txt (pc/src/host/spoiler.c
// spoiler_parse), and hints.html, a hint sheet per area. Both from the run's decisions and the map alone (no disc data:
// item and room names are the map's, as classic's log writes them). Deterministic: the decisions' order only.
#pragma once

#include "../core/brn_json.h"
#include "../core/mod_builder.h"

#include <cstdint>
#include <string>

namespace brn
{
    // spoiler.txt: "BioRand native <version>", Seed, Player; with door rando "Creating segment from S to E:" and its
    // "Connected A:da [keys] to B:db (locked #n)" lines; the start inventory ("Randomizing Inventory", "Adding X xN");
    // every randomized slot's "Replaced R:s [Old xN] with R:s [New xN]" in each room of the slot, a key placed also
    // "Placing key item (X x1) in R:s" (after the Replaced line, so the screen has its original item from the log)
    std::string SpoilerLog(const ModBuilder& mod, const BjNode* map, uint32_t seed, const std::string& version);
    // hints.html: per area (the map room names' part before ':'), the key items found there, folded; and each one's room
    std::string HintSheet(const ModBuilder& mod, const BjNode* map, uint32_t seed, const std::string& version);
}
