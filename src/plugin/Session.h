#pragma once
// Plugin state and jobs: source, one-shots, undo, export, persistence.
// Everything here runs on the message thread or a background worker.
#include "Analyzer.h"
#include "AudioIO.h"
#include "Peaks.h"
#include "Player.h"
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <cstdint>
#include <set>

namespace aq
{
class Session : public juce::ChangeBroadcaster
{
public:
    Session();
    ~Session() override;

    // What a finished load or capture hands back to the message thread.
    struct Loaded
    {
        std::shared_ptr<Audio> audio;
        std::shared_ptr<Peaks> peaks;
        float peakDb = -120.0f, floorDb = -120.0f;
        std::uint64_t hash = 0;
        juce::String error;
    };

    Player player;
    Settings settings;

    // Read on the message thread.
    std::shared_ptr<const Audio> source;
    std::shared_ptr<const Peaks> peaks;
    juce::File sourceFile;
    std::vector<Region> regions;
    std::set<std::uint32_t> selection;
    std::vector<Index> weak;
    float noiseFloorDb = -120.0f, peakDb = -120.0f;
    double analysisMs = 0;
    int fftUsed = 0, hopUsed = 0;
    juce::String status;
    bool statusIsError = false;
    bool loading = false, analyzing = false, exporting = false;
    bool sourceMissing = false;  // the project's source could not be opened
    bool savingCapture = false;
    bool exportingRegions = false; // one-shot export, which can be cancelled

    // Preferences stored with the project.
    bool advanced = false;
    int theme = 0;
    int exportFormat = -1; // -1 = match source, else WavFormat
    juce::String exportPattern { "{name}" };
    juce::File exportFolder;
    int editorWidth = 1120, editorHeight = 720;

    void setStatus (const juce::String&, bool error = false);
    void setHostRate (double);

    void loadFile (const juce::File&);
    void adoptAudio (std::shared_ptr<Audio>, const juce::File&);
    void clearSource();
    void extract();

    // Stops loading, analysis or export. A capture being saved is never cancelled.
    void cancelTask();         // everything that can be cancelled (Esc)
    void cancelLoadOrAnalysis();
    void cancelExport();
    bool exportCancellable() const { return exporting && exportingRegions; }
    bool busy() const { return loading || analyzing || exporting; }
    float progress() const { return progressValue->load(); }

    // Saves a take to disk and, when adopt is set, makes it the source.
    void storeCapture (std::shared_ptr<Audio>, bool adopt, Index lost, bool synchronous);

    // Project portability.
    juce::String missingSourceName() const;
    void relink (const juce::File&);          // accepts only the same audio
    void copySourceTo (const juce::File& folder); // the project then uses the copy
    static juce::int64 storageBytes();

    void setTailPolicy (TailPolicy);

    // True when a region carries something the user did: edits, a name or a MIDI note.
    static bool isUsers (const Region& r)
    {
        return r.manual || r.midiNote >= 0 || ! juce::String (r.name).matchesWildcard ("AQOREA_???*", false)
               || juce::String (r.name).contains (" ");
    }
    bool hasUserWork() const { return std::any_of (regions.begin(), regions.end(), isUsers); }

    Region* find (std::uint32_t id);
    int indexOf (std::uint32_t id) const;
    std::uint32_t primarySelection() const;
    void select (std::uint32_t id, bool toggle = false);
    void selectAll();

    // Call beginEdit once before a change (or a whole drag), commit after it.
    void beginEdit();
    void commit();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void undo();
    void redo();

    std::uint32_t addRegion (Index start, Index end);
    void addMarker (Index at);
    void splitAt (std::uint32_t id, Index at);
    void removeSelected();
    void duplicateSelected();
    void trimSelected();
    void mapSelectedToPads (int firstNote);

    void playSource();
    void playSelected (bool loop);
    void playInContext();
    void stop() { player.stop(); }
    juce::String verifySelected();
    void verifySelectedAsync();
    void nudgeSelected (bool start, double milliseconds);

    // selectedOnly: false exports every one-shot.
    void exportRegions (const juce::File& folder, bool selectedOnly);
    void exportOriginal (const juce::File& folder);
    juce::StringArray writeDragFiles (const std::vector<std::uint32_t>& ids);

    juce::ValueTree save() const;
    void restore (const juce::ValueTree&);

    static juce::File dataFolder();

private:
    void changed() { updateMidiMap(); sendChangeMessage(); }
    void updateMidiMap();
    Region manualRegion (Index start, Index end);
    juce::String nextName() const;
    void loadRestored();
    void startLoad (const juce::File&, std::function<void (Loaded)>);
    std::shared_ptr<std::atomic<bool>> newJob();
    void install (const Loaded&, const juce::File&);
    static Loaded prepare (std::shared_ptr<Audio>);

    Index savedLength = 0;
    double savedRate = 0;
    int savedChannels = 0;
    std::uint64_t sourceHash = 0;
    juce::String savedPath; // kept when the path cannot be used on this system

    double hostRate = 48000;
    std::uint32_t nextId = 1;
    int generation = 0;
    std::vector<std::vector<Region>> undoStack, redoStack;
    std::shared_ptr<std::atomic<bool>> cancelFlag = std::make_shared<std::atomic<bool>> (false);
    std::shared_ptr<std::atomic<float>> progressValue = std::make_shared<std::atomic<float>> (0.0f);
    std::shared_ptr<std::atomic<bool>> exportCancel = std::make_shared<std::atomic<bool>> (false);
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    juce::ThreadPool pool { juce::ThreadPool::Options{}.withNumberOfThreads (1) };

    // Runs work off the message thread, then done on it, unless the session is gone.
    juce::ThreadPool exportPool { juce::ThreadPool::Options{}.withNumberOfThreads (1) };

    template <typename Work, typename Done>
    void background (Work work, Done done) { background (pool, std::move (work), std::move (done)); }

    template <typename Work, typename Done>
    void background (juce::ThreadPool& target, Work work, Done done)
    {
        std::weak_ptr<bool> token = alive;
        target.addJob ([token, work = std::move (work), done = std::move (done)]() mutable
        {
            auto result = work();
            juce::MessageManager::callAsync ([token, done = std::move (done), result = std::move (result)]() mutable
            {
                if (token.lock() != nullptr) done (std::move (result));
            });
        });
    }
};
}
