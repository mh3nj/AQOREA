// Drives the real processor and editor without a DAW.
// Usage: aq_plugin_tests [screenshot-folder]
#include "Editor.h"
#include "Fixtures.h"
#include <cstdio>
#include <thread>

using namespace aq;
static int failures = 0, checks = 0;
#define CHECK(cond, msg) do { ++checks; if (! (cond)) { ++failures; std::printf ("FAIL line %d: %s\n", __LINE__, msg); } } while (0)

static bool pumpUntil (std::function<bool()> done, int ms = 20000)
{
    const auto t0 = juce::Time::getMillisecondCounter();
    while (! done())
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        if (juce::Time::getMillisecondCounter() - t0 > (juce::uint32) ms) return false;
    }
    return true;
}

// Sends the input buffer through the processor in blocks and returns the output.
static juce::AudioBuffer<float> run (Processor& p, const juce::AudioBuffer<float>& in, int block, juce::MidiBuffer midi = {})
{
    juce::AudioBuffer<float> out (in);
    for (int pos = 0; pos < in.getNumSamples(); pos += block)
    {
        const int n = std::min (block, in.getNumSamples() - pos);
        juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), out.getNumChannels(), pos, n);
        juce::MidiBuffer m;
        m.addEvents (midi, pos, n, -pos);
        p.processBlock (view, m);
    }
    return out;
}

