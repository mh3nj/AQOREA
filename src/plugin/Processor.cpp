#include "Processor.h"
#include "Editor.h"

namespace aq
{
bool Recorder::start (int channels, double sampleRate)
{
    stop();
    if (channels < 1 || sampleRate <= 0) return false;
    auto f = std::make_unique<juce::AbstractFifo> ((int) (sampleRate * 4));
    juce::AudioBuffer<float> b (channels, f->getTotalSize());
    lock.lock();
    fifo = std::move (f);
    ring = std::move (b);
    lock.unlock();
    data.assign ((size_t) channels, {});
    rate = sampleRate;
    limit = std::min<Index> ((Index) (sampleRate * 60 * 30), kMaxSamplesTimesChannels / channels);
    written = 0; dropped = false; full = false;
    startThread();
    recording = true;
    return true;
}

void Recorder::push (const juce::AudioBuffer<float>& in, int channels)
{
    if (! recording.load() || ! lock.tryLock()) return;
    if (fifo != nullptr)
    {
        const int n = in.getNumSamples();
        if (fifo->getFreeSpace() < n) dropped = true;
        else
        {
            const auto w = fifo->write (n);
            for (int c = 0; c < ring.getNumChannels(); ++c)
            {
                if (c < channels)
                {
                    if (w.blockSize1 > 0) ring.copyFrom (c, w.startIndex1, in, c, 0, w.blockSize1);
                    if (w.blockSize2 > 0) ring.copyFrom (c, w.startIndex2, in, c, w.blockSize1, w.blockSize2);
                }
                else { ring.clear (c, w.startIndex1, w.blockSize1); ring.clear (c, w.startIndex2, w.blockSize2); }
            }
        }
    }
    lock.unlock();
}

void Recorder::drain()
{
    if (fifo == nullptr) return;
    const auto r = fifo->read (fifo->getNumReady());
    const int take = (int) std::min<Index> (r.blockSize1 + r.blockSize2, limit - written.load());
    if (take <= 0) { if (written.load() >= limit) full = true; return; }
    const int first = std::min (take, r.blockSize1);
    for (int c = 0; c < ring.getNumChannels(); ++c)
    {
        auto& d = data[(size_t) c];
        const float* src = ring.getReadPointer (c);
        d.insert (d.end(), src + r.startIndex1, src + r.startIndex1 + first);
        d.insert (d.end(), src + r.startIndex2, src + r.startIndex2 + (take - first));
    }
    written += take;
}

void Recorder::run()
{
    while (! threadShouldExit()) { drain(); wait (50); }
}

std::shared_ptr<Audio> Recorder::stop()
{
    if (! recording.exchange (false)) return {};
    stopThread (2000);
    lock.lock(); lock.unlock(); // any push in progress has finished
    drain();
    if (written.load() == 0) return {};
    auto a = std::make_shared<Audio>();
    a->sampleRate = rate;
    a->kind = SampleKind::Float32;
    a->ch = std::move (data);
    data.clear();
    return a;
}

Processor::Processor()
    : juce::AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                             .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    takeSnapshot (session.save());
    startTimerHz (4);
}

Processor::~Processor()
{
    stopTimer();
    stopCapture (false); // closing the plugin must not throw the take away
}

void Processor::startCapture()
{
    session.stop();
    if (recorder.start (getTotalNumInputChannels(), hostRate.load()))
        session.setStatus ("Capturing the plugin input. Press Stop when done.");
    else
        session.setStatus ("No input channels to capture from.", true);
}

