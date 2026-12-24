#include "Session.h"

namespace aq
{
juce::File Session::dataFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("AQOREA");
}

Session::Session()
{
    exportFolder = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("AQOREA Exports");
    status = "Drop an audio file or capture from the DAW.";
}

Session::~Session()
{
    alive.reset();
    cancelFlag->store (true);
    while (exportPool.getNumJobs() > 0) juce::Thread::sleep (10); // never drop a requested export
    pool.removeAllJobs (false, -1); // wait: jobs must not outlive the plugin binary
}

void Session::setStatus (const juce::String& s, bool error)
{
    status = s; statusIsError = error;
    sendChangeMessage();
}

void Session::setHostRate (double r)
{
    hostRate = r;
    player.setSource (source, hostRate);
    updateMidiMap();
}

void Session::loadFile (const juce::File& file)
{
    const int gen = ++generation;
    cancelFlag->store (true);
    loading = true; analyzing = false;
    setStatus ("Loading " + file.getFileName() + " ...");
    struct Loaded { std::shared_ptr<Audio> a; std::shared_ptr<Peaks> p; juce::String error; };
    background ([file]
    {
        Loaded l;
        l.a = decodeFile (file, l.error);
        if (l.a != nullptr) l.p = std::make_shared<Peaks> (*l.a);
        return l;
    },
    [this, gen, file] (Loaded l)
    {
        if (gen != generation) return;
        loading = false;
        if (l.a == nullptr) { setStatus (l.error, true); return; }
        source = l.a; peaks = l.p; sourceFile = file;
        regions.clear(); selection.clear(); weak.clear(); undoStack.clear(); redoStack.clear();
        analysisMs = 0;
        measureLevels (*source, settings, peakDb, noiseFloorDb);
        player.setSource (source, hostRate);
        status = "Loaded " + file.getFileName() + ". Press Extract.";
        statusIsError = false;
        changed();
    });
}

void Session::adoptAudio (std::shared_ptr<Audio> a, const juce::File& file)
{
    ++generation;
    cancelFlag->store (true);
    loading = analyzing = false;
    source = a; peaks = std::make_shared<Peaks> (*a); sourceFile = file;
    regions.clear(); selection.clear(); weak.clear(); undoStack.clear(); redoStack.clear();
    analysisMs = 0;
    measureLevels (*source, settings, peakDb, noiseFloorDb);
    player.setSource (source, hostRate);
    changed();
}

void Session::clearSource()
{
    ++generation;
    cancelFlag->store (true);
    loading = analyzing = false;
    source.reset(); peaks.reset(); sourceFile = juce::File();
    regions.clear(); selection.clear(); weak.clear(); undoStack.clear(); redoStack.clear();
    player.setSource (nullptr, hostRate);
    status = "Cleared. Drop an audio file or capture from the DAW.";
    statusIsError = false;
    changed();
}

void Session::extract()
{
    if (source == nullptr || analyzing || loading) return;
    const int gen = ++generation;
    cancelFlag = std::make_shared<std::atomic<bool>> (false);
    analyzing = true;
    setStatus ("Analysing ...");
    background ([a = source, s = settings, cancel = cancelFlag] { return analyze (*a, s, cancel.get()); },
    [this, gen] (Analysis r)
    {
        if (gen != generation) return;
        analyzing = false;
        if (r.cancelled) { setStatus ("Analysis cancelled."); return; }
        beginEdit();
        // Regions the user made or edited survive a new extraction.
        std::vector<Region> kept;
        for (auto& g : regions) if (isUsers (g)) kept.push_back (g);
        std::vector<Region> next = kept;
        for (auto g : r.regions)
        {
            bool clash = false;
            for (auto& k : kept) clash = clash || (g.onset >= k.start && g.onset < k.end);
            if (clash) continue;
            g.id = nextId++;
            next.push_back (g);
        }
        std::sort (next.begin(), next.end(), [] (const Region& a, const Region& b) { return a.start < b.start; });
        regions = std::move (next);
        int number = 1;
        for (auto& g : regions)
        {
            if (! g.name.empty() && isUsers (g)) continue;
            auto taken = [&kept] (const std::string& n) { return std::any_of (kept.begin(), kept.end(), [&n] (const Region& k) { return k.name == n; }); };
            std::string n;
            do n = ("AQOREA_" + juce::String (number++).paddedLeft ('0', 3)).toStdString(); while (taken (n));
            g.name = n;
        }
        weak = r.weak;
        noiseFloorDb = r.noiseFloorDb; peakDb = r.peakDb; analysisMs = r.elapsedMs;
        fftUsed = r.fftSize; hopUsed = r.hop;
        selection.clear();
        if (! regions.empty()) selection.insert (regions.front().id);
        int unsure = 0;
        for (auto& g : regions) unsure += (! g.manual && g.confidence < 0.6f) ? 1 : 0;
        if (regions.empty()) status = "No events found. Raise sensitivity, or drag on the waveform to add a region.";
        else status = juce::String ((int) regions.size()) + " one-shots. "
                    + (unsure > 0 ? juce::String (unsure) + " marked uncertain, please check them." : juce::String ("Click one to preview."));
        statusIsError = false;
        commit();
    });
}

