#pragma once
// Small WAV writer with exact, documented sample conversion. No dither, no gain.
#include "Audio.h"
#include <cmath>
#include <cstring>

namespace aq
{
// Values are stored in projects: add new ones at the end only.
enum class WavFormat { Int16 = 0, Int24 = 1, Int32 = 2, Float32 = 3, UInt8 = 4 };

inline WavFormat matchSource (SampleKind k)
{
    switch (k)
    {
        case SampleKind::Int8:  return WavFormat::UInt8;
        case SampleKind::Int16: return WavFormat::Int16;
        case SampleKind::Int24: return WavFormat::Int24;
        case SampleKind::Int32: return WavFormat::Int32;
        case SampleKind::Float32:
        case SampleKind::Lossy: break;
    }
    return WavFormat::Float32;
}

inline std::int32_t quantize (float v, double scale)
{
    const double x = std::nearbyint ((double) v * scale);
    return (std::int32_t) std::clamp (x, -scale, scale - 1.0);
}

inline std::vector<std::uint8_t> encodeWav (const Audio& a, WavFormat fmt, Index start, Index end)
{
    start = std::clamp<Index> (start, 0, a.length());
    end = std::clamp<Index> (end, start, a.length());
    const int ch = a.channels();
    const int bytes = fmt == WavFormat::UInt8 ? 1 : fmt == WavFormat::Int16 ? 2 : fmt == WavFormat::Int24 ? 3 : 4;
    const bool isFloat = fmt == WavFormat::Float32;
    const bool extensible = ch > 2;
    const std::uint64_t dataSize = (std::uint64_t) (end - start) * (std::uint64_t) ch * (std::uint64_t) bytes;
    std::vector<std::uint8_t> out;
    if (ch == 0 || dataSize > 0xfff00000ull) return out; // over the RIFF limit

    out.reserve ((size_t) dataSize + 80);
    auto tag = [&] (const char* t) { out.insert (out.end(), t, t + 4); };
    auto u16 = [&] (std::uint32_t v) { out.push_back ((std::uint8_t) v); out.push_back ((std::uint8_t) (v >> 8)); };
    auto u32 = [&] (std::uint32_t v) { u16 (v & 0xffff); u16 (v >> 16); };

    const std::uint32_t fmtSize = extensible ? 40u : (isFloat ? 18u : 16u);
    const std::uint32_t factSize = isFloat ? 12u : 0u;
    tag ("RIFF");
    u32 ((std::uint32_t) (4 + 8 + fmtSize + factSize + 8 + dataSize + (dataSize & 1)));
    tag ("WAVE");
    tag ("fmt ");
    u32 (fmtSize);
    u16 (extensible ? 0xfffeu : (isFloat ? 3u : 1u));
    u16 ((std::uint32_t) ch);
    u32 ((std::uint32_t) std::llround (a.sampleRate));
    u32 ((std::uint32_t) std::llround (a.sampleRate) * (std::uint32_t) (ch * bytes));
    u16 ((std::uint32_t) (ch * bytes));
    u16 ((std::uint32_t) (bytes * 8));
    if (extensible)
    {
        u16 (22); u16 ((std::uint32_t) (bytes * 8)); u32 (0); // no speaker mask: channel order is kept as is
        u16 (isFloat ? 3u : 1u);
        const std::uint8_t guid[] = { 0,0,0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71 };
        out.insert (out.end(), guid, guid + sizeof (guid));
    }
    else if (isFloat) u16 (0);
    if (isFloat) { tag ("fact"); u32 (4); u32 ((std::uint32_t) (end - start)); }
    tag ("data");
    u32 ((std::uint32_t) dataSize);

    for (Index i = start; i < end; ++i)
        for (int c = 0; c < ch; ++c)
        {
            const float v = a.ch[(size_t) c][(size_t) i];
            if (isFloat) { std::uint32_t bits; std::memcpy (&bits, &v, 4); u32 (bits); }
            else if (fmt == WavFormat::UInt8) out.push_back ((std::uint8_t) (quantize (v, 128.0) + 128)); // 8-bit WAV is unsigned
            else if (fmt == WavFormat::Int16) u16 ((std::uint32_t) quantize (v, 32768.0) & 0xffff);
            else if (fmt == WavFormat::Int24)
            {
                const auto q = (std::uint32_t) quantize (v, 8388608.0);
                u16 (q & 0xffff); out.push_back ((std::uint8_t) (q >> 16));
            }
            else
                u32 ((std::uint32_t) (a.exact.empty() ? quantize (v, 2147483648.0) : a.exact[(size_t) c][(size_t) i]));
        }
    if (dataSize & 1) out.push_back (0);
    return out;
}
}
