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

struct Score { int tp = 0, fp = 0, fn = 0; double meanMs = 0, maxMs = 0; };

static Score score (const std::vector<Region>& regions, const std::vector<Index>& truth, double sr, double tolMs)
{
    Score sc;
    std::vector<bool> used (regions.size(), false);
    double sum = 0;
    for (auto t : truth)
    {
        int best = -1; double bd = tolMs;
        for (size_t i = 0; i < regions.size(); ++i)
        {
            const double d = std::abs ((double) (regions[i].onset - t)) * 1000.0 / sr;
            if (! used[i] && d <= bd) { bd = d; best = (int) i; }
        }
        if (best < 0) ++sc.fn; else { used[(size_t) best] = true; ++sc.tp; sum += bd; sc.maxMs = std::max (sc.maxMs, bd); }
    }
    sc.fp = (int) regions.size() - sc.tp;
    sc.meanMs = sc.tp ? sum / sc.tp : 0.0;
    return sc;
}

static void printTotal (const char* label, const Score& t)
{
    std::printf ("  %-10s TP %d, FP %d, FN %d, precision %.3f, recall %.3f\n", label, t.tp, t.fp, t.fn,
                 t.tp + t.fp ? (double) t.tp / (t.tp + t.fp) : 0.0, t.tp + t.fn ? (double) t.tp / (t.tp + t.fn) : 0.0);
}

// Scores the manual mode that suits each fixture and Auto, side by side.
static void detectionReport (const std::vector<fx::Fixture>& set, const char* title, bool enforce)
{
    std::printf ("\n%s\n", title);
    std::printf ("%-34s %5s | %-13s | %-13s %9s\n", "fixture", "truth", "manual FP FN", "auto   FP FN", "auto max ms");
    Score manual, automatic;
    for (auto& f : set)
    {
        Score got[2];
        for (int pass = 0; pass < 2; ++pass)
        {
            Settings s; s.mode = pass == 0 ? (Mode) f.mode : Mode::Auto;
            const auto r = analyze (f.audio, s);
            const auto again = analyze (f.audio, s);
            CHECK (r.regions.size() == again.regions.size(), "%s not deterministic", f.name.c_str());
            for (size_t i = 0; i < std::min (r.regions.size(), again.regions.size()); ++i)
                CHECK (r.regions[i].start == again.regions[i].start && r.regions[i].end == again.regions[i].end, "%s not deterministic", f.name.c_str());
            got[pass] = score (r.regions, f.truth, f.audio.sampleRate, f.tolMs);
            auto& total = pass == 0 ? manual : automatic;
            total.tp += got[pass].tp; total.fp += got[pass].fp; total.fn += got[pass].fn;

            for (auto& g : r.regions)
            {
                CHECK (g.start >= 0 && g.start <= g.onset && g.onset < g.end && g.end <= f.audio.length(), "%s bad bounds", f.name.c_str());
                const auto y = slice (f.audio, g.start, g.end);
                CHECK (y.length() == g.size() && y.channels() == f.audio.channels() && y.sampleRate == f.audio.sampleRate, "%s slice shape", f.name.c_str());
                for (int c = 0; c < y.channels(); ++c)
                    CHECK (sameBits (y.ch[(size_t) c], f.audio.ch[(size_t) c].data() + g.start), "%s slice altered samples", f.name.c_str());
            }
        }
        std::printf ("%-34s %5d |      %3d %3d  |      %3d %3d  %9.2f\n", f.name.c_str(), (int) f.truth.size(),
                     got[0].fp, got[0].fn, got[1].fp, got[1].fn, got[1].maxMs);
        if (enforce)
            CHECK (got[1].fn <= f.autoMissed && got[1].fp <= f.autoExtra, "%s: Auto got worse (missed %d, extra %d)", f.name.c_str(), got[1].fn, got[1].fp);
    }
    printTotal ("manual", manual);
    printTotal ("auto", automatic);
}

static std::string manifest()
{
    std::string out = "fixture,source,sample_rate,channels,manual_mode,tolerance_ms,expected_regions,auto_max_missed,auto_max_extra,expected_tail,truth_seconds\n";
    auto add = [&out] (const std::vector<fx::Fixture>& set, const char* source)
    {
        const char* modes[] = { "transient", "musical", "texture" };
        for (auto& f : set)
        {
            Settings s; s.mode = Mode::Auto;
            int overlapping = 0;
            const auto r = analyze (f.audio, s);
            for (size_t i = 0; i + 1 < r.regions.size(); ++i) overlapping += r.regions[i].end > r.regions[i + 1].start ? 1 : 0;
            char line[256];
            std::snprintf (line, sizeof line, "\"%s\",%s,%g,%d,%s,%g,%d,%d,%d,%s,", f.name.c_str(), source, f.audio.sampleRate,
                           f.audio.channels(), modes[f.mode], f.tolMs, (int) f.truth.size(), f.autoMissed, f.autoExtra,
                           overlapping > 0 ? "overlaps next event" : "ends before next event");
            out += line;
            for (size_t i = 0; i < f.truth.size(); ++i)
            {
                std::snprintf (line, sizeof line, "%s%.3f", i ? ";" : "", (double) f.truth[i] / f.audio.sampleRate);
                out += line;
            }
            out += '\n';
        }
    };
    add (fx::all(), "synthetic");
    add (fx::hard(), "synthetic-hard");
    add (fx::heldOut(), "synthetic-held-out");
    return out;
}

