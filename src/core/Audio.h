#pragma once
// Source audio and region model. No JUCE, no GUI.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace aq
{
using Index = long long; // same type as juce::int64 on every platform

enum class SampleKind { Int8, Int16, Int24, Int32, Float32, Lossy };

struct Audio
{
    double sampleRate = 44100.0;
    SampleKind kind = SampleKind::Float32;
    std::vector<std::vector<float>> ch;            // decoded samples, one vector per channel
    std::vector<std::vector<std::int32_t>> exact;  // left-justified copy, only for 32-bit integer sources

    int channels() const { return (int) ch.size(); }
    Index length() const { return ch.empty() ? 0 : (Index) ch.front().size(); }
    double seconds() const { return sampleRate > 0 ? (double) length() / sampleRate : 0.0; }
};

struct Region
{
    std::uint32_t id = 0;
    Index start = 0, end = 0;   // [start, end) in source samples
    Index onset = 0;            // detected attack; onset - start is the pre-roll
    Index body = 0;             // suggested end without tail padding; end - body is the tail
    float confidence = 0.0f;    // 0..1, meaningless when manual
    bool manual = false;        // created or edited by the user
    bool cutByNext = false;     // signal was still audible when the region ended
    std::string name;
    int midiNote = -1;          // trigger assignment only, never retunes
    int velLow = 1, velHigh = 127;
    float pitchHz = 0.0f;       // 0 = none found

    Index size() const { return end - start; }
};

inline void clampRegion (Region& r, Index length)
{
    r.start = std::clamp<Index> (r.start, 0, std::max<Index> (0, length - 1));
    r.end   = std::clamp<Index> (r.end, std::min<Index> (r.start + 1, length), length);
    r.onset = std::clamp<Index> (r.onset, r.start, r.end);
    r.body  = std::clamp<Index> (r.body, r.onset, r.end);
}

// Y[n,c] = X[n+s,c]. A plain copy, nothing else.
inline Audio slice (const Audio& src, Index start, Index end)
{
    start = std::clamp<Index> (start, 0, src.length());
    end = std::clamp<Index> (end, start, src.length());
    Audio out;
    out.sampleRate = src.sampleRate;
    out.kind = src.kind;
    for (auto& c : src.ch)    out.ch.emplace_back (c.begin() + start, c.begin() + end);
    for (auto& c : src.exact) out.exact.emplace_back (c.begin() + start, c.begin() + end);
    return out;
}
}
