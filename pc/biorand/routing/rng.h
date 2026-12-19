// Deterministic random numbers for the route finder (and any other BioRand stage that wants them).
//
// Integer only, so every platform, compiler and build type draws the same numbers: no floating point, no std::
// random engines or distributions, no clock, no hashing that depends on the process. A decision never draws from a
// shared stream that other decisions also pull from; it draws from its own stream, seeded by hash(seed, stable
// name), so adding, removing or reordering other decisions leaves it alone (REQUIREMENTS.md section 10):
//   Rng rng(seed, {"slot", key, item, attempt});   a stream for one decision
//   Priority(seed, {"door", from, to})              a per-entity random key: sort by it instead of shuffling
//   ExpRaceKey(...) / ExpRaceLess(...)             weighted picks by an exponential race, in fixed point
//
// The hash is FNV-1a 64 over the parts (each followed by a 0 byte, so ("ab","c") and ("a","bc") differ), seeded
// with the 64-bit seed, then the SplitMix64 finaliser. The stream is SplitMix64. Both are fixed here forever: a
// change alters every seed's output (the golden digests in tests/test_determinism.cpp catch it).
#pragma once

#include <cstdint>
#include <initializer_list>
#include <string>

namespace biorand::routing
{
    // One part of a stable name: a string or an integer (written in decimal, so 7 and "7" hash alike).
    struct NamePart
    {
        std::string Text;
        NamePart(const char* s) : Text(s) {}
        NamePart(std::string s) : Text(std::move(s)) {}
        NamePart(int v) : Text(std::to_string(v)) {}
        NamePart(long long v) : Text(std::to_string(v)) {}
        NamePart(unsigned v) : Text(std::to_string(v)) {}
    };

    inline uint64_t Mix64(uint64_t z)
    {
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

    // hash(seed, name): the seed of a decision's stream.
    inline uint64_t HashName(uint64_t seed, std::initializer_list<NamePart> name)
    {
        uint64_t h = 0xCBF29CE484222325ull ^ Mix64(seed);
        for (const auto& part : name)
        {
            for (unsigned char c : part.Text)
            {
                h ^= c;
                h *= 0x100000001B3ull;
            }
            h *= 0x100000001B3ull;   // the 0 byte after each part (h ^= 0 is a no-op)
        }
        return Mix64(h);
    }

    // A per-entity random key: order entities by it instead of shuffling a list. Equal keys (practically never) must
    // be broken by something stable, e.g. the entity's name.
    inline uint64_t Priority(uint64_t seed, std::initializer_list<NamePart> name) { return HashName(seed, name); }

    // A decision's own stream (SplitMix64).
    class Rng
    {
    public:
        explicit Rng(uint64_t state) : _state(state) {}
        Rng(uint64_t seed, std::initializer_list<NamePart> name) : _state(HashName(seed, name)) {}

        uint64_t Next64()
        {
            _state += 0x9E3779B97F4A7C15ull;
            return Mix64(_state);
        }

        // Uniform in [0, n), n > 0, without modulo bias (rejection of the incomplete top range).
        uint32_t Below(uint32_t n)
        {
            const uint64_t limit = UINT64_MAX - UINT64_MAX % n;
            uint64_t x;
            do
                x = Next64();
            while (x >= limit);
            return (uint32_t)(x % n);
        }

    private:
        uint64_t _state;
    };

    // -log2(u / 2^64) for u in [1, 2^64) in Q32 fixed point (32 fractional bits), exactly the same on every machine:
    // the integer part from the highest set bit, the fraction by repeated squaring of the mantissa.
    inline uint64_t NegLog2Q32(uint64_t u)
    {
        if (u == 0)
            u = 1;
        int msb = 63;
        while (!(u >> msb))
            msb--;
        // mantissa in [1, 2) as Q31 in a 64-bit word
        uint64_t x = msb >= 31 ? u >> (msb - 31) : u << (31 - msb);
        uint64_t frac = 0;
        for (int i = 0; i < 32; i++)
        {
            x = (x * x) >> 31;   // x < 2^33 after the squaring's shift, x * x < 2^64 before it
            frac <<= 1;
            if (x >= (2ull << 31))
            {
                frac |= 1;
                x >>= 1;
            }
        }
        // log2(u) = msb + frac / 2^32; -log2(u / 2^64) = 64 - log2(u)
        return ((uint64_t)(64 - msb) << 32) - frac;
    }

    // Weighted pick by an exponential race: each candidate draws E = -log2(U) from its own stream (U uniform) and
    // runs E / weight; the fastest wins, which picks a candidate with probability weight / sum(weights). The base of
    // the logarithm does not matter (it scales every time alike). Adding, removing or reweighting one candidate
    // changes the pick only if that candidate now wins or was the winner: candidates do not share a stream.
    struct ExpRaceKey
    {
        uint64_t Time;     // -log2(U) in Q32, at most 64 << 32
        uint32_t Weight;   // > 0 and < 2^24, so Time * Weight fits in 64 bits
    };

    inline ExpRaceKey ExpRace(uint64_t seed, std::initializer_list<NamePart> name, uint32_t weight)
    {
        return {NegLog2Q32(HashName(seed, name)), weight};
    }

    // a runs faster than b: a.Time / a.Weight < b.Time / b.Weight, cross-multiplied in integers.
    inline bool ExpRaceLess(const ExpRaceKey& a, const ExpRaceKey& b)
    {
        return a.Time * b.Weight < b.Time * a.Weight;
    }
}
