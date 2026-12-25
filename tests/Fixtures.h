#pragma once
// Synthetic test material with known event positions. These are stand-ins with
// controlled properties, not recordings of real instruments.
#include "Audio.h"
#include <cmath>
#include <functional>
#include <random>

namespace fx
{
using aq::Index;
constexpr double kTau = 6.283185307179586;

struct Fixture
{
    std::string name;
    aq::Audio audio;
    std::vector<Index> truth;
    int mode = 0;
    double tolMs = 20;
    // Regression limits for Auto mode, as measured. Lower is always allowed.
    int autoMissed = 0, autoExtra = 0;
};

struct Builder
{
    aq::Audio a;
    std::vector<Index> truth;
    std::mt19937 rng;

    Builder (double seconds, double sr = 48000, int channels = 2, unsigned seed = 1) : rng (seed)
    {
        a.sampleRate = sr;
        a.ch.assign ((size_t) channels, std::vector<float> ((size_t) (seconds * sr), 0.0f));
    }
    float noise() { return (float) ((double) rng() / 2147483648.0 - 1.0); }

    void add (double at, double dur, const std::function<float (double)>& fn, bool mark = true)
    {
        const Index s = (Index) (at * a.sampleRate);
        const Index n = (Index) (dur * a.sampleRate);
        if (mark) truth.push_back (s);
        for (Index i = 0; i < n && s + i < a.length(); ++i)
        {
            const float v = fn ((double) i / a.sampleRate);
            for (size_t c = 0; c < a.ch.size(); ++c) a.ch[c][(size_t) (s + i)] += v * (c == 0 ? 1.0f : 0.8f);
        }
    }
    void floorNoise (float g) { for (auto& c : a.ch) for (auto& v : c) v += g * noise(); }
    void gain (float g) { for (auto& c : a.ch) for (auto& v : c) v *= g; }

