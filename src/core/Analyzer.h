#pragma once
#include "Audio.h"
#include <atomic>

namespace aq
{
enum class Mode { Transient = 0, Musical = 1, Texture = 2 };

struct Settings
{
    Mode mode = Mode::Transient;
    float sensitivity = 0.5f;     // 0..1, higher finds more events
    float minSpacingMs = 0.0f;    // 0 = mode default
    float thresholdWindowMs = 200.0f;
    int fftSize = 0;              // 0 = mode default, else power of two
    bool vibratoFilter = true;    // spectral max filter before flux
    float preRollMs = 1.0f;
    float tailPadMs = 20.0f;
    bool trimSilence = true;
    float silenceDb = -60.0f;     // tail ends below peak + silenceDb
    float holdMs = 80.0f;
    bool detectPitch = true;
    int analysisChannel = -1;     // -1 = all channels
};

struct Analysis
{
    std::vector<Region> regions;
    std::vector<Index> weak;      // candidates under threshold or inside min spacing
    std::vector<float> novelty;   // detection function, one value per hop
    std::vector<float> threshold; // adaptive threshold, one value per hop
    int hop = 0, fftSize = 0;
    float noiseFloorDb = -120.0f, peakDb = -120.0f;
    double elapsedMs = 0.0;
    bool cancelled = false;
};

// Deterministic: the same audio and settings always give the same result.
Analysis analyze (const Audio&, const Settings&, const std::atomic<bool>* cancel = nullptr);

// Peak and noise floor in dBFS, from 10 ms blocks.
void measureLevels (const Audio&, const Settings&, float& peakDb, float& noiseFloorDb);

// Tail estimate for a region that starts at onset and may not pass limit.
void findEnd (const Audio&, const Settings&, float noiseFloorDb, float peakDb,
              Index onset, Index limit, Index& body, Index& end, bool& cutByNext);

// YIN pitch estimate. Returns 0 when the material is not clearly periodic.
float detectPitchHz (const Audio&, Index start, Index end);

int hzToMidi (float hz);
std::string midiName (int note); // middle C (60) = C3
}
