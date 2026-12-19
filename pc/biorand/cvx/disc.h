// The game's disc, read through the host's reader (capi.h BrnRead): the game passes one over its own disc image (ISO
// or CHD, Android's imported image alike; host/brn.c), the tool one over pc_disc_* (tool/main.cpp). CheckDisc refuses
// any disc but NTSC-U Code: Veronica X and gives the identity that goes into mod.ini and the log.
#pragma once

#include "../capi.h"
#include "../core/gen_log.h"

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace brn
{
    struct DiscFailure : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    struct Disc
    {
        BrnRead Read = nullptr;
        void* Ctx = nullptr;
        int64_t Size(const char* name) const { return Read(Ctx, name, 0, nullptr, 0); }
        bool At(const char* name, int64_t off, void* buf, int64_t n) const { return Read(Ctx, name, off, buf, n) == n; }
    };

    struct DiscId
    {
        int64_t ExeSize = 0;
        uint64_t ExeHash = 0;          // SLUS_201.84's bytes
        uint64_t RoomTableHash = 0;    // RDX_LNK.AFS's entry table (where each room file lies, how long)
        int Rooms = 0;                 // its entries
    };

    uint64_t Hash64(const void* p, size_t n, uint64_t h = 0xCBF29CE484222325ull);   // FNV-1a 64 (finish with Mix64)
    DiscId CheckDisc(const Disc& d, GenLog& log);   // DiscFailure: not the disc, or unreadable
}
