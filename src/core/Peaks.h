#pragma once
// Multiresolution min/max pyramid for drawing. Built off the audio and GUI threads.
#include "Audio.h"

namespace aq
{
struct Peaks
{
    struct MinMax { float lo, hi; };
    static constexpr int kBase = 64, kStep = 8;
    std::vector<std::vector<std::vector<MinMax>>> level; // [level][channel][block]

    explicit Peaks (const Audio& a)
    {
        std::vector<std::vector<MinMax>> first;
        for (auto& c : a.ch)
        {
            std::vector<MinMax> v;
            for (size_t i = 0; i < c.size(); i += kBase)
            {
                MinMax m { c[i], c[i] };
                for (size_t k = i + 1; k < std::min (c.size(), i + kBase); ++k) { m.lo = std::min (m.lo, c[k]); m.hi = std::max (m.hi, c[k]); }
                v.push_back (m);
            }
            first.push_back (std::move (v));
        }
        level.push_back (std::move (first));
        for (int l = 0; l < 3; ++l)
        {
            std::vector<std::vector<MinMax>> next;
            for (auto& c : level.back())
            {
                std::vector<MinMax> v;
                for (size_t i = 0; i < c.size(); i += kStep)
                {
                    MinMax m = c[i];
                    for (size_t k = i + 1; k < std::min (c.size(), i + kStep); ++k) { m.lo = std::min (m.lo, c[k].lo); m.hi = std::max (m.hi, c[k].hi); }
                    v.push_back (m);
                }
                next.push_back (std::move (v));
            }
            level.push_back (std::move (next));
        }
    }

    // Exact min/max of samples [from, to): coarse blocks where they fit, raw samples at the edges.
    MinMax range (const Audio& a, int ch, Index from, Index to) const
    {
        const auto& x = a.ch[(size_t) ch];
        from = std::clamp<Index> (from, 0, (Index) x.size() - 1);
        to = std::clamp<Index> (to, from + 1, (Index) x.size());
        MinMax m { x[(size_t) from], x[(size_t) from] };
        Index i = from;
        while (i < to)
        {
            int used = -1; Index size = kBase;
            for (int l = 0; l < (int) level.size(); ++l, size *= kStep)
                if (i % size == 0 && i + size <= to) used = l; else break;
            if (used < 0) { m.lo = std::min (m.lo, x[(size_t) i]); m.hi = std::max (m.hi, x[(size_t) i]); ++i; continue; }
            Index s = kBase; for (int l = 0; l < used; ++l) s *= kStep;
            const auto& b = level[(size_t) used][(size_t) ch][(size_t) (i / s)];
            m.lo = std::min (m.lo, b.lo); m.hi = std::max (m.hi, b.hi);
            i += s;
        }
        return m;
    }
};
}
