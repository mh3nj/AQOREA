#pragma once
// Decoding and file output. Uses JUCE's codecs, never the GUI. Do not call on the audio thread.
#include "Wav.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <cstdint>
#include <memory>

namespace aq
{
constexpr int kMaxChannels = 32;
constexpr Index kMaxSamplesTimesChannels = 300'000'000; // about 1.2 GB of float data

// Cancelling returns nullptr with an empty error.
std::shared_ptr<Audio> decodeFile (const juce::File&, juce::String& error, const std::atomic<bool>* cancel = nullptr,
                                   std::atomic<float>* progress = nullptr);
// Identifies decoded audio, to recognise a source file that moved.
std::uint64_t contentHash (const Audio&);
bool writeWavFile (const juce::File&, const Audio&, WavFormat, Index start, Index end, juce::String& error);

// Pattern tokens: {index} {name} {note} {source}
juce::String makeFileName (const juce::String& pattern, int index, const juce::String& name,
                           int midiNote, const juce::String& source);
}
