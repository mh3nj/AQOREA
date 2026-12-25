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
    written = 0; lost = 0; full = false; paused = false;
    startThread();
    recording = true;
    return true;
}

void Recorder::push (const juce::AudioBuffer<float>& in, int channels)
{
    if (! recording.load() || paused.load()) return;
    const int n = in.getNumSamples();
    if (! lock.tryLock())
    {
        if (recording.load()) lost += n; // never drop without saying so
        return;
    }
    if (fifo != nullptr)
    {
        if (fifo->getFreeSpace() < n) lost += n;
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
    try
    {
        for (int c = 0; c < ring.getNumChannels(); ++c)
        {
            auto& d = data[(size_t) c];
            const float* src = ring.getReadPointer (c);
            d.insert (d.end(), src + r.startIndex1, src + r.startIndex1 + first);
            d.insert (d.end(), src + r.startIndex2, src + r.startIndex2 + (take - first));
        }
        written += take;
    }
    catch (const std::bad_alloc&)
    {
        for (auto& d : data) d.resize ((size_t) written.load()); // keep channels aligned
        full = true;
    }
}

void Recorder::run()
{
    while (! threadShouldExit()) { drain(); wait (50); }
}

std::shared_ptr<Audio> Recorder::stop()
{
    if (! recording.exchange (false)) return {};
    stopThread (-1);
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
    stopCapture (false, true); // closing the plugin must not throw the take away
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
    stopCapture (adopt, false);
}

void Processor::stopCapture (bool adopt, bool closing)
{
    if (! recorder.isRecording()) return;
    auto a = recorder.stop();
    const Index lost = recorder.lostSamples(); // read only after recording has stopped
    if (a == nullptr) { session.setStatus ("Nothing was captured. Check that audio is reaching the plugin.", true); return; }
    session.storeCapture (a, adopt, lost, closing);
}

void Processor::timerCallback()
{
    if (recorder.isRecording() && recorder.reachedLimit()) stopCapture();
    if (pendingRestores.load() == 0) takeSnapshot (session.save());
}

void Processor::prepareToPlay (double sampleRate, int)
{
    // A take cannot mix two rates: stop accepting input before the next block.
    if (recorder.isRecording() && std::abs (hostRate.load() - sampleRate) > 0.01) recorder.pause();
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