void Processor::stopCapture (bool adopt)
{
    if (! recorder.isRecording()) return;
    const bool lost = recorder.overflowed();
    auto a = recorder.stop();
    if (a == nullptr) { session.setStatus ("Nothing was captured. Check that audio is reaching the plugin.", true); return; }
    // NaN or infinity cannot be stored as audio; such a file would not load again.
    Index invalid = 0;
    for (auto& c : a->ch)
        for (auto& v : c)
            if (! std::isfinite (v)) { v = 0.0f; ++invalid; }

    // Saved to disk so the project can reload it without bloating plugin state.
    const auto file = Session::dataFolder().getChildFile ("Captures")
                        .getChildFile ("capture-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".wav")
                        .getNonexistentSibling (false);
    juce::String error;
    const bool saved = writeWavFile (file, *a, WavFormat::Float32, 0, a->length(), error);
    if (! adopt)
    {
        session.setStatus (saved ? "Capture stopped. Your one-shots are unchanged; the take is in " + file.getFullPathName() : "Capture could not be saved. " + error, true);
        return;
    }
    session.adoptAudio (a, saved ? file : juce::File());
    if (invalid > 0) session.setStatus ("The input held " + juce::String (invalid) + " invalid samples, stored as silence. Check the plugin before AQOREA.", true);
    else if (! saved) session.setStatus ("Captured, but not saved to disk, so it will not reload with the project. " + error, true);
    else if (lost) session.setStatus ("Captured with gaps: the computer could not keep up.", true);
    else session.setStatus ("Captured " + juce::String (a->seconds(), 1) + " s. Press Extract.");
}

void Processor::timerCallback()
{
    if (recorder.isRecording() && recorder.reachedLimit()) stopCapture();
    if (pendingRestores.load() == 0) takeSnapshot (session.save());
}

void Processor::prepareToPlay (double sampleRate, int)
{
    hostRate = sampleRate;
    auto apply = [this, sampleRate]
    {
        stopCapture (! session.hasUserWork());
        session.setHostRate (sampleRate);
    };
    if (juce::MessageManager::getInstance()->isThisTheMessageThread()) apply();
    else
    {
        juce::WeakReference<Processor> self (this);
        juce::MessageManager::callAsync ([self, apply] { if (self != nullptr) apply(); });
    }
}

void Processor::releaseResources() { session.player.stop(); }

bool Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return in == l.getMainOutputChannelSet() && ! in.isDisabled() && in.size() <= 16;
}

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int ins = getTotalNumInputChannels(), outs = getTotalNumOutputChannels(), n = buffer.getNumSamples();
    for (int c = ins; c < outs; ++c) buffer.clear (c, 0, n);

    recorder.push (buffer, ins); // before preview is mixed in

    // Input passes through untouched; preview and MIDI one-shots are added.
    auto& p = session.player;
    if (! p.lockBlock()) return;
    int done = 0;
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        if (! msg.isNoteOn()) continue;
        const int at = juce::jlimit (0, n, m.samplePosition);
        p.render (buffer.getArrayOfWritePointers(), outs, done, at - done);
        done = at;
        p.noteOn (msg.getNoteNumber(), msg.getVelocity());
    }
    p.render (buffer.getArrayOfWritePointers(), outs, done, n - done);
    p.unlockBlock();
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

void Processor::takeSnapshot (const juce::ValueTree& t)
{
    const juce::ScopedLock sl (snapshotLock);
    snapshot = t;
}

void Processor::getStateInformation (juce::MemoryBlock& dest)
{
    // Hosts may call this from any thread. Off the message thread, use the
    // snapshot (at most 250 ms old) instead of waiting on the message thread.
    juce::ValueTree state;
    if (juce::MessageManager::getInstance()->isThisTheMessageThread()) state = session.save();
    else { const juce::ScopedLock sl (snapshotLock); state = snapshot.createCopy(); }
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void Processor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    const auto tree = juce::ValueTree::fromXml (*xml);
    if (! tree.hasType ("AQOREA")) return;
    if (juce::MessageManager::getInstance()->isThisTheMessageThread()) { session.restore (tree); takeSnapshot (session.save()); return; }
    takeSnapshot (tree.createCopy());
    ++pendingRestores;
    juce::WeakReference<Processor> self (this);
    juce::MessageManager::callAsync ([self, tree]
    {
        if (self != nullptr) { self->session.restore (tree); --self->pendingRestores; }
    });
}
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new aq::Processor(); }
