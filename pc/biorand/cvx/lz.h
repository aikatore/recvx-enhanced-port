// The room files' compression (docs/modding/ROOM_FORMAT.md "Compression", decomp expand.c Expand; the game's reader
// is pc_prs_expand): LZ with 8-bit descriptor fields read LSB first, a field fetched when its first bit is needed.
//   1           a literal byte
//   0 0 a b  o  a copy of 2a + b + 2 bytes (2..5) from o - 256 back
//   0 1  w      w (u16 LE) = 0: the end; else from (w >> 3) - 8192 back, (w & 7) + 2 bytes (3..9), or with w & 7 = 0 a
//               further byte n: n + 1 bytes
// Two encoders:
//  - LzSplice: a room whose bytes changed in place (item records, script operands) is the disc's own stream again, token
//    for token, except where a token's output or its copy's source holds a changed byte: that token becomes literals.
//    Fast (no search) and the size of the disc's file; with nothing changed it gives the disc's bytes back.
//  - LzCompress: a greedy encoder (hash chains, window 8191, length up to 256; pc/tools/rdx.py compress), for a room
//    whose size changed (the start inventory's block in room 0/0); 4..6 % above the disc's size.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace brn
{
    void LzCompress(const uint8_t* d, size_t n, std::vector<uint8_t>& out);
    // packed: the disc's stream of old (n bytes expanded); neu: the new bytes, n of them. false: packed is broken (it does
    // not expand to old)
    bool LzSplice(const uint8_t* packed, size_t pn, const uint8_t* old, const uint8_t* neu, size_t n, std::vector<uint8_t>& out);
}