// Scores your own recordings. Each audio file needs a text file next to it,
// same name plus ".onsets.txt", with one event time in seconds per line.
static int evaluateFolder (const juce::File& folder)
{
    Score manual, automatic;
    int files = 0;
    for (auto& f : folder.findChildFiles (juce::File::findFiles, true, "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg"))
    {
        const auto marks = f.getSiblingFile (f.getFileNameWithoutExtension() + ".onsets.txt");
        if (! marks.existsAsFile()) continue;
        juce::String err;
        const auto a = decodeFile (f, err);
        if (a == nullptr) { std::printf ("%s: %s\n", f.getFileName().toRawUTF8(), err.toRawUTF8()); continue; }
        std::vector<Index> truth;
        for (auto& line : juce::StringArray::fromLines (marks.loadFileAsString()))
            if (line.trim().isNotEmpty()) truth.push_back ((Index) (line.getDoubleValue() * a->sampleRate));
        ++files;
        for (int pass = 0; pass < 2; ++pass)
        {
            Settings s; s.mode = pass == 0 ? Mode::Transient : Mode::Auto;
            const auto sc = score (analyze (*a, s).regions, truth, a->sampleRate, 30.0);
            std::printf ("%-40s %-9s truth %d, FP %d, FN %d, max %.1f ms\n", f.getFileName().toRawUTF8(),
                         pass == 0 ? "transient" : "auto", (int) truth.size(), sc.fp, sc.fn, sc.maxMs);
            auto& total = pass == 0 ? manual : automatic;
            total.tp += sc.tp; total.fp += sc.fp; total.fn += sc.fn;
        }
    }
    if (files == 0) { std::printf ("No audio files with a matching .onsets.txt in that folder.\n"); return 1; }
    printTotal ("transient", manual);
    printTotal ("auto", automatic);
    return 0;
}

