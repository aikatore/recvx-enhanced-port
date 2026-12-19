// Not in C#: determinism and locality (REQUIREMENTS.md section 10).
//  - golden values of the RNG and golden digests of whole routes: CI runs this on every platform, so equal
//    digests prove equal output everywhere (i686, x86_64, arm64, MinGW, Android). A deliberate change to the
//    algorithm or the RNG changes them; update them in the same commit and say so.
//  - locality: adding an unrelated room, or a slot no key fits, changes no decision; adding a slot keys do fit
//    moves only a few.
#include "rng.h"
#include "test.h"

#include <cstdio>

using namespace biorand::routing;
using namespace biorand::routing::test;

GraphPtr LoadRe2LeonA();          // test_routing_examples.cpp
GraphPtr LoadRe9MultiConsume();

namespace
{
    struct Digest
    {
        uint64_t H = 0xCBF29CE484222325ull;
        void Put(uint64_t v)
        {
            for (int i = 0; i < 8; i++)
            {
                H ^= (v >> (i * 8)) & 0xFF;
                H *= 0x100000001B3ull;
            }
        }
        void Put(const std::string& s)
        {
            Put((uint64_t)s.size());
            for (unsigned char c : s)
            {
                H ^= c;
                H *= 0x100000001B3ull;
            }
        }
    };

    // Everything a route says: completion, each placement, and the log (the order of every decision taken).
    void PutRoute(Digest& d, const Route& route)
    {
        d.Put(route.AllNodesVisited ? 1 : 0);
        for (const auto& kv : route.ItemToKey.Items())
        {
            d.Put((uint64_t)kv.first);
            d.Put((uint64_t)kv.second);
        }
        d.Put(route.Log);
    }

    std::string Hex(uint64_t v)
    {
        char buf[32];
        snprintf(buf, sizeof buf, "0x%016llX", (unsigned long long)v);
        return buf;
    }

    void AssertDigest(uint64_t expected, const Digest& d, const char* what)
    {
        if (d.H != expected)
            Fail(std::string(what) + ": digest " + Hex(d.H) + ", golden " + Hex(expected), __FILE__, __LINE__);
    }

    // A hub with locked side rooms, reusable keys and a consumable coin: enough decisions to see what moves.
    // island: an unconnected room created second (every later id shifts by one). closet: a room off the hall
    // with a slot no key fits. extraSlot: one more slot in the hall that every key fits.
    GraphPtr BuildSample(bool island, bool closet, bool extraSlot)
    {
        GraphBuilder b;
        auto hall = b.Room("HALL");
        if (island)
            b.Room("ISLAND");
        auto coin = b.Key("COIN", 1, KeyKind::Consumable);
        std::vector<Key> keys;
        for (int i = 0; i < 6; i++)
            keys.push_back(b.Key("KEY " + std::to_string(i), 1));
        b.Item("HALL A", 1, hall);
        b.Item("HALL B", 1, hall);
        if (extraSlot)
            b.Item("HALL EXTRA", 1, hall);
        Node prev = hall;
        for (int i = 0; i < 6; i++)
        {
            auto room = b.Room("ROOM " + std::to_string(i));
            b.Item("ROOM " + std::to_string(i) + " A", 1, room);
            b.Item("ROOM " + std::to_string(i) + " B", 1, room);
            // even rooms off the hall, odd ones off the room before; every third door also takes a coin
            if (i % 3 == 2)
                b.Door(i % 2 ? prev : hall, room, keys[i], coin);
            else
                b.Door(i % 2 ? prev : hall, room, keys[i]);
            prev = room;
        }
        if (closet)
        {
            auto c = b.Room("CLOSET");
            b.Door(hall, c);
            b.Item("CLOSET SLOT", 2, c);
        }
        return b.ToGraph();
    }

    // Placements by label: slot label -> key label, comparable across graphs whose ids differ.
    std::map<std::string, std::string> Placements(const Route& route)
    {
        std::map<std::string, std::string> result;
        for (const auto& kv : route.ItemToKey.Items())
            result[route.Graph->GetNode(kv.first).Label] = route.Graph->GetKey(kv.second).Label;
        return result;
    }
}

TEST(Rng_GoldenValues)
{
    ASSERT_EQ(0xE220A8397B1DCDAFull, Rng(0).Next64(), "SplitMix64 reference: first output for state 0");
    ASSERT_TRUE(HashName(1, {"a", "bc"}) != HashName(1, {"ab", "c"}), "parts are separated");
    ASSERT_TRUE(HashName(1, {"x"}) != HashName(2, {"x"}), "the seed counts");
    ASSERT_TRUE(HashName(1, {"slot", 7}) == HashName(1, {"slot", "7"}), "integers hash as decimal text");

    Digest d;
    d.Put(HashName(0, {}));
    d.Put(HashName(42, {"door", "ROOM 1", "ROOM 2"}));
    Rng rng(12345, {"stream"});
    for (int i = 0; i < 16; i++)
        d.Put(rng.Next64());
    for (uint32_t n : {1u, 2u, 3u, 7u, 1000u, 0x80000001u})
        d.Put(rng.Below(n));
    AssertDigest(0x13F272FF65D58695ull, d, "rng");

    // -log2 in Q32: exact at powers of two, monotone between them
    ASSERT_EQ(1ull << 32, NegLog2Q32(1ull << 63), "");
    ASSERT_EQ(2ull << 32, NegLog2Q32(1ull << 62), "");
    ASSERT_EQ(64ull << 32, NegLog2Q32(1), "");
    ASSERT_EQ(0ull, NegLog2Q32(UINT64_MAX) >> 20, "-log2 of almost 1 is almost 0");
    uint64_t last = UINT64_MAX;
    for (uint64_t u = 1ull << 40; u < (1ull << 41); u += 1ull << 33)
    {
        uint64_t v = NegLog2Q32(u);
        ASSERT_TRUE(v < last, "monotone");
        last = v;
    }
}

