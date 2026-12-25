#include "Analyzer.h"
#include <chrono>
#include <cmath>
#include <array>
#include <cstring>

namespace aq
{
namespace
{
constexpr float kPi = 3.14159265358979f;

// ln(1 + x) for x >= 0, accurate to about 1e-4. libm's log1p dominated analysis time.
inline float fastLog1p (float x)
{
    const float y = 1.0f + x;
    std::uint32_t u; std::memcpy (&u, &y, 4);
    const int e = (int) (u >> 23) - 127;
    u = (u & 0x007fffffu) | 0x3f800000u;
    float m; std::memcpy (&m, &u, 4);
    const float t = (m - 1.0f) / (m + 1.0f), t2 = t * t;
    return 2.0f * t * (1.0f + t2 * (0.33333333f + t2 * (0.2f + t2 * 0.14285714f))) + (float) e * 0.69314718f;
}

float toDb (float x) { return 20.0f * std::log10 (std::max (x, 1.0e-9f)); }

// Magnitude spectrum of a real frame, computed with a half-size complex FFT.
struct RealFft
{
    int n, half;
    std::vector<int> rev;
    std::vector<float> stage, split, re, im;

    explicit RealFft (int size) : n (size), half (size / 2), rev ((size_t) half), re ((size_t) half), im ((size_t) half)
    {
        for (int i = 0, j = 0; i < half; ++i)
        {
            rev[(size_t) i] = j;
            int bit = half >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
        }
        for (int len = 2; len <= half; len <<= 1)
            for (int k = 0; k < len / 2; ++k)
            {
                stage.push_back (std::cos (-2 * kPi * (float) k / (float) len));
                stage.push_back (std::sin (-2 * kPi * (float) k / (float) len));
            }
        for (int k = 0; k <= half; ++k)
        {
            split.push_back (std::cos (-2 * kPi * (float) k / (float) n));
            split.push_back (std::sin (-2 * kPi * (float) k / (float) n));
        }
    }

