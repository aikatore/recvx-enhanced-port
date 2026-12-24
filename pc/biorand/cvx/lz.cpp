#include "lz.h"

#include <algorithm>
#include <cstring>

namespace brn
{
    namespace
    {
        // A field's byte gets its place when its first bit is written, where the decoder fetches it; the data bytes of the
        // tokens follow it (rdx.py compress's put/flush).
        struct Writer
        {
            std::vector<uint8_t>& out;
            size_t slot = 0;
            unsigned field = 0;
            int bits = 8;

            void Bit(int b)
            {
                if (bits == 8)
                {
                    if (!out.empty())
                        out[slot] = (uint8_t)field;
                    slot = out.size();
                    out.push_back(0);
                    field = 0;
                    bits = 0;
                }
                field |= (unsigned)b << bits++;
            }
            void Literal(uint8_t c)
            {
                Bit(1);
                out.push_back(c);
            }
            void Short(int len, int off)   // 2..5 bytes, 1..256 back
            {
                Bit(0), Bit(0), Bit((len - 2) >> 1), Bit((len - 2) & 1);
                out.push_back((uint8_t)(0x100 - off));
            }
            void Long(int w, int ext)   // w, and a length byte when w & 7 = 0 (ext >= 0)
            {
                Bit(0), Bit(1);
                out.push_back((uint8_t)w), out.push_back((uint8_t)(w >> 8));
                if (ext >= 0)
                    out.push_back((uint8_t)ext);
            }
            void Copy(int len, int off)   // the shortest form (len 3..256, off 1..8191; len 2 only off <= 256)
            {
                if (len <= 5 && off <= 256)
                    Short(len, off);
                else if (len <= 9)
                    Long((0x2000 - off) << 3 | (len - 2), -1);
                else
                    Long((0x2000 - off) << 3, len - 1);
            }
            void End()
            {
                Long(0, -1);
                out[slot] = (uint8_t)field;
            }
        };

        struct Reader
        {
            const uint8_t* s;
            size_t n, p = 1;
            unsigned field;
            int left = 9;
            bool bad = false;
            Reader(const uint8_t* s_, size_t n_) : s(s_), n(n_), field(n_ ? s_[0] : 0) { bad = !n_; }
            int Bit()
            {
                if (--left == 0)
                {
                    field = Byte();
                    left = 8;
                }
                int b = field & 1;
                field >>= 1;
                return b;
            }
            int Byte()
            {
                if (p >= n)
                {
                    bad = true;
                    return 0;
                }
                return s[p++];
            }
        };
    }

    void LzCompress(const uint8_t* d, size_t n, std::vector<uint8_t>& out)
    {
        enum { Window = 8191, Tries = 32, Max = 256 };
        out.clear();
        Writer w{out};
        std::vector<int32_t> head(1 << 16, -1), prev(Window + 1, -1);
        auto hash = [&](size_t i) { return (unsigned)((d[i] << 8 ^ d[i + 1] << 4 ^ d[i + 2]) * 2654435761u) >> 16; };
        size_t i = 0;
        while (i < n)
        {
            int best = 0, boff = 0;
            if (i + 3 <= n)
            {
                int lim = (int)std::min<size_t>(Max, n - i), tries = 0;
                for (int32_t j = head[hash(i)]; j >= 0 && i - (size_t)j <= Window && tries < Tries; j = prev[j & Window], tries++)
                {
                    // (only a longer match counts, so its byte at best must fit too: most candidates end here; best < lim)
                    if (d[j + best] != d[i + best] || memcmp(d + j, d + i, 3))
                        continue;
                    int m = 3;
                    while (m + 8 <= lim && !memcmp(d + j + m, d + i + m, 8))
                        m += 8;
                    while (m < lim && d[j + m] == d[i + m])
                        m++;
                    if (m > best)
                    {
                        best = m, boff = (int)(i - (size_t)j);
                        if (m == lim)
                            break;
                    }
                }
            }
            size_t step = best >= 3 ? (size_t)best : 1;
            if (best >= 3)
                w.Copy(best, boff);
            else
                w.Literal(d[i]);
            for (size_t k = i; k < i + step && k + 3 <= n; k++)
            {
                unsigned h = hash(k);
                prev[k & Window] = head[h];
                head[h] = (int32_t)k;
            }
            i += step;
        }
        w.End();
    }

    bool LzSplice(const uint8_t* packed, size_t pn, const uint8_t* old, const uint8_t* neu, size_t n, std::vector<uint8_t>& out)
    {
        std::vector<size_t> changed;
        for (size_t i = 0; i < n; i++)
            if (old[i] != neu[i])
                changed.push_back(i);
        changed.push_back(SIZE_MAX);
        size_t next = 0;   // the first changed byte at or after pos (they are few: a copy's source seldom reaches back to one)
        out.clear();
        Writer w{out};
        Reader r(packed, pn);
        size_t pos = 0;
        for (;;)
        {
            size_t len, off;
            int a = -1, b = 0, word = -1, ext = -1;
            if (r.Bit())
            {
                int c = r.Byte();
                if (r.bad || pos >= n || old[pos] != c)
                    return false;
                w.Literal(neu[pos++]);
                continue;
            }
            if (!r.Bit())
            {
                a = r.Bit(), b = r.Bit();
                off = 0x100 - (size_t)r.Byte();
                len = (size_t)(2 * a + b + 2);
            }
            else
            {
                word = r.Byte();
                word |= r.Byte() << 8;
                if (!word)
                    break;
                off = 0x2000 - ((size_t)word >> 3);
                len = word & 7 ? (size_t)(word & 7) + 2 : (size_t)(ext = r.Byte()) + 1;
            }
            if (r.bad || off > pos || len > n - pos)
                return false;
            for (size_t k = 0; k < len; k++)   // (the disc's stream is checked as it is read: it must give old)
                if (old[pos + k] != old[pos + k - off])
                    return false;
            while (changed[next] < pos)
                next++;
            if (changed[next] < pos + len ||
                (next && changed[next - 1] >= pos - off && *std::lower_bound(changed.begin(), changed.end(), pos - off) < pos - off + len))
                for (size_t k = 0; k < len; k++)
                    w.Literal(neu[pos + k]);
            else if (a >= 0)
                w.Short((int)len, (int)off);
            else
                w.Long(word, ext);
            pos += len;
        }
        if (r.bad || pos != n)
            return false;
        w.End();
        return true;
    }
}
