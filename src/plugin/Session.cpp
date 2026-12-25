#include "Session.h"
#include <algorithm>
#include <cmath>

namespace aq
{
juce::File Session::dataFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("AQOREA");
}

Session::Session()
{
    settings.mode = Mode::Auto; // restored projects keep their own mode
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

std::shared_ptr<std::atomic<bool>> Session::newJob()
{
    cancelFlag->store (true);
    cancelFlag = std::make_shared<std::atomic<bool>> (false);
    progressValue = std::make_shared<std::atomic<float>> (0.0f);
    return cancelFlag;
}

Session::Loaded Session::prepare (std::shared_ptr<Audio> a)
{
    Loaded l;
    l.audio = std::move (a);
    l.peaks = std::make_shared<Peaks> (*l.audio);
    measureLevels (*l.audio, Settings{}, l.peakDb, l.floorDb);
    // MP3 and OGG decoding may differ in the last bits between processors, so
    // lossy sources are recognised by length, rate and channels only.
    l.hash = l.audio->kind == SampleKind::Lossy ? 0 : contentHash (*l.audio);
    return l;
}

// Makes loaded audio the current source. Regions are left to the caller.
void Session::install (const Loaded& l, const juce::File& file)
{
    source = l.audio; peaks = l.peaks; sourceFile = file;
    peakDb = l.peakDb; noiseFloorDb = l.floorDb; sourceHash = l.hash;
    savedPath.clear(); sourceMissing = false;
    player.setSource (source, hostRate);
}

// Decodes and prepares a file off the message thread. done is skipped if
// anything else replaced the source meanwhile.
void Session::startLoad (const juce::File& file, std::function<void (Loaded)> done)
{
    const int gen = ++generation;
    auto cancel = newJob();
    loading = true; analyzing = false;
    background ([file, cancel, progress = progressValue]
    {
        Loaded l;
        try
        {
            juce::String error;
            auto a = decodeFile (file, error, cancel.get(), progress.get());
            if (a != nullptr) l = prepare (std::move (a));
            l.error = error;
        }
        catch (const std::bad_alloc&) { l = {}; l.error = "Not enough memory to load this file."; }
        return l;
    },
    [this, gen, done = std::move (done)] (Loaded l)
    {
        if (gen != generation) return;
        loading = false;
        done (std::move (l));
    });
}

void Session::loadFile (const juce::File& file)
{
    startLoad (file, [this, file] (Loaded l)
    {
        if (l.audio == nullptr)
        {
            if (source == nullptr && ! regions.empty()) sourceMissing = true;
            setStatus (l.error, true);
            return;
        }
        regions.clear(); selection.clear(); weak.clear(); undoStack.clear(); redoStack.clear();
        analysisMs = 0;
        install (l, file);
        status = "Loaded " + file.getFileName() + ". Press Extract.";
        statusIsError = false;
        changed();
    });
    setStatus ("Loading " + file.getFileName() + " ...");
}

void Session::adoptAudio (std::shared_ptr<Audio> a, const juce::File& file)
{
    ++generation;
    newJob();
    loading = analyzing = false;
    regions.clear(); selection.clear(); weak.clear(); undoStack.clear(); redoStack.clear();
    analysisMs = 0;
    install (prepare (std::move (a)), file);
    changed();
}

void Session::storeCapture (std::shared_ptr<Audio> a, bool adopt, Index lost, bool synchronous)
{
    const int gen = adopt ? ++generation : generation;
    if (adopt) { newJob(); loading = true; analyzing = false; }
    savingCapture = true;

    struct Stored { Loaded l; juce::File file; juce::String error; Index invalid = 0; bool saved = false; };
    // The take always reaches disk, whatever happens to the plugin window.
    auto work = [a, adopt]
    {
        Stored s;
        // NaN or infinity cannot be stored as audio; such a file would not load again.
        for (auto& c : a->ch)
            for (auto& v : c)
                if (! std::isfinite (v)) { v = 0.0f; ++s.invalid; }
        // Saved to disk so the project can reload it without bloating plugin state.
        s.file = dataFolder().getChildFile ("Captures")
                    .getChildFile ("capture-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".wav")
                    .getNonexistentSibling (false);
        try
        {
            s.saved = writeWavFile (s.file, *a, WavFormat::Float32, 0, a->length(), s.error);
            if (adopt) s.l = prepare (a);
        }
        catch (const std::bad_alloc&) { s.error = "Not enough memory to save the capture."; }
        return s;
    };
    auto done = [this, gen, adopt, lost] (Stored s)
    {
        savingCapture = false;
        const auto where = s.file.getFullPathName();
        if (! adopt || gen != generation || s.l.audio == nullptr)
        {
            if (adopt && gen == generation) loading = false;
            setStatus (s.saved ? "Capture stopped. Your one-shots are unchanged; the take is in " + where
                               : "Capture could not be saved. " + s.error, true);
            return;
        }
        loading = false;
        regions.clear(); selection.clear(); weak.clear(); undoStack.clear(); redoStack.clear();
        analysisMs = 0;
        install (s.l, s.saved ? s.file : juce::File());
        changed();
        const double rate = source->sampleRate;
        if (lost > 0) setStatus ("Captured with gaps: " + juce::String ((double) lost / rate * 1000.0, 1)
                                 + " ms of input was lost because the computer could not keep up.", true);
        else if (s.invalid > 0) setStatus ("The input held " + juce::String (s.invalid) + " invalid samples, stored as silence. Check the plugin before AQOREA.", true);
        else if (! s.saved) setStatus ("Captured, but not saved to disk, so it will not reload with the project. " + s.error, true);
        else setStatus ("Captured " + juce::String (source->seconds(), 1) + " s. Press Extract.");
    };

    if (synchronous) { auto s = work(); savingCapture = false; juce::ignoreUnused (done, s); return; }
    setStatus ("Saving the capture ...");
    background (exportPool, std::move (work), std::move (done));
}

void Session::cancelTask()
{
    cancelExport();
    cancelLoadOrAnalysis();
}

void Session::cancelExport()
{
    if (exportCancellable()) exportCancel->store (true);
}

void Session::cancelLoadOrAnalysis()
{
    if (savingCapture || ! (loading || analyzing)) return;
    ++generation;
    cancelFlag->store (true);
    const bool wasLoading = loading;
    loading = analyzing = false;
    if (wasLoading && source == nullptr && (sourceFile != juce::File() || savedPath.isNotEmpty())) sourceMissing = true;
    setStatus (wasLoading ? "Loading cancelled." : "Analysis cancelled.");
}

juce::String Session::missingSourceName() const
{
    const auto path = savedPath.isNotEmpty() ? savedPath : sourceFile.getFullPathName();
    return path.substring (path.lastIndexOfAnyOf ("/\\") + 1);
}

void Session::relink (const juce::File& file)
{
    startLoad (file, [this, file] (Loaded l)
    {
        if (l.audio == nullptr) { setStatus (l.error, true); return; }
        const bool sameShape = l.audio->length() == savedLength && std::abs (l.audio->sampleRate - savedRate) < 0.01
                               && (savedChannels == 0 || l.audio->channels() == savedChannels);
        if (! sameShape || (sourceHash != 0 && l.hash != sourceHash))
        {
            setStatus (file.getFileName() + " holds different audio. Locate the original, or use Import to start over.", true);
            return;
        }
        install (l, file);
        for (auto& r : regions) clampRegion (r, source->length());
        status = "Source located. Your one-shots are back."; statusIsError = false;
        changed();
    });
    setStatus ("Checking " + file.getFileName() + " ...");
}

void Session::copySourceTo (const juce::File& folder)
{
    if (source == nullptr || exporting) return;
    exporting = true;
    exportCancel->store (false);
    progressValue->store (0.0f);
    setStatus ("Copying the source ...");
    struct Copied { juce::File file; juce::String error; };
    background (exportPool, [a = source, from = sourceFile, folder]
    {
        Copied c;
        if (! folder.createDirectory().wasOk()) { c.error = "Cannot create " + folder.getFullPathName(); return c; }
        const auto name = from != juce::File() ? from.getFileName() : juce::String ("AQOREA_source.wav");
        auto target = folder.getChildFile (name);
        if (from.existsAsFile() && target == from) { c.file = from; return c; }
        if (target.exists()) target = target.getNonexistentSibling (false);
        juce::TemporaryFile temp (target); // no half-written file is left behind
        const bool ok = from.existsAsFile() ? from.copyFileTo (temp.getFile())
                                            : writeWavFile (temp.getFile(), *a, matchSource (a->kind), 0, a->length(), c.error);
        if (ok && temp.overwriteTargetFileWithTemporary()) c.file = target;
        else if (c.error.isEmpty()) c.error = "Cannot write " + target.getFullPathName();
        return c;
    },
    [this, a = source] (Copied c)
    {
        exporting = false;
        if (c.file == juce::File()) { setStatus ("Source not copied. " + c.error, true); return; }
        if (a != source) { setStatus ("Copied to " + c.file.getFullPathName()); return; }
        sourceFile = c.file;
        changed();
        setStatus ("The project now uses " + c.file.getFullPathName() + ". Save your DAW project to keep this.");
    });
}

juce::int64 Session::storageBytes()
{
    juce::int64 total = 0;
    for (auto& f : dataFolder().findChildFiles (juce::File::findFiles, true)) total += f.getSize();
    return total;
}

void Session::setTailPolicy (TailPolicy policy)
{
    if (settings.tail == policy) return;
    settings.tail = policy;
    if (source == nullptr || regions.empty()) { sendChangeMessage(); return; }
    beginEdit();
    for (auto& r : regions)
    {
        if (r.manual) continue; // ends set by hand stay where they are
        Index next = source->length();
        for (auto& g : regions) if (g.start > r.start) next = std::min (next, g.start);
        findTail (*source, settings, noiseFloorDb, peakDb, r.onset, next, r.body, r.end, r.cutByNext);
        clampRegion (r, source->length());
    }
    commit();
}

void Session::clearSource()
{
    ++generation;
    newJob();
    loading = analyzing = false;
    savedPath.clear(); sourceMissing = false; sourceHash = 0; savedLength = 0;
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
    auto flag = newJob();
    analyzing = true;
    setStatus ("Analysing ...");
    background ([a = source, s = settings, flag, progress = progressValue]
    {
        try { return analyze (*a, s, flag.get(), progress.get()); }
        catch (const std::bad_alloc&) { Analysis failed; failed.cancelled = true; return failed; }
    },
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
            // Skip an attack the user's regions already stand for: the same
            // attack, or one inside a hand-made region that was not listed as a
            // one-shot of its own. A long tail must not hide the events under it.
            const Index same = (Index) (0.015 * source->sampleRate);
            const bool listed = std::any_of (regions.begin(), regions.end(),
                                             [&] (const Region& o) { return ! isUsers (o) && std::abs (g.onset - o.onset) <= same; });
            bool clash = false;
            for (auto& k : kept)
                clash = clash || std::abs (g.onset - k.onset) <= same
                        || (! listed && k.manual && g.onset >= k.start && g.onset < k.body);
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
        if (r.character == Mode::Texture && settings.mode == Mode::Auto)
            status = "Auto treated this as continuous texture. " + status;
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
    if (source == nullptr) return 0; // the source may be missing while its one-shots are listed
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
    std::uint32_t inside = 0;
    Index latest = -1;
    for (auto& r : regions)
    {
        // Tails may overlap: split the region that started most recently.
        if (at > r.start && at < r.end && r.start > latest) { inside = r.id; latest = r.start; }
        if (r.start > at) limit = std::min (limit, r.start);
    }
    if (inside != 0) { splitAt (inside, at); return; }
    Index body = 0, end = 0; bool cut = false;
    findTail (*source, settings, noiseFloorDb, peakDb, at, limit, body, end, cut);
    addRegion (at, std::max (end, at + 1));
}

void Session::splitAt (std::uint32_t id, Index at)
{
    const int i = indexOf (id);
    if (source == nullptr || i < 0 || at <= regions[(size_t) i].start || at >= regions[(size_t) i].end) return;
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
    int note = firstNote, left = 0;
    for (auto& r : regions)
    {
        if (selection.count (r.id) == 0) continue;
        if (note <= 127) r.midiNote = note++;
        else ++left;
    }
    status = note == firstNote ? juce::String ("Select one-shots to map.")
             : "Mapped " + juce::String (note - firstNote) + " one-shots from " + juce::String (midiName (firstNote))
               + " to " + juce::String (midiName (note - 1)) + ". Sample pitch is unchanged.";
    if (left > 0) status << " " << left << " did not fit below the top MIDI note.";
    statusIsError = left > 0;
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

namespace
{
// Writes through the real export path, reads back and compares with the source.
juce::String verifyCopy (const Audio& source, const Region& r, WavFormat fmt)
{
    const auto native = matchSource (source.kind);
    const auto f = juce::File::createTempFile (".wav");
    juce::String error;
    if (! writeWavFile (f, source, fmt, r.start, r.end, error)) return error;
    const auto back = decodeFile (f, error);
    f.deleteFile();
    if (back == nullptr) return error;
    if (back->length() != r.size() || back->channels() != source.channels()) return "Verification failed: wrong size.";
    Index differences = 0;
    for (int c = 0; c < back->channels(); ++c)
        for (Index i = 0; i < back->length(); ++i)
        {
            const auto k = (size_t) (r.start + i);
            if (std::memcmp (&back->ch[(size_t) c][(size_t) i], &source.ch[(size_t) c][k], sizeof (float)) != 0) ++differences;
            else if (! source.exact.empty() && (back->exact.empty() || back->exact[(size_t) c][(size_t) i] != source.exact[(size_t) c][k])) ++differences;
        }
    if (differences != 0)
        return fmt != native ? "Not an exact copy: the chosen export format changes " + juce::String (differences)
                               + " sample values. Choose Match source for an exact copy."
                             : "Verification failed: the export does not match the source.";
    return "Verified: " + juce::String (r.size()) + " samples x " + juce::String (source.channels())
           + " ch, 0 differences from " + (source.kind == SampleKind::Lossy ? "the decoded" : "the") + " source samples "
           + juce::String (r.start) + " to " + juce::String (r.end) + ".";
}
}

juce::String Session::verifySelected()
{
    auto* r = find (primarySelection());
    if (r == nullptr || source == nullptr) return "Select a one-shot first.";
    return verifyCopy (*source, *r, exportFormat < 0 ? matchSource (source->kind) : (WavFormat) exportFormat);
}

void Session::verifySelectedAsync()
{
    auto* r = find (primarySelection());
    if (r == nullptr || source == nullptr) { setStatus ("Select a one-shot first.", true); return; }
    setStatus ("Verifying ...");
    background (exportPool, [a = source, region = *r, fmt = exportFormat < 0 ? matchSource (source->kind) : (WavFormat) exportFormat]
    { return verifyCopy (*a, region, fmt); },
    [this] (juce::String m) { setStatus (m, ! m.startsWith ("Verified")); });
}

void Session::nudgeSelected (bool moveStart, double milliseconds)
{
    auto* r = find (primarySelection());
    if (r == nullptr || source == nullptr) return;
    const Index step = (Index) std::llround (milliseconds * 0.001 * source->sampleRate);
    const auto id = r->id;
    beginEdit();
    r = find (id);
    if (moveStart) { r->start = std::clamp<Index> (r->start + step, 0, r->end - 1); r->onset = std::max (r->onset, r->start); }
    else r->end = r->body = std::clamp<Index> (r->end + step, r->start + 1, source->length());
    r->manual = true;
    clampRegion (*r, source->length());
    commit();
}

void Session::exportRegions (const juce::File& folder, bool selectedOnly)
{
    if (source == nullptr || exporting) return;
    std::vector<std::pair<int, Region>> list;
    for (size_t i = 0; i < regions.size(); ++i)
        if (! selectedOnly || selection.count (regions[i].id) != 0) list.emplace_back ((int) i + 1, regions[i]);
    if (list.empty()) { setStatus ("Nothing to export.", true); return; }
    exportFolder = folder;
    exporting = exportingRegions = true;
    exportCancel = std::make_shared<std::atomic<bool>> (false);
    progressValue = std::make_shared<std::atomic<float>> (0.0f);
    setStatus ("Exporting ...");
    const auto fmt = exportFormat < 0 ? matchSource (source->kind) : (WavFormat) exportFormat;
    background (exportPool, [a = source, list, folder, fmt, pattern = exportPattern, name = sourceFile.getFileNameWithoutExtension(),
                             cancel = exportCancel, progress = progressValue]
    {
        juce::Array<juce::File> made;
        juce::String error;
        for (auto& [index, r] : list)
        {
            if (cancel->load())
            {
                for (auto& f : made) f.deleteFile(); // only files this run created
                return juce::String ("Export cancelled. No files were left behind.");
            }
            auto f = folder.getChildFile (makeFileName (pattern, index, r.name, r.midiNote, name));
            if (f.exists()) f = f.getNonexistentSibling (false); // never overwrite
            try { if (! writeWavFile (f, *a, fmt, r.start, r.end, error)) break; }
            catch (const std::bad_alloc&) { error = "Not enough memory."; break; }
            made.add (f);
            progress->store ((float) made.size() / (float) list.size());
        }
        return error.isEmpty() ? "Exported " + juce::String (made.size()) + " files to " + folder.getFullPathName()
                               : "Export stopped after " + juce::String (made.size()) + " files. " + error;
    },
    [this] (juce::String msg) { exporting = exportingRegions = false; setStatus (msg, msg.startsWith ("Export stopped")); });
}

void Session::exportOriginal (const juce::File& folder)
{
    if (source == nullptr || exporting) return;
    exportFolder = folder;
    exporting = true;
    setStatus ("Saving the original ...");
    background (exportPool, [a = source, from = sourceFile, folder]
    {
        const auto ext = from.existsAsFile() ? from.getFileExtension() : juce::String (".wav");
        const auto base = from != juce::File() ? from.getFileNameWithoutExtension() : juce::String ("AQOREA_original");
        auto out = folder.getChildFile (base + ext);
        if (out.exists()) out = out.getNonexistentSibling (false);
        juce::String error;
        bool ok = folder.createDirectory().wasOk();
        if (ok)
        {
            juce::TemporaryFile temp (out);
            // A byte copy keeps the original format and metadata.
            ok = from.existsAsFile() ? from.copyFileTo (temp.getFile())
                                     : writeWavFile (temp.getFile(), *a, matchSource (a->kind), 0, a->length(), error);
            ok = ok && temp.overwriteTargetFileWithTemporary();
        }
        return ok ? "Original saved to " + out.getFullPathName() : "Could not save the original. " + error;
    },
    [this] (juce::String msg) { exporting = false; setStatus (msg, msg.startsWith ("Could not")); });
}

juce::StringArray Session::writeDragFiles (const std::vector<std::uint32_t>& ids)
{
    juce::StringArray files;
    if (source == nullptr) return files;
    // Files must exist before the system drag starts, so they are written here.
    // Very large selections would freeze the window: Export does them in the background.
    Index samples = 0;
    for (auto id : ids) if (auto* r = find (id)) samples += r->size() * source->channels();
    if (samples > 100'000'000) { setStatus ("That selection is too large to drag. Use Export instead.", true); return files; }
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
    t.setProperty ("source", savedPath.isNotEmpty() ? savedPath : sourceFile.getFullPathName(), nullptr);
    t.setProperty ("hash", juce::String::toHexString ((juce::int64) sourceHash), nullptr);
    t.setProperty ("channels", source != nullptr ? source->channels() : savedChannels, nullptr);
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
    t.setProperty ("tailpolicy", (int) s.tail, nullptr);
    t.setProperty ("maxtail", s.maxTailMs, nullptr);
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
    exportFormat = juce::jlimit (-1, 4, (int) t.getProperty ("format", -1));
    exportPattern = t.getProperty ("pattern", "{name}").toString();
    const auto folder = t.getProperty ("folder").toString();
    if (juce::File::isAbsolutePath (folder)) exportFolder = juce::File (folder);
    editorWidth = t.getProperty ("width", 1120);
    editorHeight = t.getProperty ("height", 720);
    auto& s = settings;
    s.mode = (Mode) juce::jlimit (0, 3, (int) t.getProperty ("mode", 0));
    // Projects from 1.0.0 have no tail policy. Their one-shots were cut at the
    // next event, so re-extracting them keeps behaving that way.
    s.tail = t.hasProperty ("tailpolicy") ? (TailPolicy) juce::jlimit (0, 1, (int) t["tailpolicy"])
             : t.getNumChildren() > 0 ? TailPolicy::NextEvent : TailPolicy::Full;
    s.maxTailMs = t.getProperty ("maxtail", 5000.0f);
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
    savedChannels = t.getProperty ("channels", 0);
    sourceHash = (std::uint64_t) t.getProperty ("hash", "0").toString().getHexValue64();
    const auto path = t.getProperty ("source").toString();

    ++generation;
    newJob();
    loading = analyzing = false;
    analysisMs = 0;
    source.reset(); peaks.reset(); regions = saved; selection.clear(); weak.clear();
    undoStack.clear(); redoStack.clear();
    player.setSource (nullptr, hostRate);
    sourceMissing = false;
    savedPath.clear();
    sourceFile = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    if (sourceFile == juce::File())
    {
        // For example a Windows path opened on macOS. Keep everything and ask for the file.
        if (path.isNotEmpty())
        {
            savedPath = path; sourceMissing = true;
            setStatus ("Source file not found: " + path + ". Use Locate file.", true);
        }
        changed();
        return;
    }
    loadRestored();
    changed();
}

void Session::loadRestored()
{
    startLoad (sourceFile, [this] (Loaded l)
    {
        // Keep the saved one-shots even when the file is gone, so saving again loses nothing.
        if (l.audio == nullptr)
        {
            sourceMissing = true;
            setStatus ("Source file not found or unreadable: " + sourceFile.getFullPathName() + ". Use Locate file.", true);
            return;
        }
        if (l.audio->length() != savedLength || std::abs (l.audio->sampleRate - savedRate) > 0.01
            || (sourceHash != 0 && l.hash != sourceHash))
        {
            sourceMissing = true;
            setStatus ("The source file changed on disk since this project was saved. Locate the original, or Import again.", true);
            return;
        }
        install (l, sourceFile);
        for (auto& r : regions) clampRegion (r, source->length());
        status = "Session restored."; statusIsError = false;
        changed();
    });
}
}
