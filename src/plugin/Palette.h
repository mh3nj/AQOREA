#pragma once
// Theme colours, derived from the AQOREA logo families. Plain numbers so that
// contrast can be tested without the GUI.
#include <cstdint>

namespace aq
{
struct Palette
{
    const char* name;
    std::uint32_t bg, surface, raised, line, text, muted, accent, onAccent, wave;
};

constexpr int kThemes = 6;
constexpr Palette kPalettes[kThemes] = {
    //  name           bg        surface   raised    line      text      muted     accent    onAccent  wave
    { "Coral Plum",  0x25232B, 0x2B2932, 0x35323E, 0x444150, 0xEDE7DE, 0xABA5B1, 0xD95743, 0x17151B, 0x938D9C },
    { "Analog Amber",0x292630, 0x302D37, 0x3A3642, 0x494453, 0xEDE7DE, 0xACA6B2, 0xC8922F, 0x1A1710, 0x948E9C },
    { "Deep Teal",   0x202B2C, 0x263233, 0x2F3D3E, 0x3D4E4F, 0xE8ECE7, 0x9FB0AE, 0x4FA39F, 0x0E1C1C, 0x84999A },
    { "Night Violet",0x292637, 0x302D40, 0x3A364D, 0x49445F, 0xEBE8F0, 0xADA8C0, 0x988ED0, 0x17142A, 0x948FAC },
    { "Moss",        0x2A2F25, 0x31372B, 0x3B4234, 0x4A5241, 0xECEBDF, 0xACB29F, 0x99AF5D, 0x171B0E, 0x939A84 },
    { "Warm Ivory",  0xF3EEE6, 0xEBE5DA, 0xFBF8F3, 0xD3CBBE, 0x25232B, 0x625D69, 0xB5412E, 0xFFF9F2, 0x6D6775 },
};
}