// Full tails: overlapping decays, sustain, reverb and close hits.
static void tails()
{
    Settings full; full.mode = Mode::Auto;
    Settings cut = full; cut.tail = TailPolicy::NextEvent;

    { // A long note with a kick in the middle of it.
        fx::Builder b (8.0); b.note (0.2, 6.0, 220, 1.0); b.kick (1.0);
        const auto f = analyze (b.a, full), c = analyze (b.a, cut);
        CHECK (f.regions.size() == 2 && c.regions.size() == 2, "expected note and kick, got %d / %d", (int) f.regions.size(), (int) c.regions.size());
        if (f.regions.size() == 2 && c.regions.size() == 2)
        {
            CHECK (c.regions[0].end <= c.regions[1].start, "cut policy must not overlap");
            CHECK (f.regions[0].end > f.regions[1].start + 48000, "full tail stopped %.2f s", (double) f.regions[0].end / 48000);
            CHECK (f.regions[0].end >= (Index) (4.0 * 48000), "note tail cut at %.2f s", (double) f.regions[0].end / 48000);
            CHECK (f.regions[0].cutByNext, "overlap not reported");
            const auto y = slice (b.a, f.regions[0].start, f.regions[0].end);
            CHECK (sameBits (y.ch[0], b.a.ch[0].data() + f.regions[0].start), "overlapping region altered");
        }
    }
    { // Sustain without decay must run to the longest tail, not stop at the next hit.
        fx::Builder b (12.0); b.note (0.2, 11.0, 330, 0.02); b.snare (1.0, 0.9f);
        Settings s = full; s.maxTailMs = 4000;
        const auto f = analyze (b.a, s);
        CHECK (! f.regions.empty() && std::abs (f.regions[0].size() - (Index) (4.0 * 48000)) < 4800,
               "sustained tail %.2f s", f.regions.empty() ? 0.0 : (double) f.regions[0].size() / 48000);
    }
    { // Reverb-like noise tail under the next hit.
        fx::Builder b (6.0); b.snare (0.2); b.add (0.2, 3.0, [&b] (double t) { return 0.15f * b.noise() * (float) std::exp (-t * 2.0); }, false); b.kick (0.7);
        const auto f = analyze (b.a, full);
        CHECK (f.regions.size() == 2 && f.regions[0].end > (Index) (1.8 * 48000), "reverb tail ends at %.2f s",
               f.regions.empty() ? 0.0 : (double) f.regions[0].end / 48000);
    }
    { // A short decaying hit must not drag in the rest of a long loop.
        fx::Builder b (20.0); for (int i = 0; i < 38; ++i) b.kick (0.1 + i * 0.5);
        const auto f = analyze (b.a, full);
        for (auto& r : f.regions) CHECK (r.size() < (Index) (1.6 * 48000), "kick one-shot is %.2f s", (double) r.size() / 48000);
    }
    // Full never ends earlier than cut, and both start at the same sample.
    for (auto& set : { fx::all(), fx::hard(), fx::heldOut() })
        for (auto& fixture : set)
        {
            const auto f = analyze (fixture.audio, full), c = analyze (fixture.audio, cut);
            CHECK (f.regions.size() == c.regions.size(), "%s: policy changed detection", fixture.name.c_str());
            for (size_t i = 0; i < std::min (f.regions.size(), c.regions.size()); ++i)
                CHECK (f.regions[i].start == c.regions[i].start && f.regions[i].end >= c.regions[i].end, "%s: full tail shorter", fixture.name.c_str());
        }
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

    // 8-bit sources export as 8-bit and stay exact, for every channel count.
    for (int ch : { 1, 2, 6 })
    {
        fx::Builder b (0.1, 22050, ch, 5);
        for (auto& c : b.a.ch) for (auto& v : c) v = (float) ((int) (b.rng() % 256) - 128) / 128.0f;
        juce::String err;
        const auto f1 = dir.getChildFile ("s8.wav"), f2 = dir.getChildFile ("c8.wav");
        CHECK (writeWavFile (f1, b.a, WavFormat::UInt8, 0, b.a.length(), err), "write 8-bit");
        auto src = decodeFile (f1, err);
        CHECK (src != nullptr && src->kind == SampleKind::Int8 && matchSource (src->kind) == WavFormat::UInt8, "8-bit kind");
        if (src == nullptr) continue;
        CHECK (src->ch == b.a.ch, "8-bit decode differs");
        CHECK (writeWavFile (f2, *src, matchSource (src->kind), 3, src->length() - 2, err), "export 8-bit");
        auto cut = decodeFile (f2, err);
        CHECK (cut != nullptr && cut->kind == SampleKind::Int8 && cut->ch == slice (*src, 3, src->length() - 2).ch, "8-bit export differs");
    }

    // Float files keep every bit, including values outside full scale.
    {
        Audio a; a.sampleRate = 48000; a.kind = SampleKind::Float32;
        a.ch = { { 0.0f, -0.0f, 1.0f, -1.0f, 1.75f, -3.5f, 1.0e-40f, 1.0e-7f, 0.333333343f } };
        juce::String err;
        const auto f = dir.getChildFile ("float.wav");
        CHECK (writeWavFile (f, a, WavFormat::Float32, 0, a.length(), err), "write float");
        auto back = decodeFile (f, err);
        CHECK (back != nullptr && back->length() == a.length() && sameBits (back->ch[0], a.ch[0].data()), "float bits changed");
        std::atomic<bool> stop { true };
        CHECK (decodeFile (f, err, &stop) == nullptr && err.isEmpty(), "cancelled decode");
    }

    // FLAC and AIFF written by JUCE, decoded by AQOREA.
    for (const char* ext : { "flac", "aiff" })
    for (int bits : { 16, 24 })
    {
        fx::Builder b (0.2, 44100, 2, 3);
        std::vector<std::vector<int>> pcm (2);
        const int half = 1 << (bits - 1);
        for (int c = 0; c < 2; ++c) for (auto& v : b.a.ch[(size_t) c])
        { const int q = (int) (b.rng() % (unsigned) (2 * half)) - half; pcm[(size_t) c].push_back (q * (1 << (32 - bits))); v = (float) q / (float) half; }
        const auto f = dir.getChildFile (juce::String ("x") + juce::String (bits) + "." + ext);
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        {
            std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (fm.findFormatForFileExtension (ext)->createWriterFor (os.get(), 44100, 2, bits, {}, 0));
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
        for (int m = 0; m < 4; ++m)
        {
            Settings s; s.mode = (Mode) m;
            const auto r = analyze (*a, s);
            std::printf ("  %-9s %d regions:", m == 0 ? "transient" : m == 1 ? "musical" : m == 2 ? "texture" : "auto", (int) r.regions.size());
            for (size_t k = 0; k < std::min<size_t> (r.regions.size(), 16); ++k)
                std::printf (" %.3f", (double) r.regions[k].onset / a->sampleRate);
            std::printf ("%s\n", r.regions.size() > 16 ? " ..." : "");
        }
    }
    return bad == 0 ? 0 : 1;
}

int main (int argc, char** argv)
{
    if (argc == 2 && std::strcmp (argv[1], "--manifest") == 0) { std::fputs (manifest().c_str(), stdout); return 0; }
    if (argc == 3 && std::strcmp (argv[1], "--eval") == 0)
        return evaluateFolder (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[2])));
    if (argc > 1) return analyseFiles (argc, argv);

    detectionReport (fx::all(), "Regression fixtures (synthetic)", true);
    detectionReport (fx::hard(), "Hard cases (Auto held to measured limits)", true);
    detectionReport (fx::heldOut(), "Held-out variations (reported only)", false);
    CHECK (juce::File (AQ_MANIFEST).loadFileAsString().removeCharacters ("\r") == juce::String (manifest()),
           "tests/manifest.csv is out of date: regenerate with aq_tests --manifest");
    tails();
    behaviour();
    roundTrips();
    std::printf ("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