    void kick (double at, float g = 0.8f)
    {
        add (at, 0.45, [g] (double t) { return g * (float) (std::sin (kTau * (50 * t + 4.0 * (1 - std::exp (-t * 30)))) * std::exp (-t * 9)); });
    }
    void snare (double at, float g = 0.6f)
    {
        add (at, 0.3, [this, g] (double t) { return g * (float) ((0.6 * noise() + 0.4 * std::sin (kTau * 190 * t)) * std::exp (-t * 18)); });
    }
    void hat (double at, double decay, double dur, float g = 0.3f)
    {
        float last = 0;
        add (at, dur, [this, g, decay, last] (double t) mutable { const float n = noise(); const float hp = n - last; last = n; return g * hp * (float) std::exp (-t * decay); });
    }
    // Three short bursts about 10 ms apart, then a short noisy tail: one event.
    void clap (double at, float g = 0.5f, bool mark = true)
    {
        float last = 0;
        add (at, 0.28, [this, g, last] (double t) mutable
        {
            const float n = noise(); const float bp = 0.7f * (n - last) + 0.3f * n; last = n;
            const double burst = t < 0.030 ? std::exp (-std::fmod (t, 0.010) * 420) : 0.8 * std::exp (-(t - 0.030) * 22);
            return g * bp * (float) burst;
        }, mark);
    }
    void cymbal (double at, float g = 0.35f)
    {
        float last = 0;
        add (at, 1.8, [this, g, last] (double t) mutable
        {
            const float n = noise(); const float hp = n - last; last = n;
            const double ring = std::sin (kTau * 3170 * t) + std::sin (kTau * 4831 * t) + std::sin (kTau * 6203 * t);
            return g * (float) ((0.7 * hp + 0.12 * ring) * std::exp (-t * 3.0));
        });
    }
    void note (double at, double dur, double hz, double decay, double attack = 0.002, float g = 0.4f, bool mark = true)
    {
        add (at, dur, [=] (double t)
        {
            double v = 0;
            for (int h = 1; h <= 5; ++h) v += std::sin (kTau * hz * h * t) / (h * h) * std::exp (-t * decay * h);
            const double env = std::min (1.0, t / attack) * std::min (1.0, (dur - t) / 0.02);
            return g * (float) (v * env);
        }, mark);
    }
};

inline Fixture make (const std::string& name, Builder& b, int mode, double tolMs = 20)
{
    Fixture f; f.name = name; f.audio = std::move (b.a); f.truth = b.truth; f.mode = mode; f.tolMs = tolMs; return f;
}

inline std::vector<Fixture> all()
{
    std::vector<Fixture> out;
    { Builder b (1.5); b.kick (0.2); out.push_back (make ("01 isolated kick", b, 0)); }
    { Builder b (4.2); for (int i = 0; i < 8; ++i) b.kick (0.1 + i * 0.5); out.push_back (make ("02 kick loop", b, 0)); }
    { Builder b (4.2); for (int i = 0; i < 8; ++i) { if (i % 2) b.clap (0.1 + i * 0.5); else b.snare (0.1 + i * 0.5); } out.push_back (make ("03 snare and clap loop", b, 0)); }
    { Builder b (2.4); for (int i = 0; i < 16; ++i) b.hat (0.1 + i * 0.125, 120, 0.06); out.push_back (make ("04 closed hats", b, 0)); }
    { Builder b (4.0); for (int i = 0; i < 4; ++i) b.hat (0.2 + i * 0.9, 5, 0.8); out.push_back (make ("05 open hats", b, 0)); }
    { Builder b (3.0); for (int i = 0; i < 10; ++i) { float last = 0; b.add (0.15 + i * 0.25, 0.12, [&b, last] (double t) mutable { const float n = b.noise(); const float hp = n - last; last = n; return 0.25f * hp * (float) (std::min (1.0, t / 0.03) * std::exp (-std::max (0.0, t - 0.03) * 45)); }); } out.push_back (make ("06 shaker (30 ms attack)", b, 0, 35)); }
    { Builder b (3.0); b.note (0.2, 2.5, 261.63, 1.5); out.push_back (make ("07 piano single note", b, 1)); }
    { Builder b (5.0); for (int i = 0; i < 5; ++i) b.note (0.2 + i * 0.9, 0.85, 261.63, 2.5); out.push_back (make ("08 repeated piano note", b, 1)); }
    { Builder b (6.0); for (int i = 0; i < 3; ++i) { const double t = 0.2 + i * 1.8; b.note (t, 1.6, 261.63, 1.5, 0.002, 0.25f); b.note (t, 1.6, 329.63, 1.5, 0.002, 0.25f, false); b.note (t, 1.6, 392.0, 1.5, 0.002, 0.25f, false); } out.push_back (make ("09 piano chords", b, 1)); }
    { Builder b (3.5); const double f[] = { 196, 247, 294, 392, 330, 294 }; for (int i = 0; i < 6; ++i) b.note (0.2 + i * 0.5, 0.45, f[i], 7); out.push_back (make ("10 guitar plucks", b, 1)); }
    { Builder b (7.0); b.note (0.2, 3.0, 220, 0.5); b.note (3.6, 3.0, 277.18, 0.5); out.push_back (make ("11 sustained guitar", b, 1)); }
    { Builder b (4.5); const double f[] = { 55, 65.4, 73.4, 82.4 }; for (int i = 0; i < 4; ++i) b.note (0.2 + i * 1.0, 0.8, f[i], 1.2, 0.005, 0.6f); out.push_back (make ("12 bass", b, 1, 30)); }
    { Builder b (3.0); for (int i = 0; i < 8; ++i) b.note (0.1 + i * 0.3, 0.2, 440 * std::pow (2.0, (i % 5) / 12.0), 10); out.push_back (make ("13 synth plucks", b, 0)); }
    { Builder b (9.0); b.note (0.3, 3.5, 220, 0.05, 0.8, 0.35f); b.note (4.8, 3.5, 330, 0.05, 0.8, 0.35f); out.push_back (make ("14 synth pads (0.8 s attack)", b, 2, 400)); }
    { Builder b (5.0); for (int i = 0; i < 3; ++i) b.add (0.3 + i * 1.5, 0.9, [] (double t) { const double ph = kTau * 180 * t + 3.0 * std::sin (kTau * 5.5 * t); return 0.3f * (float) ((std::sin (ph) + 0.5 * std::sin (2 * ph) + 0.3 * std::sin (3 * ph)) * std::min (1.0, t / 0.06) * std::min (1.0, (0.9 - t) / 0.1)); }); out.push_back (make ("15 vocal-like vibrato phrases", b, 2, 80)); }
    { Builder b (6.0); float lp = 0; b.add (0.0, 6.0, [&b, &lp] (double t) { lp += 0.02f * (b.noise() - lp); return lp * (float) (1.2 + 0.4 * std::sin (kTau * 0.3 * t)); }); out.push_back (make ("16 ambient texture (one region)", b, 2, 200)); }
    { Builder b (3.0); b.note (0.2, 2.5, 196, 0.8); b.snare (0.9); b.kick (1.4); out.push_back (make ("17 overlapping events", b, 0, 30)); }
    { Builder b (4.2); for (int i = 0; i < 8; ++i) b.kick (0.1 + i * 0.5); b.gain (0.002f); out.push_back (make ("18 very quiet (-56 dBFS)", b, 0)); }
    { Builder b (4.2); for (int i = 0; i < 8; ++i) b.snare (0.1 + i * 0.5, 1.6f); for (auto& c : b.a.ch) for (auto& v : c) v = std::clamp (v, -1.0f, 1.0f); out.push_back (make ("19 loud, clipped", b, 0)); }
    { Builder b (4.2); for (int i = 0; i < 8; ++i) b.snare (0.1 + i * 0.5); b.floorNoise (0.01f); out.push_back (make ("20 noisy (-40 dBFS floor)", b, 0, 25)); }
    { Builder b (5.0); for (int i = 0; i < 2; ++i) b.cymbal (0.3 + i * 2.3); out.push_back (make ("21 cymbal crashes", b, 0)); }
    { Builder b (4.4); for (int i = 0; i < 4; ++i) { const double t = 0.15 + i; b.kick (t); b.note (t + 0.25, 0.2, 320, 18, 0.001, 0.5f); b.clap (t + 0.5); b.note (t + 0.75, 0.15, 850, 30, 0.001, 0.35f); } out.push_back (make ("22 percussion combination", b, 0)); }
    { // Snare with a long decaying noise tail, like a large room.
        Builder b (6.0); for (int i = 0; i < 4; ++i) { const double t = 0.2 + i * 1.4; b.snare (t); b.add (t, 1.3, [&b] (double x) { return 0.12f * b.noise() * (float) std::exp (-x * 3.2); }, false); } out.push_back (make ("23 reverb-heavy snare", b, 0)); }
    return out;
}

// Variations that were not used while tuning the detector. Reported, not required.
inline std::vector<Fixture> heldOut()
{
    std::vector<Fixture> out;
    { Builder b (5.0, 44100, 2, 11); b.note (0.1, 4.8, 147, 0.05, 0.3, 0.45f, false); for (int i = 0; i < 7; ++i) b.hat (0.55 + i * 0.6, 90, 0.07, 0.035f); out.push_back (make ("V1 quieter hats over other pad", b, 0, 25)); }
    { Builder b (5.0, 44100, 2, 12); for (int i = 0; i < 8; ++i) { b.kick (0.2 + i * 0.55, 0.7f); b.hat (0.2 + i * 0.55 + 0.022, 100, 0.06, 0.35f); } out.push_back (make ("V2 flam 22 ms", b, 0, 10)); }
    { Builder b (5.0, 96000, 2, 13); for (int i = 0; i < 8; ++i) { b.kick (0.2 + i * 0.55); b.hat (0.2 + i * 0.55 + 0.06, 110, 0.06, 0.25f); } out.push_back (make ("V3 flam 60 ms, 96 kHz", b, 0, 15)); }
    { Builder b (4.5, 44100, 1, 14); const double f[] = { 41.2, 49, 61.7, 46.2 }; for (int i = 0; i < 4; ++i) b.note (0.2 + i * 1.0, 0.8, f[i], 1.5, 0.004, 0.7f); out.push_back (make ("V4 lower bass, mono", b, 1, 35)); }
    { Builder b (5.0, 44100, 2, 15); for (int i = 0; i < 3; ++i) b.add (0.3 + i * 1.5, 1.0, [] (double t) { const double ph = kTau * 260 * t + 5.0 * std::sin (kTau * 6.5 * t); return 0.25f * (float) ((std::sin (ph) + 0.4 * std::sin (2 * ph)) * std::min (1.0, t / 0.08) * std::min (1.0, (1.0 - t) / 0.12)); }); out.push_back (make ("V5 wider vibrato", b, 2, 100)); }
    { Builder b (5.0, 44100, 2, 16); for (int i = 0; i < 6; ++i) b.clap (0.2 + i * 0.7, 0.35f); out.push_back (make ("V6 claps only", b, 0)); }
    { Builder b (5.0, 48000, 2, 17); for (int i = 0; i < 6; ++i) b.snare (0.2 + i * 0.7, 0.05f); b.note (0.0, 5.0, 82, 0.02, 0.2, 0.5f, false); out.push_back (make ("V7 quiet snare under loud bass", b, 0, 25)); }
    { Builder b (6.0, 48000, 2, 18); float lp = 0; b.add (0.0, 6.0, [&b, &lp] (double t) { lp += 0.08f * (b.noise() - lp); return 0.5f * lp * (float) (1.0 + 0.3 * std::sin (kTau * 0.7 * t)); }); out.push_back (make ("V8 brighter ambience", b, 2, 200)); }
    return out;
}

// Difficult material. Auto mode is held to its measured limits.
inline std::vector<Fixture> hard()
{
    std::vector<Fixture> out;
    { Builder b (3.0); const double f[] = { 220, 247, 262, 294, 330, 349 }; for (int i = 0; i < 6; ++i) b.note (0.2 + i * 0.4, 0.42, f[i], 0.3, 0.03); out.push_back (make ("H1 legato notes, soft attack", b, 1, 50)); out.back().autoMissed = 1; }
    { Builder b (5.0); b.note (0.1, 4.8, 110, 0.05, 0.3, 0.5f, false); for (int i = 0; i < 8; ++i) b.hat (0.6 + i * 0.5, 120, 0.06, 0.06f); out.push_back (make ("H2 quiet hats over loud pad", b, 0, 25)); out.back().autoExtra = 1; }
    { Builder b (5.0); for (int i = 0; i < 8; ++i) { b.kick (0.2 + i * 0.5); b.hat (0.2 + i * 0.5 + 0.03, 100, 0.06, 0.4f); } out.push_back (make ("H3 flam: hat 30 ms after kick", b, 0, 12)); }
    { Builder b (4.2); for (int i = 0; i < 8; ++i) b.snare (0.1 + i * 0.5, 0.3f); b.floorNoise (0.06f); out.push_back (make ("H4 heavy noise (-25 dBFS)", b, 0, 30)); out.back().autoExtra = 1; }
    { Builder b (4.0); for (int i = 0; i < 24; ++i) b.hat (0.1 + i * 0.045, 200, 0.03); out.push_back (make ("H5 fast roll, 45 ms spacing", b, 0, 12)); }
    return out;
}
}