    // in: n samples. out: n / 2 + 1 magnitudes.
    void magnitudes (const float* in, float* out)
    {
        float* r = re.data(); float* m = im.data();
        for (int i = 0; i < half; ++i) { r[rev[(size_t) i]] = in[2 * i]; m[rev[(size_t) i]] = in[2 * i + 1]; }
        const float* w = stage.data();
        for (int len = 2; len <= half; len <<= 1)
        {
            const int h = len / 2;
            for (int i = 0; i < half; i += len)
                for (int k = 0; k < h; ++k)
                {
                    const int a = i + k, b = a + h;
                    const float wr = w[2 * k], wi = w[2 * k + 1];
                    const float vr = r[b] * wr - m[b] * wi, vi = r[b] * wi + m[b] * wr;
                    r[b] = r[a] - vr; m[b] = m[a] - vi;
                    r[a] += vr;       m[a] += vi;
                }
            w += 2 * h;
        }
        for (int k = 0; k <= half; ++k)
        {
            const int i = k % half, j = (half - k) % half;
            const float er = 0.5f * (r[i] + r[j]), ei = 0.5f * (m[i] - m[j]);
            const float orr = 0.5f * (m[i] + m[j]), oi = -0.5f * (r[i] - r[j]);
            const float wr = split[(size_t) (2 * k)], wi = split[(size_t) (2 * k + 1)];
            const float xr = er + orr * wr - oi * wi, xi = ei + orr * wi + oi * wr;
            out[k] = std::sqrt (xr * xr + xi * xi);
        }
    }
};

struct Profile { int fft; float minSpacingMs, delta, minRiseDb; };

Profile profileFor (Mode m)
{
    switch (m)
    {
        case Mode::Transient: return { 1024,  40.0f, 0.10f, 3.0f };
        case Mode::Musical:   return { 2048,  90.0f, 0.12f, 1.5f };
        case Mode::Texture:   return { 4096, 250.0f, 0.30f, 9.0f };
        case Mode::Auto:      return { 1024,  40.0f, 0.10f, 3.0f };
    }
    return { 1024, 40.0f, 0.10f, 3.0f };
}

int pow2AtLeast (double x) { int n = 1; while (n < x) n <<= 1; return n; }

std::vector<int> analysisChannels (const Audio& a, const Settings& s)
{
    std::vector<int> v;
    if (s.analysisChannel >= 0 && s.analysisChannel < a.channels()) v.push_back (s.analysisChannel);
    else for (int c = 0; c < a.channels(); ++c) v.push_back (c);
    return v;
}

// Block envelope: RMS across channels. Channels are never summed, so
// out-of-phase material cannot cancel.
std::vector<float> blockRms (const Audio& a, const std::vector<int>& chans, Index block)
{
    const Index n = a.length();
    std::vector<float> env ((size_t) ((n + block - 1) / block), 0.0f);
    for (size_t b = 0; b < env.size(); ++b)
    {
        const Index from = (Index) b * block, to = std::min (n, from + block);
        double sum = 0;
        for (int c : chans)
            for (Index i = from; i < to; ++i) sum += (double) a.ch[(size_t) c][(size_t) i] * a.ch[(size_t) c][(size_t) i];
        env[b] = (float) std::sqrt (sum / (double) std::max<Index> (1, (to - from) * (Index) chans.size()));
    }
    return env;
}

float ampAt (const Audio& a, const std::vector<int>& chans, Index i)
{
    float m = 0;
    for (int c : chans) m = std::max (m, std::abs (a.ch[(size_t) c][(size_t) i]));
    return m;
}

// Walk the 1 ms envelope around a frame-accurate detection to find the attack.
Index refineOnset (const Audio& a, const std::vector<int>& chans, const std::vector<float>& env,
                   Index block, Index coarse, Index span, float floorAmp)
{
    const Index nb = (Index) env.size();
    if (nb == 0) return 0;
    const Index lo = std::clamp<Index> ((coarse - span) / block, 0, nb - 1);
    const Index hi = std::clamp<Index> ((coarse + span) / block, 0, nb - 1);

    // Largest rise between neighbouring blocks marks the attack.
    Index best = lo; float bestRise = -1.0f;
    for (Index b = lo; b <= hi; ++b)
    {
        const float prev = b > 0 ? env[(size_t) b - 1] : 0.0f;
        const float rise = env[(size_t) b] - prev;
        if (rise > bestRise) { bestRise = rise; best = b; }
    }
    float localMin = env[(size_t) best], attackPeak = env[(size_t) best];
    for (Index b = lo; b <= best; ++b) localMin = std::min (localMin, env[(size_t) b]);
    if (best == 0) localMin = 0.0f;
    for (Index b = best; b <= std::min (nb - 1, best + 4); ++b) attackPeak = std::max (attackPeak, env[(size_t) b]);

    const float gate = std::max (floorAmp, localMin + 0.08f * (attackPeak - localMin));
    Index b = best;
    while (b > lo && env[(size_t) b - 1] > gate) --b;

    Index s = b * block;
    const Index stop = std::min (a.length(), s + block);
    const float sampleGate = std::max (floorAmp, gate * 0.7f);
    if (b > 0) s = std::max<Index> (0, s - block / 2);
    while (s < stop && ampAt (a, chans, s) <= sampleGate) ++s;
    return std::min (s, std::max<Index> (0, a.length() - 1));
}

// Quietest sample just before the attack, to keep the cut as clean as possible
// without fading.
Index quietStart (const Audio& a, const std::vector<int>& chans, Index onset, Index preRoll, Index search)
{
    Index want = std::max<Index> (0, onset - preRoll);
    if (want == 0) return 0;
    Index best = want; float bestAmp = ampAt (a, chans, want);
    for (Index i = want; i >= std::max<Index> (0, want - search); --i)
    {
        const float v = ampAt (a, chans, i);
        if (v < bestAmp) { bestAmp = v; best = i; }
    }
    return best;
}
float tailGateDb (const Settings& s, float noiseFloorDb, float peakDb)
{
    // Relative to the file peak, but never inside the noise floor.
    return std::min (std::max (peakDb + s.silenceDb, noiseFloorDb + 6.0f), peakDb - 20.0f);
}
// Auto mode watches five bands separately, so a quiet hat over a loud pad or a
// hat just after a kick still shows as a rise somewhere.
constexpr int kBands = 5;
constexpr float kBandEdges[kBands + 1] = { 0.0f, 150.0f, 600.0f, 2500.0f, 7000.0f, 1.0e9f };
using BandValues = std::array<float, kBands>;

// Level rise of each band over its own recent minimum, in dB, per frame.
std::vector<BandValues> bandRises (const std::vector<BandValues>& db)
{
    const size_t frames = db.size();
    BandValues floor {};
    float loudest = -300.0f;
    for (auto& f : db) for (float v : f) loudest = std::max (loudest, v);
    std::vector<float> sorted (frames);
    for (int b = 0; b < kBands; ++b)
    {
        for (size_t f = 0; f < frames; ++f) sorted[f] = db[f][(size_t) b];
        std::sort (sorted.begin(), sorted.end());
        floor[(size_t) b] = std::max (sorted[frames / 10] + 6.0f, loudest - 60.0f);
    }
    std::vector<BandValues> out (frames);
    for (size_t f = 0; f < frames; ++f)
        for (int b = 0; b < kBands; ++b)
        {
            float before = 1000.0f;
            for (size_t k = 1; k <= 4; ++k) before = std::min (before, f >= k ? db[f - k][(size_t) b] : -300.0f);
            out[f][(size_t) b] = std::max (0.0f, db[f][(size_t) b] - std::max (before, floor[(size_t) b]));
        }
    return out;
}
} // namespace

void measureLevels (const Audio& a, const Settings& s, float& peakDb, float& noiseFloorDb)
{
    peakDb = noiseFloorDb = -180.0f;
    if (a.length() == 0 || a.channels() == 0 || a.sampleRate <= 0) return;
    float peak = 0;
    for (auto& c : a.ch) for (float v : c) peak = std::max (peak, std::abs (v));
    peakDb = toDb (peak);
    auto env = blockRms (a, analysisChannels (a, s), std::max<Index> (1, (Index) (a.sampleRate * 0.01)));
    std::sort (env.begin(), env.end());
    // A file with no quiet part has no measurable noise floor.
    noiseFloorDb = std::min (toDb (env[env.size() / 10]), peakDb - 40.0f);
}

void findEnd (const Audio& a, const Settings& s, float noiseFloorDb, float peakDb,
              Index onset, Index limit, Index& body, Index& end, bool& cutByNext)
{
    const double sr = a.sampleRate;
    const Index block = std::max<Index> (1, (Index) std::llround (sr * 0.005));
    const auto chans = analysisChannels (a, s);
    limit = std::clamp<Index> (limit, onset, a.length());

    const float gateDb = tailGateDb (s, noiseFloorDb, peakDb);
    const float gate = std::pow (10.0f, gateDb / 20.0f);
    const Index hold = std::max<Index> (1, (Index) (s.holdMs * 0.001 * sr));

    Index lastLoud = onset, quietRun = 0;
    bool closed = false;
    for (Index from = onset; from < limit; from += block)
    {
        const Index to = std::min (limit, from + block);
        double sum = 0;
        for (int c : chans)
            for (Index i = from; i < to; ++i) sum += (double) a.ch[(size_t) c][(size_t) i] * a.ch[(size_t) c][(size_t) i];
        const float rms = (float) std::sqrt (sum / (double) ((to - from) * (Index) chans.size()));
        if (rms > gate) { lastLoud = to; quietRun = 0; }
        else
        {
            quietRun += to - from;
            if (quietRun >= hold && lastLoud > onset) { closed = true; break; }
        }
    }

    cutByNext = ! closed && limit < a.length() && lastLoud >= limit - block;
    if (s.trimSilence)
    {
        body = std::max (lastLoud, std::min (limit, onset + block));
        end = std::min (limit, body + (Index) (s.tailPadMs * 0.001 * sr));
    }
    else
    {
        body = std::max (lastLoud, std::min (limit, onset + block));
        end = limit;
    }
}

namespace
{
// Time in seconds, from onset, at which the sound's own decay reaches the gate.
// Fitted to the clean stretch before the next event. Negative when that stretch
// is too short or too irregular to show a decay.
double predictDecay (const Audio& a, const std::vector<int>& chans, Index onset, Index next, float gateDb)
{
    const double sr = a.sampleRate;
    const Index block = std::max<Index> (1, (Index) std::llround (sr * 0.005));
    std::vector<float> db;
    for (Index from = onset; from + block <= next; from += block)
    {
        double sum = 0;
        for (int c : chans)
            for (Index i = from; i < from + block; ++i) sum += (double) a.ch[(size_t) c][(size_t) i] * a.ch[(size_t) c][(size_t) i];
        db.push_back (toDb ((float) std::sqrt (sum / (double) (block * (Index) chans.size()))));
    }
    if (db.size() < 12) return -1;
    const size_t peak = (size_t) (std::max_element (db.begin(), db.end()) - db.begin());
    // Fit the later half after the peak: it is closer to how the tail behaves.
    const size_t from = peak + (db.size() - peak) / 4, n = db.size() - from;
    if (n < 8) return -1;
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (size_t i = from; i < db.size(); ++i)
    {
        const double x = (double) i, y = db[i];
        sx += x; sy += y; sxx += x * x; sxy += x * y;
    }
    const double slope = ((double) n * sxy - sx * sy) / ((double) n * sxx - sx * sx); // dB per block
    const double at0 = (sy - slope * sx) / (double) n;
    double err = 0;
    for (size_t i = from; i < db.size(); ++i) { const double d = db[i] - (at0 + slope * (double) i); err += d * d; }
    const double perSecond = slope * sr / (double) block;
    if (perSecond > -12.0 || std::sqrt (err / (double) n) > 4.0) return -1;
    return std::max (0.0, ((double) gateDb - at0) / slope) * (double) block / sr;
}
}

void findTail (const Audio& a, const Settings& s, float noiseFloorDb, float peakDb,
               Index onset, Index next, Index& body, Index& end, bool& cutByNext)
{
    const Index n = a.length();
    next = std::clamp<Index> (next, onset, n);
    findEnd (a, s, noiseFloorDb, peakDb, onset, next, body, end, cutByNext);
    if (s.tail == TailPolicy::NextEvent || ! cutByNext || next >= n) return;

    const double sr = a.sampleRate;
    Index cap = std::max (next, std::min (n, onset + (Index) (std::max (0.0f, s.maxTailMs) * 0.001 * sr)));
    const double decay = predictDecay (a, analysisChannels (a, s), onset, next, tailGateDb (s, noiseFloorDb, peakDb));
    // Generous margin: a tail that is slightly long can be trimmed, a cut one is lost.
    if (decay >= 0) cap = std::min (cap, std::max (next, onset + (Index) ((1.25 * decay + 0.15) * sr)));

    Index fullBody = 0, fullEnd = 0; bool cutAtCap = false;
    findEnd (a, s, noiseFloorDb, peakDb, onset, cap, fullBody, fullEnd, cutAtCap);
    body = std::max (body, fullBody);
    end = std::max (end, fullEnd);
}

float detectPitchHz (const Audio& a, Index start, Index end)
{
    if (a.channels() == 0) return 0;
    const double sr = a.sampleRate;
    // Loudest channel, so that phase differences cannot cancel the signal.
    int ch = 0; double bestE = -1;
    for (int c = 0; c < a.channels(); ++c)
    {
        double e = 0;
        for (Index i = start; i < std::min (end, start + (Index) sr); ++i) e += std::abs (a.ch[(size_t) c][(size_t) i]);
        if (e > bestE) { bestE = e; ch = c; }
    }
    // Downsample by averaging for speed. This affects analysis only.
    const int dec = std::max (1, (int) (sr / 16000.0));
    const double dsr = sr / dec;
    const int maxLag = (int) (dsr / 30.0), minLag = std::max (2, (int) (dsr / 2000.0));
    Index from = start + (Index) (0.03 * sr);
    if (end - from < (Index) (0.08 * sr)) from = start;
    const Index avail = (end - from) / dec;
    const int win = (int) std::min<Index> (avail - maxLag, 2048);
    if (win < 256) return 0;

    std::vector<float> x ((size_t) (win + maxLag));
    for (size_t i = 0; i < x.size(); ++i)
    {
        float s = 0;
        for (int k = 0; k < dec; ++k) s += a.ch[(size_t) ch][(size_t) (from + (Index) i * dec + k)];
        x[i] = s / (float) dec;
    }
    std::vector<float> d ((size_t) maxLag + 1, 1.0f);
    double running = 0;
    for (int lag = 1; lag <= maxLag; ++lag)
    {
        double sum = 0;
        {
            float part[8] = {};
            const float* p = x.data(); const float* q = p + lag;
            int i = 0;
            for (; i + 8 <= win; i += 8)
                for (int k = 0; k < 8; ++k) { const float diff = p[i + k] - q[i + k]; part[k] += diff * diff; }
            for (; i < win; ++i) { const float diff = p[i] - q[i]; part[0] += diff * diff; }
            for (float v : part) sum += v;
        }
        running += sum;
        d[(size_t) lag] = running > 0 ? (float) (sum * lag / running) : 1.0f;
    }
    for (int lag = minLag; lag < maxLag; ++lag)
        if (d[(size_t) lag] < 0.12f)
        {
            while (lag + 1 < maxLag && d[(size_t) lag + 1] < d[(size_t) lag]) ++lag;
            const float l = d[(size_t) lag - 1], m = d[(size_t) lag], r = d[(size_t) lag + 1];
            const float den = l - 2 * m + r;
            const float shift = std::abs (den) > 1e-12f ? 0.5f * (l - r) / den : 0.0f;
            return (float) (dsr / (lag + shift));
        }
    return 0;
}

int hzToMidi (float hz)
{
    if (hz <= 0) return -1;
    const int n = (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0));
    return n >= 0 && n <= 127 ? n : -1;
}

