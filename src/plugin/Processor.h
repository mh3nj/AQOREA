#pragma once
#include "Session.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace aq
{
// Records the plugin input. The audio thread only writes into a ring buffer;
// a worker thread moves it into growing storage.
class Recorder : private juce::Thread
{
public:
    Recorder() : juce::Thread ("AQOREA capture") {}
    ~Recorder() override { stop(); }

    bool start (int channels, double rate);
    std::shared_ptr<Audio> stop();
    void push (const juce::AudioBuffer<float>&, int channels); // audio thread

    bool isRecording() const { return recording.load(); }
    double seconds() const   { return rate > 0 ? (double) written.load() / rate : 0.0; }
    bool overflowed() const  { return lost.load() > 0; }
    Index lostSamples() const { return lost.load(); } // valid after stop() until the next start()
    // Stops accepting input at once. The take is kept for stop().
    void pause() { paused = true; }
    SpinLock& lockForTest() { return lock; }
    bool reachedLimit() const { return full.load(); }

private:
    void run() override;
    void drain();

    SpinLock lock;
    std::unique_ptr<juce::AbstractFifo> fifo;
    juce::AudioBuffer<float> ring;
    std::vector<std::vector<float>> data;
    double rate = 0;
    Index limit = 0;
    std::atomic<bool> recording { false }, paused { false }, full { false };
    std::atomic<Index> lost { 0 };
    std::atomic<Index> written { 0 };
};

class Processor : public juce::AudioProcessor, private juce::Timer
{
public:
    Processor();
    ~Processor() override;

    Session session;
    Recorder recorder;

    void startCapture();
    // adopt = false saves the take to disk without replacing the current source.
    void stopCapture (bool adopt = true);

    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "AQOREA"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void stopCapture (bool adopt, bool closing);
    void timerCallback() override; // state snapshot and capture limit
    std::atomic<double> hostRate { 48000.0 };
    juce::CriticalSection snapshotLock;
    juce::ValueTree snapshot;              // state as last seen on the message thread
    std::atomic<int> pendingRestores { 0 };
    void takeSnapshot (const juce::ValueTree&);
    JUCE_DECLARE_WEAK_REFERENCEABLE (Processor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
}
