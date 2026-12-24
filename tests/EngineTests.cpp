#include "Analyzer.h"
#include "AudioIO.h"
#include "Fixtures.h"
#include <cstdio>
#include <cstring>

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { ++checks; if (! (cond)) { ++failures; std::printf ("FAIL %s:%d: ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

using namespace aq;

static bool sameBits (const std::vector<float>& a, const float* b)
{
    return std::memcmp (a.data(), b, a.size() * sizeof (float)) == 0;
}

static void detectionReport (const std::vector<fx::Fixture>& set, const char* title)
{
    std::printf ("\n%s\n", title);
    std::printf ("%-34s %5s %3s %3s %3s %9s %9s %8s\n", "fixture", "truth", "TP", "FP", "FN", "mean ms", "max ms", "time ms");
    int TP = 0, FP = 0, FN = 0;
    for (auto& f : set)
    {
        Settings s; s.mode = (Mode) f.mode;
        const auto r = analyze (f.audio, s);
        const auto again = analyze (f.audio, s);
        CHECK (r.regions.size() == again.regions.size(), "%s not deterministic", f.name.c_str());
        for (size_t i = 0; i < std::min (r.regions.size(), again.regions.size()); ++i)
            CHECK (r.regions[i].start == again.regions[i].start && r.regions[i].end == again.regions[i].end, "%s not deterministic", f.name.c_str());

        std::vector<bool> used (r.regions.size(), false);
        int tp = 0, fn = 0; double sum = 0, mx = 0;
        for (auto t : f.truth)
        {
            int best = -1; double bd = f.tolMs;
            for (size_t i = 0; i < r.regions.size(); ++i)
            {
                const double d = std::abs ((double) (r.regions[i].onset - t)) * 1000.0 / f.audio.sampleRate;
                if (! used[i] && d <= bd) { bd = d; best = (int) i; }
            }
            if (best < 0) ++fn; else { used[(size_t) best] = true; ++tp; sum += bd; mx = std::max (mx, bd); }
        }
        const int fp = (int) r.regions.size() - tp;
        TP += tp; FP += fp; FN += fn;
        std::printf ("%-34s %5d %3d %3d %3d %9.2f %9.2f %8.1f\n", f.name.c_str(), (int) f.truth.size(), tp, fp, fn, tp ? sum / tp : 0.0, mx, r.elapsedMs);

        for (auto& g : r.regions)
        {
            CHECK (g.start >= 0 && g.start <= g.onset && g.onset < g.end && g.end <= f.audio.length(), "%s bad bounds", f.name.c_str());
            const auto y = slice (f.audio, g.start, g.end);
            CHECK (y.length() == g.size() && y.channels() == f.audio.channels() && y.sampleRate == f.audio.sampleRate, "%s slice shape", f.name.c_str());
            for (int c = 0; c < y.channels(); ++c)
                CHECK (sameBits (y.ch[(size_t) c], f.audio.ch[(size_t) c].data() + g.start), "%s slice altered samples", f.name.c_str());
        }
    }
    std::printf ("total: TP %d, FP %d, FN %d, precision %.3f, recall %.3f\n\n", TP, FP, FN,
                 TP + FP ? (double) TP / (TP + FP) : 0.0, TP + FN ? (double) TP / (TP + FN) : 0.0);
}

// Write a source file in a given format, decode it, export a region, decode the
// export and compare every sample with the source range.
static void roundTrips()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("aqorea_tests");
    dir.deleteRecursively(); dir.createDirectory();
    int cases = 0;
    for (double sr : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int ch : { 1, 2, 6 })
            for (auto fmt : { WavFormat::Int16, WavFormat::Int24, WavFormat::Int32, WavFormat::Float32 })
            {
                fx::Builder b (0.25, sr, ch, 7);
                for (int c = 0; c < ch; ++c) for (auto& v : b.a.ch[(size_t) c]) v = 0.9f * b.noise();
                if (fmt == WavFormat::Int32)
                {
                    b.a.exact.assign ((size_t) ch, {});
                    for (int c = 0; c < ch; ++c) for (size_t i = 0; i < b.a.ch[(size_t) c].size(); ++i) b.a.exact[(size_t) c].push_back ((std::int32_t) b.rng());
                }
                juce::String err;
                const auto f1 = dir.getChildFile ("src.wav"), f2 = dir.getChildFile ("cut.wav");
                CHECK (writeWavFile (f1, b.a, fmt, 0, b.a.length(), err), "write %s", err.toRawUTF8());
                auto src = decodeFile (f1, err);
                CHECK (src != nullptr, "decode %s", err.toRawUTF8());
                if (src == nullptr) continue;
                CHECK (matchSource (src->kind) == fmt, "kind mismatch at %d", (int) fmt);
                const Index s = 101, e = src->length() - 57;
                CHECK (writeWavFile (f2, *src, matchSource (src->kind), s, e, err), "export %s", err.toRawUTF8());
                auto cut = decodeFile (f2, err);
                CHECK (cut != nullptr, "decode cut %s", err.toRawUTF8());
                if (cut == nullptr) continue;
                CHECK (cut->length() == e - s && cut->channels() == ch && cut->sampleRate == sr, "shape %d/%d", (int) cut->length(), (int) (e - s));
                for (int c = 0; c < ch && cut->length() == e - s; ++c)
                {
                    CHECK (sameBits (cut->ch[(size_t) c], src->ch[(size_t) c].data() + s), "samples differ sr=%g ch=%d fmt=%d", sr, ch, (int) fmt);
                    if (fmt == WavFormat::Int32)
                        CHECK (std::equal (cut->exact[(size_t) c].begin(), cut->exact[(size_t) c].end(), b.a.exact[(size_t) c].begin() + s), "int32 bits differ");
                }
                // Byte level: the exported data chunk equals the same range of the source file.
                juce::MemoryBlock m1, m2; f1.loadFileAsData (m1); f2.loadFileAsData (m2);
                const int bytes = fmt == WavFormat::Int16 ? 2 : fmt == WavFormat::Int24 ? 3 : 4;
                const size_t header = encodeWav (b.a, fmt, 0, 0).size(), len = (size_t) ((e - s) * ch * bytes);
                CHECK (std::memcmp (static_cast<const char*> (m1.getData()) + header + (size_t) (s * ch * bytes),
                                    static_cast<const char*> (m2.getData()) + header, len) == 0, "PCM bytes differ fmt=%d ch=%d", (int) fmt, ch);
                ++cases;
            }
    std::printf ("round trips: %d rate/channel/format combinations\n", cases);

    // FLAC and AIFF written by JUCE, decoded by AQOREA.
    for (const char* ext : { "flac", "aiff" })
    {
        fx::Builder b (0.2, 44100, 2, 3);
        std::vector<std::vector<int>> pcm (2);
        for (int c = 0; c < 2; ++c) for (auto& v : b.a.ch[(size_t) c]) { const int q = (int) (b.rng() % 16777216) - 8388608; pcm[(size_t) c].push_back (q * 256); v = (float) q / 8388608.0f; }
        const auto f = dir.getChildFile (juce::String ("x.") + ext);
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        {
            std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (fm.findFormatForFileExtension (ext)->createWriterFor (os.get(), 44100, 2, 24, {}, 0));
            CHECK (w != nullptr, "no %s writer", ext);
            if (w == nullptr) continue;
            os.release();
            const int* p[] = { pcm[0].data(), pcm[1].data(), nullptr };
            w->write (p, (int) pcm[0].size());
        }
        juce::String err; auto src = decodeFile (f, err);
        CHECK (src != nullptr && src->length() == b.a.length(), "%s decode", ext);
        if (src != nullptr && src->length() == b.a.length())
            for (int c = 0; c < 2; ++c) CHECK (sameBits (src->ch[(size_t) c], b.a.ch[(size_t) c].data()), "%s not exact", ext);
    }

    // Bad input must fail cleanly.
    juce::String err;
    dir.getChildFile ("bad.wav").replaceWithText ("not audio");
    CHECK (decodeFile (dir.getChildFile ("bad.wav"), err) == nullptr && err.isNotEmpty(), "bad file accepted");
    CHECK (decodeFile (dir.getChildFile ("missing.wav"), err) == nullptr, "missing file accepted");
    CHECK (makeFileName ("AQOREA_{index}", 1, "a", -1, "s") == "AQOREA_001.wav", "default name");
    CHECK (! makeFileName ("../{name}", 1, "a/b", -1, "s").containsChar ('/'), "path escape");
    dir.deleteRecursively();
}

static void behaviour()
{
    Settings s;
    { fx::Builder b (1.0); const auto r = analyze (b.a, s); CHECK (r.regions.empty(), "silence produced %d regions", (int) r.regions.size()); }
    { Audio empty; CHECK (analyze (empty, s).regions.empty(), "empty audio"); }
    { fx::Builder b (0.001); b.a.ch[0][0] = 0.5f; analyze (b.a, s); CHECK (true, "tiny file"); }
    { // Tail: a decaying note must be kept until it is at least 50 dB down.
        fx::Builder b (8.0); b.note (0.2, 7.5, 220, 1.0);
        Settings m; m.mode = Mode::Musical; const auto r = analyze (b.a, m);
        CHECK (! r.regions.empty(), "no note");
        if (! r.regions.empty())
        {
            float after = 0, peak = 0;
            for (Index i = 0; i < b.a.length(); ++i) { peak = std::max (peak, std::abs (b.a.ch[0][(size_t) i])); if (i >= r.regions.back().end) after = std::max (after, std::abs (b.a.ch[0][(size_t) i])); }
            CHECK (after < peak * 0.0032f, "tail cut at %.1f dB", 20 * std::log10 (after / peak));
        }
        m.trimSilence = false; const auto full = analyze (b.a, m);
        CHECK (! full.regions.empty() && full.regions.back().end == b.a.length(), "trim off must keep file end");
    }
    { // Attack is never clipped: onset region starts at or before the true hit.
        fx::Builder b (2.0); b.kick (0.5); b.snare (1.2);
        const auto r = analyze (b.a, s);
        CHECK (r.regions.size() == 2, "expected 2, got %d", (int) r.regions.size());
        for (size_t i = 0; i < std::min<size_t> (2, r.regions.size()); ++i)
            CHECK (r.regions[i].start <= b.truth[i] + 24, "attack clipped by %d samples", (int) (r.regions[i].start - b.truth[i]));
    }
    { // Out-of-phase stereo must still be detected.
        fx::Builder b (1.5); b.kick (0.3); for (size_t i = 0; i < b.a.ch[0].size(); ++i) b.a.ch[1][i] = -b.a.ch[0][i];
        CHECK (analyze (b.a, s).regions.size() == 1, "phase inverted stereo missed");
    }
    { // Level independence.
        fx::Builder b (3.0); for (int i = 0; i < 5; ++i) b.kick (0.1 + i * 0.5, 0.8f);
        auto quiet = b.a; for (auto& c : quiet.ch) for (auto& v : c) v *= 0.01f;
        CHECK (analyze (b.a, s).regions.size() == analyze (quiet, s).regions.size(), "level changes result");
    }
    { // Pitch is metadata only.
        for (double hz : { 55.0, 220.0, 440.0, 987.77 })
        {
            fx::Builder b (1.0); b.note (0.1, 0.8, hz, 1.0);
            const float p = detectPitchHz (b.a, b.truth[0], b.a.length());
            CHECK (std::abs (p - hz) / hz < 0.01, "pitch %.1f read as %.1f", hz, p);
        }
        fx::Builder n (1.0); n.hat (0.1, 3, 0.8); CHECK (detectPitchHz (n.a, n.truth[0], n.a.length()) == 0, "noise given a pitch");
        CHECK (hzToMidi (440) == 69 && midiName (60) == "C3", "midi naming");
    }
    { std::atomic<bool> stop { true }; fx::Builder b (2.0); b.kick (0.1); CHECK (analyze (b.a, s, &stop).cancelled, "cancel ignored"); }
    { // Long recording.
        fx::Builder b (600.0, 48000, 2); for (int i = 0; i < 1190; ++i) b.kick (0.1 + i * 0.5);
        const auto r = analyze (b.a, s);
        std::printf ("10 min stereo 48 kHz: %d of 1190 events in %.2f s\n", (int) r.regions.size(), r.elapsedMs / 1000.0);
        CHECK (r.regions.size() == 1190, "long file count %d", (int) r.regions.size());
    }
}

// With file arguments, analyse your own audio and print what was found.
static int analyseFiles (int argc, char** argv)
{
    int bad = 0;
    for (int i = 1; i < argc; ++i)
    {
        juce::String err;
        const auto a = decodeFile (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[i])), err);
        if (a == nullptr) { std::printf ("%s: %s\n", argv[i], err.toRawUTF8()); ++bad; continue; }
        std::printf ("%s: %g Hz, %d ch, %lld samples\n", argv[i], a->sampleRate, a->channels(), a->length());
        for (int m = 0; m < 3; ++m)
        {
            Settings s; s.mode = (Mode) m;
            const auto r = analyze (*a, s);
            std::printf ("  %-9s %d regions:", m == 0 ? "transient" : m == 1 ? "musical" : "texture", (int) r.regions.size());
            for (size_t k = 0; k < std::min<size_t> (r.regions.size(), 16); ++k)
                std::printf (" %.3f", (double) r.regions[k].onset / a->sampleRate);
            std::printf ("%s\n", r.regions.size() > 16 ? " ..." : "");
        }
    }
    return bad == 0 ? 0 : 1;
}

int main (int argc, char** argv)
{
    if (argc > 1) return analyseFiles (argc, argv);

    detectionReport (fx::all(), "Detection on synthetic fixtures (default settings per mode)");
    detectionReport (fx::hard(), "Hard cases (measured, not required to pass)");
    behaviour();
    roundTrips();
    std::printf ("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
