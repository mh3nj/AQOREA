#pragma once
// Preview and MIDI playback. render() is real-time safe: no allocation, no
// blocking lock. When host and source rates match, samples are copied exactly.
#include "Audio.h"
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <thread>

namespace aq
{
// Windowed-sinc table used only to play a source at a different host rate
// without changing its pitch. Never used for export.
struct Sinc
{
    static constexpr int kTaps = 32, kPhases = 512;
    std::vector<float> table;
    explicit Sinc (double ratio) // source rate / host rate
    {
        const double cutoff = std::min (1.0, 1.0 / ratio) * 0.95;
        table.resize ((size_t) (kTaps * (kPhases + 1)));
        for (int p = 0; p <= kPhases; ++p)
        {
            double sum = 0;
            for (int t = 0; t < kTaps; ++t)
            {
                const double x = (t - (kTaps / 2 - 1)) - (double) p / kPhases;
                const double px = 3.14159265358979 * x * cutoff;
                const double s = std::abs (px) < 1e-9 ? 1.0 : std::sin (px) / px;
                const double w = 0.5 + 0.5 * std::cos (3.14159265358979 * x / (kTaps / 2));
                table[(size_t) (p * kTaps + t)] = (float) (s * w);
                sum += s * w;
            }
            for (int t = 0; t < kTaps; ++t) table[(size_t) (p * kTaps + t)] /= (float) sum;
        }
    }
};

struct Segment { Index start = 0, end = 0; std::uint32_t regionId = 0; };
struct MidiSlot { Segment seg; int note = -1, velLow = 1, velHigh = 127; };

class SpinLock
{
    std::atomic_flag flag = ATOMIC_FLAG_INIT;
public:
    bool tryLock() { return ! flag.test_and_set (std::memory_order_acquire); }
    void lock()    { while (! tryLock()) std::this_thread::yield(); }
    void unlock()  { flag.clear (std::memory_order_release); }
};

class Player
{
public:
    static constexpr int kVoices = 16, kMaxQueue = 512;

    // Message thread. Stops playback.
    void setSource (std::shared_ptr<const Audio> a, double hostRate)
    {
        std::shared_ptr<const Sinc> s;
        const double r = a && hostRate > 0 ? a->sampleRate / hostRate : 1.0;
        if (std::abs (r - 1.0) > 1e-9) s = std::make_shared<Sinc> (r);
        lock.lock();
        audio.swap (a); sinc.swap (s); ratio = r;
        for (auto& v : voices) v.active = false;
        queueSize = 0;
        lock.unlock();
        head.store (-1);
    }

    void setMap (std::vector<MidiSlot> m)
    {
        lock.lock(); map.swap (m); lock.unlock();
    }

    // Plays one or more segments one after another on voice 0.
    void play (const std::vector<Segment>& segs, bool loopIt)
    {
        lock.lock();
        queueSize = (int) std::min<size_t> (segs.size(), kMaxQueue);
        std::copy_n (segs.begin(), queueSize, queue.begin());
        queuePos = 0; loop = loopIt;
        if (queueSize > 0) start (voices[0], queue[0]); else voices[0].active = false;
        lock.unlock();
        if (segs.empty()) head.store (-1);
    }

    void stop()
    {
        lock.lock();
        for (auto& v : voices) v.active = false;
        queueSize = 0; loop = false;
        lock.unlock();
        head.store (-1);
    }

    Index playhead() const { return head.load(); }
    std::uint32_t playingRegion() const { return headRegion.load(); }

    // Audio thread. Call lockBlock once, render and noteOn, then unlockBlock.
    bool lockBlock()   { return lock.tryLock(); }
    void unlockBlock() { lock.unlock(); }

    void noteOn (int note, int velocity)
    {
        for (const auto& m : map)
            if (m.note == note && velocity >= m.velLow && velocity <= m.velHigh)
            {
                Voice* v = nullptr;
                for (int i = 1; i < kVoices; ++i) if (! voices[(size_t) i].active) { v = &voices[(size_t) i]; break; }
                if (v == nullptr) { v = &voices[(size_t) (1 + steal)]; steal = (steal + 1) % (kVoices - 1); }
                start (*v, m.seg);
            }
    }

    void render (float* const* out, int numOut, int from, int num)
    {
        if (audio == nullptr || num <= 0) return;
        const int srcCh = audio->channels();
        for (int vi = 0; vi < kVoices; ++vi)
        {
            auto& v = voices[(size_t) vi];
            for (int i = 0; i < num && v.active; ++i)
            {
                if (v.pos >= (double) v.seg.end)
                {
                    if (vi == 0 && queueSize > 0 && (queuePos + 1 < queueSize || loop))
                    {
                        queuePos = (queuePos + 1) % queueSize;
                        start (v, queue[(size_t) queuePos]);
                        if (v.pos >= (double) v.seg.end) { v.active = false; break; }
                    }
                    else { v.active = false; break; }
                }
                // A mono output gets the average of the first two channels, so that
                // nothing panned to one side disappears from the preview.
                if (numOut == 1 && srcCh > 1)
                    out[0][from + i] += 0.5f * (sample (v, 0) + sample (v, 1));
                else for (int c = 0; c < numOut; ++c)
                {
                    if (srcCh > 1 && c >= srcCh) continue; // mono plays on all outputs
                    out[c][from + i] += sample (v, srcCh == 1 ? 0 : c);
                }
                v.pos += ratio;
            }
        }
        const auto& v = voices[0];
        head.store (v.active ? std::min ((Index) v.pos, v.seg.end) : -1);
        headRegion.store (v.active ? v.seg.regionId : 0);
    }

private:
    struct Voice { bool active = false; double pos = 0; Segment seg; };

    void start (Voice& v, const Segment& s)
    {
        v.seg = s;
        v.seg.start = std::clamp<Index> (s.start, 0, audio ? audio->length() : 0);
        v.seg.end = std::clamp<Index> (s.end, v.seg.start, audio ? audio->length() : 0);
        v.pos = (double) v.seg.start;
        v.active = audio != nullptr && v.seg.end > v.seg.start;
    }

    float sample (const Voice& v, int c) const
    {
        const auto& x = audio->ch[(size_t) c];
        if (sinc == nullptr) return x[(size_t) v.pos];
        const Index i = (Index) v.pos;
        const int phase = (int) ((v.pos - (double) i) * Sinc::kPhases + 0.5);
        const float* t = sinc->table.data() + phase * Sinc::kTaps;
        float s = 0;
        for (int k = 0; k < Sinc::kTaps; ++k)
        {
            const Index j = i + k - (Sinc::kTaps / 2 - 1);
            if (j >= v.seg.start && j < v.seg.end) s += t[k] * x[(size_t) j];
        }
        return s;
    }

    SpinLock lock;
    std::shared_ptr<const Audio> audio;
    std::shared_ptr<const Sinc> sinc;
    double ratio = 1.0;
    std::array<Voice, kVoices> voices;
    std::array<Segment, kMaxQueue> queue;
    int queueSize = 0, queuePos = 0, steal = 0;
    bool loop = false;
    std::vector<MidiSlot> map;
    std::atomic<Index> head { -1 };
    std::atomic<std::uint32_t> headRegion { 0 };
};
}