Region* Session::find (std::uint32_t id)
{
    for (auto& r : regions) if (r.id == id) return &r;
    return nullptr;
}

int Session::indexOf (std::uint32_t id) const
{
    for (size_t i = 0; i < regions.size(); ++i) if (regions[i].id == id) return (int) i;
    return -1;
}

std::uint32_t Session::primarySelection() const
{
    for (auto& r : regions) if (selection.count (r.id) != 0) return r.id;
    return 0;
}

void Session::select (std::uint32_t id, bool toggle)
{
    if (toggle) { if (selection.erase (id) == 0) selection.insert (id); }
    else selection = { id };
    sendChangeMessage();
}

void Session::selectAll()
{
    for (auto& r : regions) selection.insert (r.id);
    sendChangeMessage();
}

void Session::beginEdit()
{
    undoStack.push_back (regions);
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void Session::commit() { changed(); }

void Session::undo()
{
    if (undoStack.empty()) return;
    redoStack.push_back (regions);
    regions = undoStack.back(); undoStack.pop_back();
    changed();
}

void Session::redo()
{
    if (redoStack.empty()) return;
    undoStack.push_back (regions);
    regions = redoStack.back(); redoStack.pop_back();
    changed();
}

juce::String Session::nextName() const
{
    for (int i = 1;; ++i)
    {
        const auto n = "AQOREA_" + juce::String (i).paddedLeft ('0', 3);
        bool used = false;
        for (auto& r : regions) used = used || r.name == n.toStdString();
        if (! used) return n;
    }
}

Region Session::manualRegion (Index start, Index end)
{
    Region r;
    r.id = nextId++;
    r.start = r.onset = start; r.end = r.body = end;
    r.manual = true;
    r.name = nextName().toStdString();
    clampRegion (r, source->length());
    if (settings.detectPitch) r.pitchHz = detectPitchHz (*source, r.start, r.end);
    return r;
}

std::uint32_t Session::addRegion (Index start, Index end)
{
    if (source == nullptr) return 0;
    beginEdit();
    const auto r = manualRegion (std::min (start, end), std::max (start, end));
    auto at = std::find_if (regions.begin(), regions.end(), [&] (const Region& g) { return g.start > r.start; });
    regions.insert (at, r);
    selection = { r.id };
    commit();
    return r.id;
}

void Session::addMarker (Index at)
{
    if (source == nullptr) return;
    Index limit = source->length();
    for (auto& r : regions)
    {
        if (at > r.start && at < r.end) { splitAt (r.id, at); return; }
        if (r.start > at) { limit = std::min (limit, r.start); break; }
    }
    Index body = 0, end = 0; bool cut = false;
    findEnd (*source, settings, noiseFloorDb, peakDb, at, limit, body, end, cut);
    addRegion (at, std::max (end, at + 1));
}

void Session::splitAt (std::uint32_t id, Index at)
{
    const int i = indexOf (id);
    if (i < 0 || at <= regions[(size_t) i].start || at >= regions[(size_t) i].end) return;
    beginEdit();
    const Index end = regions[(size_t) i].end;
    auto& left = regions[(size_t) i];
    left.end = at; left.manual = true;
    clampRegion (left, source->length());
    const auto right = manualRegion (at, end);
    regions.insert (regions.begin() + i + 1, right);
    selection = { right.id };
    commit();
}

void Session::removeSelected()
{
    if (selection.empty()) return;
    beginEdit();
    const int first = indexOf (primarySelection());
    regions.erase (std::remove_if (regions.begin(), regions.end(),
                   [this] (const Region& r) { return selection.count (r.id) != 0; }), regions.end());
    selection.clear();
    if (! regions.empty()) selection.insert (regions[(size_t) std::clamp (first, 0, (int) regions.size() - 1)].id);
    status = "Removed. Undo brings it back.";
    commit();
}

void Session::duplicateSelected()
{
    if (selection.empty()) return;
    beginEdit();
    std::set<std::uint32_t> made;
    for (size_t i = 0; i < regions.size(); ++i)
        if (selection.count (regions[i].id) != 0)
        {
            Region c = regions[i];
            c.id = nextId++; c.manual = true; c.name += " copy"; c.midiNote = -1;
            made.insert (c.id);
            regions.insert (regions.begin() + (std::ptrdiff_t) ++i, c);
        }
    selection = made;
    commit();
}

void Session::trimSelected()
{
    if (source == nullptr || selection.empty()) return;
    beginEdit();
    Settings s = settings; s.trimSilence = true;
    for (auto& r : regions)
        if (selection.count (r.id) != 0)
        {
            Index body = 0, end = 0; bool cut = false;
            findEnd (*source, s, noiseFloorDb, peakDb, r.onset, r.end, body, end, cut);
            r.body = body; r.end = end; r.manual = true;
            clampRegion (r, source->length());
        }
    commit();
}

void Session::mapSelectedToPads (int firstNote)
{
    beginEdit();
    int note = firstNote;
    for (auto& r : regions)
        if (selection.count (r.id) != 0 && note <= 127) r.midiNote = note++;
    status = "Mapped to MIDI notes. Sample pitch is unchanged.";
    commit();
}

void Session::updateMidiMap()
{
    std::vector<MidiSlot> m;
    for (auto& r : regions)
        if (r.midiNote >= 0) m.push_back ({ { r.start, r.end, r.id }, r.midiNote, r.velLow, r.velHigh });
    player.setMap (std::move (m));
}

void Session::playSource()
{
    if (source != nullptr) player.play ({ { 0, source->length(), 0 } }, false);
}

void Session::playSelected (bool loop)
{
    std::vector<Segment> s;
    for (auto& r : regions) if (selection.count (r.id) != 0) s.push_back ({ r.start, r.end, r.id });
    player.play (s, loop);
}

void Session::playInContext()
{
    auto* r = find (primarySelection());
    if (r == nullptr || source == nullptr) return;
    const Index pad = (Index) source->sampleRate;
    player.play ({ { std::max<Index> (0, r->start - pad), std::min (source->length(), r->end + pad), 0 } }, false);
}

juce::String Session::verifySelected()
{
    auto* r = find (primarySelection());
    if (r == nullptr || source == nullptr) return "Select a one-shot first.";
    // Write through the real export path, read it back, compare with the source.
    const auto native = matchSource (source->kind);
    const auto fmt = exportFormat < 0 ? native : (WavFormat) exportFormat;
    const auto f = juce::File::createTempFile (".wav");
    juce::String error;
    if (! writeWavFile (f, *source, fmt, r->start, r->end, error)) return error;
    const auto back = decodeFile (f, error);
    f.deleteFile();
    if (back == nullptr) return error;
    if (back->length() != r->size() || back->channels() != source->channels()) return "Verification failed: wrong size.";
    Index differences = 0;
    for (int c = 0; c < back->channels(); ++c)
        for (Index i = 0; i < back->length(); ++i)
        {
            const auto k = (size_t) (r->start + i);
            if (std::memcmp (&back->ch[(size_t) c][(size_t) i], &source->ch[(size_t) c][k], sizeof (float)) != 0) ++differences;
            else if (! source->exact.empty() && (back->exact.empty() || back->exact[(size_t) c][(size_t) i] != source->exact[(size_t) c][k])) ++differences;
        }
    if (differences != 0)
        return fmt != native ? "Not an exact copy: the chosen export format changes " + juce::String (differences)
                               + " sample values. Choose Match source for an exact copy."
                             : "Verification failed: the export does not match the source.";
    return "Verified: " + juce::String (r->size()) + " samples x " + juce::String (source->channels())
           + " ch, 0 differences from source samples " + juce::String (r->start) + " to " + juce::String (r->end) + ".";
}

void Session::exportRegions (const juce::File& folder, bool selectedOnly)
{
    if (source == nullptr || exporting) return;
    std::vector<std::pair<int, Region>> list;
    for (size_t i = 0; i < regions.size(); ++i)
        if (! selectedOnly || selection.count (regions[i].id) != 0) list.emplace_back ((int) i + 1, regions[i]);
    if (list.empty()) { setStatus ("Nothing to export.", true); return; }
    exportFolder = folder;
    exporting = true;
    setStatus ("Exporting ...");
    const auto fmt = exportFormat < 0 ? matchSource (source->kind) : (WavFormat) exportFormat;
    background (exportPool, [a = source, list, folder, fmt, pattern = exportPattern, name = sourceFile.getFileNameWithoutExtension()]
    {
        int done = 0; juce::String error;
        for (auto& [index, r] : list)
        {
            auto f = folder.getChildFile (makeFileName (pattern, index, r.name, r.midiNote, name));
            if (f.exists()) f = f.getNonexistentSibling (false); // never overwrite
            if (writeWavFile (f, *a, fmt, r.start, r.end, error)) ++done; else break;
        }
        return error.isEmpty() ? "Exported " + juce::String (done) + " files to " + folder.getFullPathName()
                               : "Export stopped after " + juce::String (done) + " files. " + error;
    },
    [this] (juce::String msg) { exporting = false; setStatus (msg, msg.startsWith ("Export stopped")); });
}

void Session::exportOriginal (const juce::File& folder)
{
    if (source == nullptr) return;
    exportFolder = folder;
    auto ext = sourceFile.existsAsFile() ? sourceFile.getFileExtension() : juce::String (".wav");
    auto base = sourceFile != juce::File() ? sourceFile.getFileNameWithoutExtension() : juce::String ("AQOREA_original");
    auto out = folder.getChildFile (base + ext);
    if (out.exists()) out = out.getNonexistentSibling (false);
    juce::String error;
    bool ok = folder.createDirectory().wasOk();
    // A byte copy keeps the original format and metadata.
    if (ok && sourceFile.existsAsFile()) ok = sourceFile.copyFileTo (out);
    else if (ok) ok = writeWavFile (out, *source, matchSource (source->kind), 0, source->length(), error);
    setStatus (ok ? "Original saved to " + out.getFullPathName() : "Could not save the original. " + error, ! ok);
}

juce::StringArray Session::writeDragFiles (const std::vector<std::uint32_t>& ids)
{
    juce::StringArray files;
    if (source == nullptr) return files;
    // Kept on disk: some hosts reference a dropped file instead of copying it.
    const auto dir = dataFolder().getChildFile ("Dragged").getChildFile (juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S"));
    const auto fmt = exportFormat < 0 ? matchSource (source->kind) : (WavFormat) exportFormat;
    for (auto id : ids)
        if (auto* r = find (id))
        {
            auto f = dir.getChildFile (makeFileName (exportPattern, indexOf (id) + 1, r->name, r->midiNote,
                                                     sourceFile.getFileNameWithoutExtension()));
            if (f.exists()) f = f.getNonexistentSibling (false);
            juce::String error;
            if (writeWavFile (f, *source, fmt, r->start, r->end, error)) files.add (f.getFullPathName());
            else setStatus (error, true);
        }
    return files;
}

juce::ValueTree Session::save() const
{
    juce::ValueTree t ("AQOREA");
    t.setProperty ("version", 1, nullptr);
    t.setProperty ("source", sourceFile.getFullPathName(), nullptr);
    if (source != nullptr)
    {
        t.setProperty ("length", source->length(), nullptr);
        t.setProperty ("rate", source->sampleRate, nullptr);
    }
    else
    {
        t.setProperty ("length", savedLength, nullptr);
        t.setProperty ("rate", savedRate, nullptr);
    }
    t.setProperty ("advanced", advanced, nullptr);
    t.setProperty ("theme", theme, nullptr);
    t.setProperty ("format", exportFormat, nullptr);
    t.setProperty ("pattern", exportPattern, nullptr);
    t.setProperty ("folder", exportFolder.getFullPathName(), nullptr);
    t.setProperty ("width", editorWidth, nullptr);
    t.setProperty ("height", editorHeight, nullptr);
    const auto& s = settings;
    t.setProperty ("mode", (int) s.mode, nullptr);
    t.setProperty ("sensitivity", s.sensitivity, nullptr);
    t.setProperty ("spacing", s.minSpacingMs, nullptr);
    t.setProperty ("window", s.thresholdWindowMs, nullptr);
    t.setProperty ("fft", s.fftSize, nullptr);
    t.setProperty ("vibrato", s.vibratoFilter, nullptr);
    t.setProperty ("preroll", s.preRollMs, nullptr);
    t.setProperty ("tailpad", s.tailPadMs, nullptr);
    t.setProperty ("trim", s.trimSilence, nullptr);
    t.setProperty ("silence", s.silenceDb, nullptr);
    t.setProperty ("hold", s.holdMs, nullptr);
    t.setProperty ("pitch", s.detectPitch, nullptr);
    t.setProperty ("channel", s.analysisChannel, nullptr);
    for (auto& r : regions)
    {
        juce::ValueTree c ("R");
        c.setProperty ("s", r.start, nullptr);    c.setProperty ("e", r.end, nullptr);
        c.setProperty ("o", r.onset, nullptr);    c.setProperty ("b", r.body, nullptr);
        c.setProperty ("c", r.confidence, nullptr); c.setProperty ("m", r.manual, nullptr);
        c.setProperty ("x", r.cutByNext, nullptr); c.setProperty ("n", juce::String (r.name), nullptr);
        c.setProperty ("k", r.midiNote, nullptr); c.setProperty ("vl", r.velLow, nullptr);
        c.setProperty ("vh", r.velHigh, nullptr); c.setProperty ("p", r.pitchHz, nullptr);
        t.appendChild (c, nullptr);
    }
    return t;
}

void Session::restore (const juce::ValueTree& t)
{
    if (! t.hasType ("AQOREA")) return;
    advanced = t.getProperty ("advanced", false);
    theme = juce::jlimit (0, 5, (int) t.getProperty ("theme", 0));
    exportFormat = juce::jlimit (-1, 3, (int) t.getProperty ("format", -1));
    exportPattern = t.getProperty ("pattern", "{name}").toString();
    const auto folder = t.getProperty ("folder").toString();
    if (juce::File::isAbsolutePath (folder)) exportFolder = juce::File (folder);
    editorWidth = t.getProperty ("width", 1120);
    editorHeight = t.getProperty ("height", 720);
    auto& s = settings;
    s.mode = (Mode) juce::jlimit (0, 2, (int) t.getProperty ("mode", 0));
    s.sensitivity = t.getProperty ("sensitivity", 0.5f);
    s.minSpacingMs = t.getProperty ("spacing", 0.0f);
    s.thresholdWindowMs = t.getProperty ("window", 200.0f);
    s.fftSize = t.getProperty ("fft", 0);
    s.vibratoFilter = t.getProperty ("vibrato", true);
    s.preRollMs = t.getProperty ("preroll", 1.0f);
    s.tailPadMs = t.getProperty ("tailpad", 20.0f);
    s.trimSilence = t.getProperty ("trim", true);
    s.silenceDb = t.getProperty ("silence", -60.0f);
    s.holdMs = t.getProperty ("hold", 80.0f);
    s.detectPitch = t.getProperty ("pitch", true);
    s.analysisChannel = t.getProperty ("channel", -1);

    std::vector<Region> saved;
    for (auto c : t)
    {
        Region r;
        r.id = nextId++;
        r.start = (juce::int64) c["s"]; r.end = (juce::int64) c["e"];
        r.onset = (juce::int64) c["o"]; r.body = (juce::int64) c["b"];
        r.confidence = c["c"]; r.manual = c["m"]; r.cutByNext = c["x"];
        r.name = c["n"].toString().toStdString();
        r.midiNote = c["k"]; r.velLow = c["vl"]; r.velHigh = c["vh"]; r.pitchHz = c["p"];
        saved.push_back (r);
    }
    savedLength = (juce::int64) t.getProperty ("length", 0);
    savedRate = t.getProperty ("rate", 0.0);
    const auto path = t.getProperty ("source").toString();

    ++generation;
    cancelFlag->store (true);
    loading = analyzing = false;
    analysisMs = 0;
    source.reset(); peaks.reset(); regions = saved; selection.clear(); weak.clear();
    undoStack.clear(); redoStack.clear();
    player.setSource (nullptr, hostRate);
    sourceFile = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    if (sourceFile == juce::File()) { regions.clear(); changed(); return; }
    loadRestored();
    changed();
}

void Session::loadRestored()
{
    const int gen = generation;
    loading = true;
    struct Loaded { std::shared_ptr<Audio> a; std::shared_ptr<Peaks> p; juce::String error; };
    background ([file = sourceFile]
    {
        Loaded l;
        l.a = decodeFile (file, l.error);
        if (l.a != nullptr) l.p = std::make_shared<Peaks> (*l.a);
        return l;
    },
    [this, gen] (Loaded l)
    {
        if (gen != generation) return;
        loading = false;
        // Keep the saved one-shots even when the file is gone, so saving again loses nothing.
        if (l.a == nullptr) { setStatus ("Source file not found or unreadable: " + sourceFile.getFullPathName(), true); return; }
        if (l.a->length() != savedLength || std::abs (l.a->sampleRate - savedRate) > 0.01)
        { setStatus ("The source file changed on disk since this project was saved. Import it again.", true); return; }
        source = l.a; peaks = l.p;
        measureLevels (*source, settings, peakDb, noiseFloorDb);
        for (auto& r : regions) clampRegion (r, source->length());
        player.setSource (source, hostRate);
        status = "Session restored."; statusIsError = false;
        changed();
    });
}
}