std::string midiName (int note)
{
    static const char* names[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
    if (note < 0 || note > 127) return "-";
    return std::string (names[note % 12]) + std::to_string (note / 12 - 2);
}

Analysis analyze (const Audio& a, const Settings& s, const std::atomic<bool>* cancel, std::atomic<float>* progress)
{
    const auto t0 = std::chrono::steady_clock::now();
    Analysis out;
    const Index n = a.length();
    const double sr = a.sampleRate;
    if (n == 0 || a.channels() == 0 || sr <= 0) return out;

    const bool autoMode = s.mode == Mode::Auto;
    const auto prof = profileFor (s.mode);
    auto report = [progress] (float p) { if (progress != nullptr) progress->store (p); };
    report (0.0f);
    const auto chans = analysisChannels (a, s);
    const int N = s.fftSize > 0 ? pow2AtLeast (std::clamp (s.fftSize, 256, 16384))
                                : pow2AtLeast (std::max (256.0, prof.fft * sr / 48000.0));
    const int hop = N / 4;
    out.fftSize = N; out.hop = hop;

    // Peak and noise floor from 10 ms blocks.
    const Index b10 = std::max<Index> (1, (Index) (sr * 0.01));
    const auto env10 = blockRms (a, chans, b10);
    measureLevels (a, s, out.peakDb, out.noiseFloorDb);
    if (out.peakDb < -120.0f) return out; // digital silence
    const float peak = std::pow (10.0f, out.peakDb / 20.0f);

    // Spectral flux (log magnitude, half-wave rectified) and frame energy.
    // Frame f ends at sample (f + 1) * hop, with silence before the file.
    const Index frames = n / hop + 1;
    const int bins = N / 2 + 1;
    std::vector<float> window ((size_t) N);
    for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (2 * kPi * (float) i / (float) N);
    RealFft transform (N);
    std::vector<float> buf ((size_t) N), spec ((size_t) bins);

    // Compare with a frame about N/2 earlier.
    const int lag = 2;
    std::vector<std::vector<float>> prev[2];
    for (auto& p : prev) p.assign (chans.size(), std::vector<float> ((size_t) bins, 0.0f));
    std::vector<float> mag ((size_t) bins), flux ((size_t) frames, 0.0f), energy ((size_t) frames, -180.0f);
    const float norm = 100.0f / ((float) N * peak); // level independent
    std::vector<BandValues> bandDb;
    std::array<int, kBands + 1> edge {};
    if (autoMode)
    {
        bandDb.assign ((size_t) frames, BandValues {});
        for (int b = 0; b <= kBands; ++b) edge[(size_t) b] = std::min (bins, (int) std::ceil (kBandEdges[b] * (float) N / (float) sr));
    }

    for (Index f = 0; f < frames; ++f)
    {
        if ((f & 63) == 0)
        {
            if (cancel != nullptr && cancel->load()) { out.cancelled = true; return out; }
            report (0.6f * (float) f / (float) frames);
        }
        const Index first = (f + 1) * hop - N;
        double e = 0;
        for (size_t c = 0; c < chans.size(); ++c)
        {
            const auto& x = a.ch[(size_t) chans[c]];
            for (int i = 0; i < N; ++i)
            {
                const Index k = first + i;
                const float v = k >= 0 && k < n ? x[(size_t) k] : 0.0f;
                if (i >= N - 2 * hop) e += (double) v * v;
                buf[(size_t) i] = v * window[(size_t) i];
            }
            transform.magnitudes (buf.data(), spec.data());
            if (autoMode)
                for (int b = 0; b < kBands; ++b)
                    for (int k = edge[(size_t) b]; k < edge[(size_t) b + 1]; ++k)
                        bandDb[(size_t) f][(size_t) b] += spec[(size_t) k] * spec[(size_t) k]; // energy for now
            auto& old = prev[(size_t) (f % lag)][c];
            for (int k = 0; k < bins; ++k) mag[(size_t) k] = fastLog1p (spec[(size_t) k] * norm * 10.0f);
            float sum = 0;
            for (int k = 0; k < bins; ++k)
            {
                float ref = old[(size_t) k];
                if (s.vibratoFilter)
                {
                    if (k > 0)        ref = std::max (ref, old[(size_t) k - 1]);
                    if (k < bins - 1) ref = std::max (ref, old[(size_t) k + 1]);
                }
                sum += std::max (0.0f, mag[(size_t) k] - ref);
            }
            flux[(size_t) f] += sum / (float) bins;
            old = mag;
        }
        flux[(size_t) f] /= (float) chans.size();
        energy[(size_t) f] = toDb ((float) std::sqrt (e / (double) (2 * hop * (int) chans.size())));
        if (autoMode)
            for (auto& v : bandDb[(size_t) f]) v = 10.0f * std::log10 (v / ((float) chans.size() * (float) N * (float) N) + 1.0e-14f);
    }
    const auto bands = autoMode ? bandRises (bandDb) : std::vector<BandValues>();

    // Novelty: flux scaled to its 98th percentile, plus energy rise.
    {
        auto sorted = flux;
        std::sort (sorted.begin(), sorted.end());
        const float ref = std::max (sorted[(size_t) ((double) (sorted.size() - 1) * 0.98)], 0.02f);
        for (auto& v : flux) v = std::min (v / ref, 2.0f);
    }
    const float gateDb = std::max (out.noiseFloorDb + 8.0f, out.peakDb - 66.0f);
    std::vector<float> rise ((size_t) frames, 0.0f), nov ((size_t) frames, 0.0f);
    for (Index f = 0; f < frames; ++f)
    {
        float before = 180.0f;
        for (int k = 1; k <= 4; ++k)
            before = std::min (before, f - k >= 0 ? energy[(size_t) (f - k)] : -180.0f);
        before = std::max (before, gateDb - 6.0f);
        rise[(size_t) f] = std::max (0.0f, energy[(size_t) f] - before);
        const bool audible = energy[(size_t) f] > gateDb;
        float up = rise[(size_t) f];
        if (autoMode) for (float v : bands[(size_t) f]) up = std::max (up, v - 3.0f);
        nov[(size_t) f] = audible ? 0.6f * flux[(size_t) f] + 0.4f * std::min (up / 18.0f, 1.0f) : 0.0f;
    }

    // Adaptive threshold: local median plus an offset set by sensitivity.
    const float sens = std::clamp (s.sensitivity, 0.0f, 1.0f);
    const float delta = prof.delta * std::pow (4.0f, 1.0f - 2.0f * sens);
    const Index half = std::max<Index> (2, (Index) (s.thresholdWindowMs * 0.0005 * sr / hop));
    std::vector<float> thr ((size_t) frames, delta), tmp;
    for (Index f = 0; f < frames; ++f)
    {
        tmp.assign (nov.begin() + std::max<Index> (0, f - half), nov.begin() + std::min (frames, f + half + 1));
        std::nth_element (tmp.begin(), tmp.begin() + (std::ptrdiff_t) tmp.size() / 2, tmp.end());
        thr[(size_t) f] = delta + 1.1f * tmp[tmp.size() / 2];
    }
    out.novelty = nov;
    out.threshold = thr;

    // Auto: when the spectrum keeps changing all the time (rain, wind, ambience),
    // peaks are not events. Treat the material as texture instead.
    if (autoMode)
    {
        auto sorted = thr;
        std::nth_element (sorted.begin(), sorted.begin() + (std::ptrdiff_t) sorted.size() / 2, sorted.end());
        if (sorted[sorted.size() / 2] - delta > 0.35f)
        {
            Settings texture = s;
            texture.mode = Mode::Texture;
            texture.fftSize = 0;
            auto result = analyze (a, texture, cancel, progress);
            result.character = Mode::Texture;
            return result;
        }
    }

    // Peak picking with hysteresis: after an event the novelty has to drop below
    // part of the threshold before the next one can be accepted.
    const float spacingMs = s.minSpacingMs > 0 ? s.minSpacingMs : prof.minSpacingMs;
    const Index spacing = std::max<Index> (1, (Index) (spacingMs * 0.001 * sr));
    const Index msBlock = std::max<Index> (1, (Index) std::llround (sr * 0.001));
    const auto env1 = blockRms (a, chans, msBlock);
    const float floorAmp = std::pow (10.0f, std::max (out.noiseFloorDb + 6.0f, out.peakDb - 60.0f) / 20.0f);

    struct Event { Index onset; float strength, riseDb; BandValues band {}; };
    // High-passed copy, built only if an event is visible mainly in the upper bands.
    Audio edges;
    std::vector<float> edgeEnv;
    float edgeFloor = 0;
    auto refineHigh = [&] (Index coarse)
    {
        if (edges.ch.empty())
        {
            edges.sampleRate = sr;
            for (int c : chans)
            {
                const auto& x = a.ch[(size_t) c];
                std::vector<float> y ((size_t) n, 0.0f);
                for (Index i = 2; i < n; ++i) y[(size_t) i] = x[(size_t) i] - 2.0f * x[(size_t) i - 1] + x[(size_t) i - 2];
                edges.ch.push_back (std::move (y));
            }
            std::vector<int> all; for (int c = 0; c < edges.channels(); ++c) all.push_back (c);
            edgeEnv = blockRms (edges, all, msBlock);
            auto sorted = edgeEnv;
            std::sort (sorted.begin(), sorted.end());
            edgeFloor = sorted[sorted.size() / 10] * 3.0f + 1.0e-6f;
        }
        std::vector<int> all; for (int c = 0; c < edges.channels(); ++c) all.push_back (c);
        return refineOnset (edges, all, edgeEnv, msBlock, coarse, 2 * hop + (Index) (0.005 * sr), edgeFloor);
    };
    std::vector<Event> events;
    bool armed = true;
    float minSince = 0.0f;
    for (Index f = 0; f < frames; ++f)
    {
        const float v = nov[(size_t) f];
        minSince = std::min (minSince, v);
        if (! armed && (v < thr[(size_t) f] * 0.8f || v - minSince > delta * 2.0f)) armed = true;

        bool isPeak = v > 0.02f;
        for (Index k = std::max<Index> (0, f - 3); isPeak && k <= std::min (frames - 1, f + 3); ++k)
            if (nov[(size_t) k] > v || (nov[(size_t) k] == v && k < f)) isPeak = false;
        if (! isPeak) continue;

        float riseDb = 0;
        for (Index k = std::max<Index> (0, f - 2); k <= std::min (frames - 1, f + 2); ++k)
            riseDb = std::max (riseDb, rise[(size_t) k]);

        BandValues band {};
        float bandRise = 0;
        int top = 0;
        if (autoMode)
        {
            for (Index k = std::max<Index> (0, f - 2); k <= std::min (frames - 1, f + 2); ++k)
                for (int b = 0; b < kBands; ++b) band[(size_t) b] = std::max (band[(size_t) b], bands[(size_t) k][(size_t) b]);
            // The lowest band holds only a few bins and jumps about on noise, so it
            // cannot start an event by itself. Kicks show in the overall level.
            for (int b = 1; b < kBands; ++b) if (band[(size_t) b] > bandRise) { bandRise = band[(size_t) b]; top = b; }
        }

        const Index coarse = std::min<Index> (n - 1, f * hop + hop / 2);
        const bool highOnly = autoMode && top >= 3 && riseDb < 6.0f && bandRise >= 9.0f;
        const Index onset = highOnly ? refineHigh (coarse)
                                     : refineOnset (a, chans, env1, msBlock, coarse, 2 * hop + (Index) (0.01 * sr), floorAmp);

        bool strong = v > thr[(size_t) f] && riseDb >= prof.minRiseDb * (1.5f - sens);
        // A band rise counts only with real spectral change, which keeps vibrato and
        // low-note ripple from reading as new events.
        float change = 0;
        for (Index k = std::max<Index> (0, f - 2); k <= std::min (frames - 1, f + 2); ++k) change = std::max (change, flux[(size_t) k]);
        if (autoMode) strong = strong || (v > thr[(size_t) f] && bandRise >= 10.0f * (1.5f - sens) && change >= 0.5f);

        // A second sound shortly after another one, in a band the first one left
        // alone, is a separate event even inside the minimum spacing.
        bool other = false;
        if (autoMode && ! events.empty() && s.minSpacingMs <= 0)
        {
            const Index gap = onset - events.back().onset;
            const float before = events.back().band[(size_t) top];
            other = change >= 0.5f && gap >= (Index) (0.018 * sr) && gap < (Index) (0.12 * sr) && top >= 3
                    && bandRise >= 12.0f * (1.5f - sens) && bandRise - before >= 8.0f && v > thr[(size_t) f] * 0.7f;
        }
        const bool tooClose = ! events.empty() && onset - events.back().onset < spacing;
        if (! other && (! strong || ! armed || tooClose))
        {
            out.weak.push_back (onset);
            continue;
        }
        events.push_back ({ onset, std::max (0.0f, v - thr[(size_t) f]) / (thr[(size_t) f] + 0.05f),
                            std::max (riseDb, bandRise), band });
        armed = false;
        minSince = v;
    }

    // Texture material and slow attacks: fall back to audible segments.
    bool fromGate = false;
    if (events.empty() || s.mode == Mode::Texture)
    {
        const float openAmp = std::pow (10.0f, std::max (out.noiseFloorDb + 10.0f, out.peakDb - 40.0f) / 20.0f);
        const float closeAmp = openAmp * 0.4f;
        const Index gapBlocks = std::max<Index> (1, (Index) ((s.mode == Mode::Texture ? 250.0f : 60.0f) / 10.0f));
        bool open = false; Index quiet = 0;
        std::vector<Index> starts;
        for (size_t b = 0; b < env10.size(); ++b)
        {
            if (! open && env10[b] > openAmp)
            {
                Index k = (Index) b;
                while (k > 0 && env10[(size_t) k - 1] > closeAmp) --k;
                starts.push_back (refineOnset (a, chans, env1, msBlock, k * b10, b10 * 2, floorAmp));
                open = true; quiet = 0;
            }
            else if (open)
            {
                quiet = env10[b] < closeAmp ? quiet + 1 : 0;
                if (quiet >= gapBlocks) open = false;
            }
        }
        if (s.mode == Mode::Texture || events.empty())
        {
            // Keep only strong spectral changes inside segments.
            std::vector<Event> merged;
            for (Index st : starts) merged.push_back ({ st, 0.0f, 0.0f });
            for (auto& e : events)
            {
                bool near = false;
                for (Index st : starts) near = near || std::abs (st - e.onset) < spacing * 2;
                if (! near && e.strength > 1.0f) merged.push_back (e);
                else out.weak.push_back (e.onset);
            }
            std::sort (merged.begin(), merged.end(), [] (const Event& x, const Event& y) { return x.onset < y.onset; });
            events = std::move (merged);
            fromGate = true;
        }
    }

    const Index preRoll = (Index) (s.preRollMs * 0.001 * sr);
    const Index search = (Index) (0.001 * sr);
    std::vector<Index> starts;
    for (auto& e : events)
    {
        Index st = quietStart (a, chans, e.onset, preRoll, search);
        if (! starts.empty()) st = std::max (st, starts.back() + 1);
        starts.push_back (std::min (st, e.onset));
    }

    std::uint32_t id = 1;
    for (size_t i = 0; i < events.size(); ++i)
    {
        if (cancel != nullptr && cancel->load()) { out.cancelled = true; return out; }
        Region r;
        r.id = id++;
        r.start = starts[i];
        r.onset = events[i].onset;
        const Index limit = i + 1 < starts.size() ? starts[i + 1] : n;
        findTail (a, s, out.noiseFloorDb, out.peakDb, r.onset, limit, r.body, r.end, r.cutByNext);
        const float fromStrength = std::clamp (events[i].strength / 2.0f, 0.0f, 1.0f);
        const float fromRise = std::clamp ((events[i].riseDb - 3.0f) / 24.0f, 0.0f, 1.0f);
        r.confidence = std::clamp (0.3f + 0.3f * fromStrength + 0.38f * fromRise, 0.05f, 0.98f);
        if (s.mode == Mode::Texture || fromGate) r.confidence = std::min (r.confidence, events[i].riseDb > 0 ? 0.55f : 0.45f);
        if (r.cutByNext) r.confidence *= 0.85f;
        clampRegion (r, n);
        if (s.detectPitch)
        {
            r.pitchHz = detectPitchHz (a, r.onset, r.end);
            r.midiNote = -1;
        }
        out.regions.push_back (r);
        report (0.7f + 0.3f * (float) (i + 1) / (float) events.size());
    }

    out.elapsedMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
    return out;
}
}
