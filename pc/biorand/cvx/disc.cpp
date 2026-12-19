#include "disc.h"

#include "../core/rng.h"
#include "pc_parse.h"

namespace brn
{
    uint64_t Hash64(const void* p, size_t n, uint64_t h)
    {
        const unsigned char* b = (const unsigned char*)p;
        while (n--)
        {
            h ^= *b++;
            h *= 0x100000001B3ull;
        }
        return h;
    }

    DiscId CheckDisc(const Disc& d, GenLog& log)
    {
        DiscId id;
        std::vector<uint8_t> exe, table(8);
        id.ExeSize = d.Size("SLUS_201.84");
        if (id.ExeSize <= 0 || id.ExeSize > (64 << 20))
            throw DiscFailure("This is not the NTSC-U disc of Code: Veronica X (no SLUS_201.84).");
        exe.resize((size_t)id.ExeSize);
        if (!d.At("SLUS_201.84", 0, exe.data(), id.ExeSize))
            throw DiscFailure("The disc image cannot be read (SLUS_201.84).");
        id.ExeHash = Mix64(Hash64(exe.data(), exe.size()));

        // the room archive's table (pc_parse.h: "AFS", count, count x (offset, size)), checked against its size
        int64_t afs = d.Size("RDX_LNK.AFS");
        int n = afs > 8 && d.At("RDX_LNK.AFS", 0, table.data(), 8) ? pc_afs_count(table.data(), (uint64_t)afs) : -1;
        if (n <= 0)
            throw DiscFailure("The disc's room archive RDX_LNK.AFS is missing or broken.");
        table.resize(8 + (size_t)n * 8);
        if (!d.At("RDX_LNK.AFS", 0, table.data(), (int64_t)table.size()))
            throw DiscFailure("The disc image cannot be read (RDX_LNK.AFS).");
        for (int i = 0; i < n; i++)
        {
            uint32_t off, len;
            if (!pc_afs_entry(table.data(), (uint32_t)i, (uint64_t)afs, &off, &len))
                throw DiscFailure("The disc's room archive RDX_LNK.AFS is broken (entry " + std::to_string(i) + ").");
        }
        id.Rooms = n;
        id.RoomTableHash = Mix64(Hash64(table.data(), table.size()));
        log.Linef("disc: SLUS_201.84 %lld bytes, hash %016llx; RDX_LNK.AFS %lld bytes, %d entries, table hash %016llx",
                  (long long)id.ExeSize, (unsigned long long)id.ExeHash, (long long)afs, n, (unsigned long long)id.RoomTableHash);
        return id;
    }
}