static std::shared_ptr<Audio> demo (double sr)
{
    fx::Builder b (4.6, sr);
    b.kick (0.10); b.hat (0.55, 110, 0.07); b.snare (0.85); b.hat (1.30, 7, 0.55);
    b.kick (1.95); b.note (2.45, 0.9, 220, 2.5); b.note (3.45, 1.0, 329.63, 3.0);
    for (auto& c : b.a.ch) for (auto& v : c) v = (float) quantize (v, 8388608.0) / 8388608.0f;
    b.a.kind = SampleKind::Int24;
    return std::make_shared<Audio> (b.a);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("aqorea_plugin_tests");
    dir.deleteRecursively(); dir.createDirectory();

    for (double sr : { 44100.0, 48000.0, 96000.0 })
    for (int block : { 1, 64, 441, 2048 })
    {
        Processor p;
        p.setRateAndBufferSizeDetails (sr, block);
        p.prepareToPlay (sr, block);
        auto src = demo (sr);
        p.session.adoptAudio (src, {});
        const Index len = 3000;
        const auto id = p.session.addRegion (1000 + (Index) (0.1 * sr), 1000 + (Index) (0.1 * sr) + len);

        // Input passes through untouched when nothing plays.
        juce::AudioBuffer<float> in (2, (int) len + 512);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < in.getNumSamples(); ++i) in.setSample (c, i, 0.001f * (float) (i % 97));
        auto out = run (p, in, block);
        bool same = true;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < in.getNumSamples(); ++i) same = same && out.getSample (c, i) == in.getSample (c, i);
        CHECK (same, "pass-through altered the input");

        // Preview at the source rate is a bit exact copy.
        p.session.select (id);
        p.session.playSelected (false);
        in.clear();
        out = run (p, in, block);
        const auto& r = p.session.regions.front();
        same = true;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < in.getNumSamples(); ++i)
                same = same && out.getSample (c, i) == (i < len ? src->ch[(size_t) c][(size_t) (r.start + i)] : 0.0f);
        CHECK (same, "preview differs from source");

        // MIDI trigger, sample accurate, and the note does not change pitch.
        p.session.regions.front().midiNote = 36;
        p.session.commit();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 137);
        midi.addEvent (juce::MidiMessage::noteOff (1, 36), 200);
        out = run (p, in, block, midi);
        same = true;
        for (int i = 0; i < in.getNumSamples(); ++i)
        {
            const float want = i >= 137 && i - 137 < len ? src->ch[0][(size_t) (r.start + i - 137)] : 0.0f;
            same = same && out.getSample (0, i) == want;
        }
        CHECK (same, "MIDI playback differs from source");
    }

    { // Preview at a different host rate keeps the pitch.
        Processor p;
        p.setRateAndBufferSizeDetails (48000, 256);
        p.prepareToPlay (48000, 256);
        fx::Builder b (1.0, 44100, 1);
        for (Index i = 0; i < b.a.length(); ++i) b.a.ch[0][(size_t) i] = 0.5f * (float) std::sin (fx::kTau * 1000.0 * (double) i / 44100.0);
        p.session.adoptAudio (std::make_shared<Audio> (b.a), {});
        p.session.playSource();
        juce::AudioBuffer<float> in (2, 24000); in.clear();
        const auto out = run (p, in, 256);
        int crossings = 0;
        for (int i = 4800; i < 4800 + 14400; ++i) crossings += out.getSample (0, i - 1) < 0 && out.getSample (0, i) >= 0 ? 1 : 0;
        CHECK (std::abs (crossings - 300) <= 1, "pitch changed with host rate");
        CHECK (out.getSample (1, 5000) == out.getSample (0, 5000), "mono must reach both outputs");
    }

    { // Capture records exactly what arrived, before preview is mixed in.
        Processor p;
        p.setRateAndBufferSizeDetails (48000, 512);
        p.prepareToPlay (48000, 512);
        juce::AudioBuffer<float> in (2, 48000);
        juce::Random rnd (3);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < in.getNumSamples(); ++i) in.setSample (c, i, rnd.nextFloat() - 0.5f);
        run (p, in, 512);
        CHECK (p.session.source == nullptr, "captured without being asked");
        p.startCapture();
        for (int pos = 0; pos < 48000; pos += 4800)
        {
            juce::AudioBuffer<float> part (2, 4800);
            for (int c = 0; c < 2; ++c) part.copyFrom (c, 0, in, c, pos, 4800);
            run (p, part, 480);
            juce::Thread::sleep (20);
        }
        p.stopCapture();
        CHECK (pumpUntil ([&] { return ! p.session.savingCapture; }), "capture saved");
        auto a = p.session.source;
        CHECK (a != nullptr && a->length() == 48000 && a->channels() == 2, "capture length");
        if (a != nullptr && a->length() == 48000)
        {
            bool same = true;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 48000; ++i) same = same && a->ch[(size_t) c][(size_t) i] == in.getSample (c, i);
            CHECK (same, "capture altered samples");
            juce::String e;
            auto disk = decodeFile (p.session.sourceFile, e);
            CHECK (disk != nullptr && disk->ch == a->ch, "capture file differs");
        }
        p.session.sourceFile.deleteFile();
    }

    // Full workflow: import, extract, edit, undo, export, save, reload.
    const auto srcFile = dir.getChildFile ("demo loop.wav");
    {
        auto a = demo (48000);
        juce::String e;
        CHECK (writeWavFile (srcFile, *a, WavFormat::Int24, 0, a->length(), e), "write demo");
    }
    juce::MemoryBlock state;
    std::vector<Region> saved;
    {
        Processor p;
        p.setRateAndBufferSizeDetails (48000, 512);
        p.prepareToPlay (48000, 512);
        auto& s = p.session;
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        ed->setVisible (true);
        const auto shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]) : juce::File();
        auto snap = [&] (const juce::String& n)
        {
            if (shots == juce::File()) return;
            juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
            shots.createDirectory();
            const auto f = shots.getChildFile (n + ".png");
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), os);
        };
        CHECK (ed->getWidth() == 1120 && ed->getHeight() == 720, "default editor size");
        snap ("empty");
        s.loadFile (srcFile);
        CHECK (pumpUntil ([&] { return s.source != nullptr; }), "load");
        s.extract();
        CHECK (pumpUntil ([&] { return ! s.analyzing; }), "extract");
        CHECK (s.regions.size() == 7, "expected 7 one-shots");
        if (s.regions.size() < 3) return 1;
        const auto first = s.regions;
        s.extract();
        CHECK (pumpUntil ([&] { return ! s.analyzing; }), "extract again");
        CHECK (s.regions.size() == first.size(), "repeat extraction differs");
        s.select (s.regions[2].id);
        CHECK (s.verifySelected().startsWith ("Verified"), "verify");
        snap ("simple");

        const auto n = s.regions.size();
        s.duplicateSelected(); CHECK (s.regions.size() == n + 1, "duplicate");
        s.removeSelected();    CHECK (s.regions.size() == n, "delete");
        s.undo();              CHECK (s.regions.size() == n + 1, "undo");
        s.redo();              CHECK (s.regions.size() == n, "redo");
        s.addMarker (s.regions[0].start + 2000); CHECK (s.regions.size() == n + 1, "marker split");
        s.undo();
        s.select (s.regions[1].id);
        s.beginEdit(); s.find (s.regions[1].id)->name = "My Hat"; s.find (s.regions[1].id)->manual = true; s.commit();
        s.extract();
        CHECK (pumpUntil ([&] { return ! s.analyzing; }), "extract with manual");
        bool kept = false;
        for (auto& r : s.regions) kept = kept || r.name == "My Hat";
        CHECK (kept, "manual region lost on re-extract");

        s.selectAll();
        s.mapSelectedToPads (36);
        const auto out = dir.getChildFile ("export");
        s.exportRegions (out, false);
        CHECK (pumpUntil ([&] { return ! s.exporting; }), "export");
        CHECK (out.findChildFiles (juce::File::findFiles, false, "*.wav").size() == (int) s.regions.size(), "export count");
        for (size_t i = 0; i < s.regions.size(); ++i)
        {
            juce::String e;
            auto back = decodeFile (out.getChildFile (juce::String (s.regions[i].name) + ".wav"), e);
            CHECK (back != nullptr && back->kind == SampleKind::Int24, "export format");
            if (back != nullptr) CHECK (back->ch == slice (*s.source, s.regions[i].start, s.regions[i].end).ch, "export samples");
        }
        s.exportRegions (out, false); // must not overwrite
        CHECK (pumpUntil ([&] { return ! s.exporting; }), "export twice");
        CHECK (out.findChildFiles (juce::File::findFiles, false, "*.wav").size() == 2 * (int) s.regions.size(), "overwrote files");
        s.exportOriginal (dir.getChildFile ("original"));
        CHECK (pumpUntil ([&] { return ! s.exporting; }), "original saved");
        CHECK (dir.getChildFile ("original").getChildFile ("demo loop.wav").hasIdenticalContentTo (srcFile), "original copy differs");

        s.advanced = true;
        s.select (s.regions[2].id);
        ed->resized(); s.sendChangeMessage();
        snap ("advanced");
        for (int t = 1; t < kThemes; ++t)
        {
            s.theme = t; s.advanced = false; ed->resized(); s.sendChangeMessage();
            snap ("theme-" + juce::String (t));
        }
        s.theme = 0; s.advanced = true; ed->setSize (940, 620); s.sendChangeMessage();
        snap ("advanced-min");

        saved = s.regions;
        p.getStateInformation (state);
        CHECK (state.getSize() < 20000, "state holds audio");
        ed.reset();
        ed.reset (p.createEditor()); // close and reopen
        CHECK (ed != nullptr, "reopen");
    }
    {
        Processor p;
        p.prepareToPlay (48000, 512);
        p.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (pumpUntil ([&] { return p.session.source != nullptr; }), "restore source");
        CHECK (p.session.regions.size() == saved.size(), "restore count");
        for (size_t i = 0; i < std::min (saved.size(), p.session.regions.size()); ++i)
        {
            const auto& a = saved[i]; const auto& b = p.session.regions[i];
            CHECK (a.start == b.start && a.end == b.end && a.name == b.name && a.midiNote == b.midiNote, "restore values");
        }
        p.setStateInformation ("garbage", 7);
        CHECK (p.session.regions.size() == saved.size(), "garbage state changed session");
    }
    { // Missing source keeps the one-shot list.
        srcFile.deleteFile();
        Processor p;
        p.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (pumpUntil ([&] { return ! p.session.loading; }), "missing load");
        CHECK (p.session.source == nullptr && p.session.regions.size() == saved.size() && p.session.statusIsError, "missing source handling");
    }
    { // Destroying the plugin while it works must not crash.
        juce::String e; auto a = demo (48000); writeWavFile (srcFile, *a, WavFormat::Int24, 0, a->length(), e);
        for (int i = 0; i < 25; ++i) { Processor p; p.session.adoptAudio (a, srcFile); p.session.extract(); }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    }
    { // Regressions found in review.
        Processor p;
        p.prepareToPlay (48000, 512);
        auto& s = p.session;
        auto a = demo (48000);
        for (auto& c : a->ch) for (auto& v : c) v = (float) quantize (v * 0.002f, 8388608.0) / 8388608.0f; // -54 dB and lower
        s.adoptAudio (a, {});
        s.addMarker ((Index) (2.45 * 48000));
        CHECK (s.regions.size() == 1 && s.regions[0].size() > 20000, "marker on a quiet file cut too short");
        s.removeSelected();
        s.extract();
        CHECK (pumpUntil ([&] { return ! s.analyzing; }), "extract quiet");
        s.select (s.regions[1].id);
        s.beginEdit(); s.find (s.regions[1].id)->name = "Kick"; s.commit();
        s.select (s.regions[2].id); s.mapSelectedToPads (40);
        const auto count = s.regions.size();
        s.extract();
        CHECK (pumpUntil ([&] { return ! s.analyzing; }), "re-extract");
        int named = 0, mapped = 0; std::set<std::string> names;
        for (auto& r : s.regions) { named += r.name == "Kick"; mapped += r.midiNote == 40; names.insert (r.name); }
        CHECK (named == 1 && mapped == 1 && s.regions.size() == count, "rename or mapping lost on re-extract");
        CHECK (names.size() == s.regions.size(), "duplicate names");
        s.select (s.regions[0].id);
        s.exportFormat = (int) WavFormat::Int16;
        CHECK (! s.verifySelected().startsWith ("Verified"), "lossy export reported as verified");
        s.exportFormat = -1;
        CHECK (s.verifySelected().startsWith ("Verified"), "exact export not verified");

        s.exportRegions (dir.getChildFile ("closing"), false);
    }
    CHECK (dir.getChildFile ("closing").findChildFiles (juce::File::findFiles, false, "*.wav").size() == 7, "export dropped on close");
    {
        Processor p;
        p.prepareToPlay (48000, 512);
        p.session.loadFile (srcFile);
        CHECK (pumpUntil ([&] { return ! p.session.loading; }), "load");
        p.session.extract(); p.session.restore (p.session.save());
        CHECK (pumpUntil ([&] { return ! p.session.loading; }) && ! p.session.analyzing, "flags stuck after restore");

        juce::MemoryBlock off;
        std::thread t ([&] { p.getStateInformation (off); p.setStateInformation (off.getData(), (int) off.getSize()); });
        t.join(); // the message thread is blocked here, so this must not wait for it
        CHECK (off.getSize() > 0, "off-thread state");
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100); // let the queued restore run first
        CHECK (pumpUntil ([&] { return ! p.session.loading; }), "queued restore");

        p.startCapture();
        juce::AudioBuffer<float> in (2, 4800); in.clear(); in.setSample (0, 10, std::numeric_limits<float>::quiet_NaN());
        run (p, in, 480);
        p.stopCapture();
        CHECK (pumpUntil ([&] { return ! p.session.savingCapture; }), "NaN capture saved");
        juce::String e;
        CHECK (p.session.statusIsError && decodeFile (p.session.sourceFile, e) != nullptr, "capture with NaN must reload");
        p.session.sourceFile.deleteFile();

        const auto low = dir.getChildFile ("low.wav");
        Audio tiny; tiny.sampleRate = 40; tiny.ch = { std::vector<float> (400, 0.5f) };
        writeWavFile (low, tiny, WavFormat::Int16, 0, 400, e);
        CHECK (decodeFile (low, e) == nullptr, "40 Hz accepted");
        analyze (tiny, Settings{}); // must not crash
    }
    writeWavFile (srcFile, *demo (48000), WavFormat::Int24, 0, demo (48000)->length(), *std::make_unique<juce::String>());
    { // Capture never loses input without saying so.
        Processor p;
        p.setRateAndBufferSizeDetails (48000, 512);
        p.prepareToPlay (48000, 512);
        juce::AudioBuffer<float> in (2, 512); in.clear(); in.setSample (0, 0, 0.5f);
        p.startCapture();
        p.processBlock (in, *std::make_unique<juce::MidiBuffer>());
        p.recorder.lockForTest().lock(); // the audio thread finds the lock taken
        std::thread t ([&] { juce::MidiBuffer m; p.processBlock (in, m); });
        t.join();
        p.recorder.lockForTest().unlock();
        CHECK (p.recorder.lostSamples() == 512 && p.recorder.overflowed(), "lock contention not reported");
        p.stopCapture();
        CHECK (pumpUntil ([&] { return ! p.session.savingCapture; }), "save");
        CHECK (p.session.statusIsError && p.session.status.contains ("gaps"), "gap not shown");
        CHECK (p.session.source != nullptr && p.session.source->length() == 512, "kept part");
        p.session.sourceFile.deleteFile();

        p.startCapture(); // more than the ring holds in one block
        juce::AudioBuffer<float> huge (2, 48000 * 5); huge.clear();
        juce::MidiBuffer m;
        p.processBlock (huge, m);
        CHECK (p.recorder.lostSamples() == huge.getNumSamples(), "overflow not counted");
        p.processBlock (in, m);
        p.stopCapture();
        CHECK (pumpUntil ([&] { return ! p.session.savingCapture; }), "save 2");
        CHECK (p.session.status.contains ("gaps"), "overflow not shown");
        p.session.sourceFile.deleteFile();

        p.startCapture(); // a sample rate change ends the take before the new rate arrives
        p.processBlock (in, m);
        p.prepareToPlay (96000, 512);
        CHECK (pumpUntil ([&] { return ! p.recorder.isRecording() && ! p.session.savingCapture; }), "rate change");
        CHECK (p.session.source != nullptr && p.session.source->sampleRate == 48000 && p.session.source->length() == 512, "mixed rates");
        p.session.sourceFile.deleteFile();

        for (int i = 0; i < 20; ++i) // start and stop while the audio thread runs
        {
            std::atomic<bool> go { true };
            std::thread audio ([&] { juce::AudioBuffer<float> b (2, 64); b.clear(); while (go) p.recorder.push (b, 2); });
            p.recorder.start (2, 48000);
            juce::Thread::sleep (1);
            const auto got = p.recorder.stop();
            go = false; audio.join();
            CHECK (got == nullptr || (got->ch.size() == 2 && got->ch[0].size() == got->ch[1].size()), "race");
        }
    }
    { // Closing the plugin while a take is being saved, or while still recording, keeps it.
        const auto captures = Session::dataFolder().getChildFile ("Captures");
        const auto before = captures.findChildFiles (juce::File::findFiles, false, "*.wav");
        for (bool stopFirst : { true, false })
        {
            Processor p;
            p.prepareToPlay (48000, 512);
            juce::AudioBuffer<float> in (2, 4800); in.clear(); juce::MidiBuffer m;
            p.startCapture();
            p.processBlock (in, m);
            if (stopFirst) p.stopCapture();
        }
        auto after = captures.findChildFiles (juce::File::findFiles, false, "*.wav");
        CHECK (after.size() == before.size() + 2, "take lost on close");
        for (auto& f : after) if (! before.contains (f)) f.deleteFile();
    }
    { // A mono track hears both sides of a stereo source.
        Processor p;
        juce::AudioProcessor::BusesLayout mono;
        mono.inputBuses.add (juce::AudioChannelSet::mono()); mono.outputBuses.add (juce::AudioChannelSet::mono());
        CHECK (p.setBusesLayout (mono), "mono layout");
        p.prepareToPlay (48000, 64);
        auto a = std::make_shared<Audio>(); a->sampleRate = 48000;
        a->ch = { std::vector<float> (64, 0.25f), std::vector<float> (64, 0.75f) };
        p.session.adoptAudio (a, {});
        p.session.playSource();
        juce::AudioBuffer<float> io (1, 64); io.clear(); juce::MidiBuffer m;
        p.processBlock (io, m);
        CHECK (io.getSample (0, 10) == 0.5f, "mono downmix");
    }
    { // Tail policy: overlaps export correctly, hand-set ends stay, policy is saved.
        Processor p;
        p.prepareToPlay (48000, 512);
        auto& s = p.session;
        fx::Builder b (8.0); b.note (0.2, 6.0, 220, 1.0); b.kick (1.0); b.kick (2.0);
        for (auto& c : b.a.ch) for (auto& v : c) v = (float) quantize (v, 8388608.0) / 8388608.0f;
        b.a.kind = SampleKind::Int24;
        s.adoptAudio (std::make_shared<Audio> (b.a), {});
        CHECK (s.settings.mode == Mode::Auto && s.settings.tail == TailPolicy::Full, "new instance defaults");
        s.extract();
        CHECK (pumpUntil ([&] { return ! s.analyzing; }), "extract tails");
        CHECK (s.regions.size() == 3 && s.regions[0].end > s.regions[1].start, "no overlap");
        if (s.regions.size() == 3)
        {
            const auto out = dir.getChildFile ("overlap");
            s.exportRegions (out, false);
            CHECK (pumpUntil ([&] { return ! s.exporting; }), "export overlap");
            for (auto& r : s.regions)
            {
                juce::String e;
                auto back = decodeFile (out.getChildFile (juce::String (r.name) + ".wav"), e);
                CHECK (back != nullptr && back->ch == slice (*s.source, r.start, r.end).ch, "overlapping export differs");
            }
            const auto drag = s.writeDragFiles ({ s.regions[0].id, s.regions[1].id });
            CHECK (drag.size() == 2, "drag overlap");
            for (auto& f : drag) juce::File (f).deleteFile();

            s.select (s.regions[1].id);
            s.nudgeSelected (false, 5.0); // a hand-set end
            const Index handEnd = s.regions[1].end, fullEnd = s.regions[0].end;
            s.setTailPolicy (TailPolicy::NextEvent);
            CHECK (s.regions[0].end <= s.regions[1].start && s.regions[1].end == handEnd, "cut policy");
            s.undo(); CHECK (s.regions[0].end == fullEnd, "undo policy");
            s.redo();
            juce::MemoryBlock state; p.getStateInformation (state);
            Processor q; q.prepareToPlay (48000, 512);
            q.setStateInformation (state.getData(), (int) state.getSize());
            CHECK (q.session.settings.tail == TailPolicy::NextEvent && q.session.settings.mode == Mode::Auto, "policy not saved");

            // Re-extracting with a renamed long one-shot keeps the hits under its tail.
            s.setTailPolicy (TailPolicy::Full);
            s.beginEdit(); s.find (s.regions[0].id)->name = "Pad"; s.commit();
            s.extract();
            CHECK (pumpUntil ([&] { return ! s.analyzing; }), "re-extract overlap");
            CHECK (s.regions.size() == 3, "events under a tail were dropped");

            // A marker inside two overlapping regions splits the later one.
            const auto count = s.regions.size();
            s.addMarker (s.regions[1].start + 4800);
            CHECK (s.regions.size() == count + 1 && s.regions[2].start == s.regions[1].end, "marker in overlap");
        }
    }
    { // Projects saved by 1.0.0 keep their mode and their cut tails.
        juce::ValueTree old ("AQOREA");
        old.setProperty ("version", 1, nullptr);
        old.setProperty ("source", srcFile.getFullPathName(), nullptr);
        old.setProperty ("length", demo (48000)->length(), nullptr);
        old.setProperty ("rate", 48000.0, nullptr);
        old.setProperty ("mode", 1, nullptr);
        juce::ValueTree c ("R");
        c.setProperty ("s", 100, nullptr); c.setProperty ("e", 5000, nullptr); c.setProperty ("o", 120, nullptr);
        c.setProperty ("b", 4000, nullptr); c.setProperty ("n", "Old", nullptr); c.setProperty ("k", 36, nullptr);
        c.setProperty ("vl", 1, nullptr); c.setProperty ("vh", 127, nullptr);
        old.appendChild (c, nullptr);
        Processor p; p.prepareToPlay (48000, 512);
        p.session.restore (old);
        CHECK (pumpUntil ([&] { return p.session.source != nullptr; }), "old project");
        CHECK (p.session.settings.mode == Mode::Musical && p.session.settings.tail == TailPolicy::NextEvent, "old settings");
        CHECK (p.session.regions.size() == 1 && p.session.regions[0].end == 5000 && p.session.regions[0].midiNote == 36, "old regions");
    }
    { // A moved source can be located again, and only with the same audio.
        Processor p; p.prepareToPlay (48000, 512);
        auto& s = p.session;
        s.loadFile (srcFile);
        CHECK (pumpUntil ([&] { return ! s.loading; }), "load");
        s.addRegion (1000, 5000);
        auto state = s.save();
        const auto moved = dir.getChildFile ("moved.wav");
        srcFile.copyFileTo (moved);

        for (const char* path : { "C:\\Samples\\loop.wav", "/no/such/folder/loop.wav" })
        {
            state.setProperty ("source", path, nullptr);
            Processor q; q.prepareToPlay (48000, 512);
            q.session.restore (state);
            CHECK (pumpUntil ([&] { return ! q.session.loading; }), "missing");
            CHECK (q.session.sourceMissing && q.session.regions.size() == 1 && q.session.missingSourceName() == "loop.wav", "missing source lost work");
            // Editing with the source missing must not crash, and a failed Import keeps Locate.
            q.session.splitAt (q.session.regions[0].id, 2000);
            CHECK (q.session.addRegion (6000, 7000) == 0 && q.session.regions.size() == 1, "edit without source");
            q.session.loadFile (dir.getChildFile ("not there.wav"));
            CHECK (pumpUntil ([&] { return ! q.session.loading; }), "bad import");
            CHECK (q.session.sourceMissing && q.session.regions.size() == 1, "locate lost after bad import");
            CHECK (q.session.save()["source"].toString().replaceCharacter ('\\', '/') == juce::String (path).replaceCharacter ('\\', '/'), "path not preserved");

            auto other = demo (48000); other->ch[0][200] += 0.25f;
            juce::String e;
            writeWavFile (dir.getChildFile ("other.wav"), *other, WavFormat::Int24, 0, other->length(), e);
            q.session.relink (dir.getChildFile ("other.wav"));
            CHECK (pumpUntil ([&] { return ! q.session.loading; }), "relink wrong");
            CHECK (q.session.source == nullptr && q.session.statusIsError && q.session.regions.size() == 1, "wrong audio accepted");
            q.session.relink (moved);
            CHECK (pumpUntil ([&] { return ! q.session.loading; }), "relink");
            CHECK (q.session.source != nullptr && ! q.session.sourceMissing && q.session.sourceFile == moved && q.session.regions.size() == 1, "relink failed");
        }
        const auto project = dir.getChildFile ("My Project");
        s.copySourceTo (project);
        CHECK (pumpUntil ([&] { return ! s.exporting; }), "copy source");
        CHECK (s.sourceFile == project.getChildFile ("demo loop.wav") && s.sourceFile.hasIdenticalContentTo (srcFile), "source copy");
        CHECK (s.save()["source"].toString() == s.sourceFile.getFullPathName() && s.regions.size() == 1, "project not repointed");
    }
    { // Cancelling leaves nothing half done.
        Processor p; p.prepareToPlay (48000, 512);
        auto& s = p.session;
        fx::Builder b (120.0); for (int i = 0; i < 230; ++i) b.kick (0.1 + i * 0.5);
        s.adoptAudio (std::make_shared<Audio> (b.a), {});
        s.extract();
        s.cancelTask();
        CHECK (! s.analyzing && s.status.contains ("cancelled"), "cancel analysis");
        juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
        CHECK (s.regions.empty(), "cancelled analysis delivered");
        s.extract();
        CHECK (pumpUntil ([&] { return ! s.analyzing; }, 60000) && s.regions.size() == 230, "extract after cancel");

        const auto out = dir.getChildFile ("cancelled");
        s.exportRegions (out, false);
        s.cancelTask();
        CHECK (pumpUntil ([&] { return ! s.exporting; }), "cancel export");
        CHECK (out.findChildFiles (juce::File::findFiles, false, "*.wav").isEmpty() && s.status.contains ("cancelled"), "files left behind");

        s.loadFile (srcFile);
        s.cancelTask();
        CHECK (! s.loading && s.source != nullptr && s.regions.size() == 230, "cancel load changed the session");
    }
    { // MIDI mapping says what did not fit.
        Processor p; p.prepareToPlay (48000, 512);
        auto& s = p.session;
        s.adoptAudio (demo (48000), {});
        for (int i = 0; i < 4; ++i) s.addRegion (i * 1000, i * 1000 + 500);
        s.selectAll(); s.mapSelectedToPads (126);
        CHECK (s.statusIsError && s.status.contains ("2 did not fit") && s.regions[2].midiNote == -1, "mapping feedback");
    }
    { // Theme contrast (WCAG).
        auto lum = [] (std::uint32_t c)
        {
            auto ch = [] (double v) { v /= 255.0; return v <= 0.04045 ? v / 12.92 : std::pow ((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * ch ((c >> 16) & 255) + 0.7152 * ch ((c >> 8) & 255) + 0.0722 * ch (c & 255);
        };
        auto ratio = [&] (std::uint32_t a, std::uint32_t b) { const double x = lum (a), y = lum (b); return (std::max (x, y) + 0.05) / (std::min (x, y) + 0.05); };
        std::printf ("\n%-14s %10s %11s %12s %11s\n", "theme", "text/bg", "muted/surf", "onAccent/acc", "accent/surf");
        for (auto& t : kPalettes)
        {
            std::printf ("%-14s %10.2f %11.2f %12.2f %11.2f\n", t.name, ratio (t.text, t.bg), ratio (t.muted, t.surface), ratio (t.onAccent, t.accent), ratio (t.accent, t.surface));
            CHECK (ratio (t.text, t.bg) >= 7.0 && ratio (t.text, t.raised) >= 4.5, "text contrast");
            CHECK (ratio (t.muted, t.surface) >= 4.5, "muted contrast");
            CHECK (ratio (t.onAccent, t.accent) >= 4.5, "button contrast");
            CHECK (ratio (t.accent, t.surface) >= 3.0, "accent contrast");
        }
    }
    dir.deleteRecursively();
    std::printf ("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