// Weighted picks by an exponential race pick in proportion to the weights (and do so identically everywhere).
TEST(Rng_ExpRaceProportional)
{
    const uint32_t weights[] = {1, 2, 3, 4};
    int wins[4] = {};
    for (int trial = 0; trial < 20000; trial++)
    {
        int best = 0;
        ExpRaceKey bestKey{};
        for (int c = 0; c < 4; c++)
        {
            auto k = ExpRace(7, {"pick", trial, "cand", c}, weights[c]);
            if (c == 0 || ExpRaceLess(k, bestKey))
            {
                best = c;
                bestKey = k;
            }
        }
        wins[best]++;
    }
    for (int c = 0; c < 4; c++)
    {
        int expected = 20000 * (int)weights[c] / 10;
        ASSERT_TRUE(wins[c] > expected * 9 / 10 && wins[c] < expected * 11 / 10,
                    "candidate " + std::to_string(c) + " won " + std::to_string(wins[c]) + ", expected about " + std::to_string(expected));
    }
    Digest d;
    for (int w : wins)
        d.Put((uint64_t)w);
    AssertDigest(0x2C9BD83EDDA46B27ull, d, "exp race");
}

// Fixed graphs + seeds -> fixed routes, on every platform.
TEST(Route_GoldenDigests)
{
    Digest sample;
    auto g = BuildSample(false, false, false);
    for (int seed = 0; seed < 50; seed++)
        PutRoute(sample, g->GenerateRoute(seed));
    AssertDigest(0x38777FC12312202Bull, sample, "sample graph seeds 0..49");

    Digest re2;
    auto r2 = LoadRe2LeonA();
    for (int seed = 0; seed < 3; seed++)
        PutRoute(re2, r2->GenerateRoute(seed));
    AssertDigest(0x6C9D5EB297841C66ull, re2, "re2 LEON A seeds 0..2");

    Digest re9;
    auto r9 = LoadRe9MultiConsume();
    for (int seed = 5609; seed < 5609 + 20; seed++)
        PutRoute(re9, r9->GenerateRoute(seed));
    AssertDigest(0x4BFEF80E80BFBC45ull, re9, "re9 multiconsume seeds 5609..5628");
}

// Locality: an unconnected room (which renumbers every later node and key), or a room whose only slot no key fits,
// changes no placement and no outcome. (C#: both reshuffle everything, the shuffles draw from one stream.)
TEST(Route_LocalityUnrelatedNodes)
{
    auto base = BuildSample(false, false, false);
    auto island = BuildSample(true, false, false);
    auto closet = BuildSample(false, true, false);
    for (int seed = 0; seed < Retries; seed++)
    {
        auto a = base->GenerateRoute(seed);
        auto b = island->GenerateRoute(seed);
        auto c = closet->GenerateRoute(seed);
        ASSERT_TRUE(a.AllNodesVisited, "seed " + std::to_string(seed));
        ASSERT_TRUE(Placements(a) == Placements(b), "island moved a key, seed " + std::to_string(seed));
        ASSERT_TRUE(Placements(a) == Placements(c), "closet moved a key, seed " + std::to_string(seed));
        ASSERT_EQ(a.AllNodesVisited, b.AllNodesVisited, "");
        ASSERT_EQ(a.AllNodesVisited, c.AllNodesVisited, "");
    }
}

// Proportionality: one more slot every key fits moves only the keys that now prefer it (and, as keys are placed
// one after another, the keys that then take the slots those leave free: allowed knock-on effects within key
// routing). Where no key ends up in the new slot, nothing moves at all.
TEST(Route_ProportionalExtraSlot)
{
    auto base = BuildSample(false, false, false);
    auto extra = BuildSample(false, false, true);
    int moved = 0, total = 0, unchosen = 0, unchosenMoved = 0;
    for (int seed = 0; seed < Retries; seed++)
    {
        auto a = Placements(base->GenerateRoute(seed));
        auto b = Placements(extra->GenerateRoute(seed));
        int m = 0;
        for (const auto& kv : a)
        {
            auto it = b.find(kv.first);
            if (it == b.end() || it->second != kv.second)
                m++;
        }
        moved += m;
        total += (int)a.size();
        if (!b.count("HALL EXTRA"))
        {
            unchosen++;
            unchosenMoved += m != 0;
        }
    }
    printf("      extra slot: %d of %d placements moved over %d seeds; in %d seeds no key took it, of which %d changed\n",
           moved, total, Retries, unchosen, unchosenMoved);
    ASSERT_TRUE(unchosen > 0, "");
    ASSERT_EQ(0, unchosenMoved, "a slot no key takes must change nothing");
}
