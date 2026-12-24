#pragma once
// Decoding and file output. Uses JUCE's codecs, never the GUI. Do not call on the audio thread.
#include "Wav.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>

namespace aq
{
constexpr int kMaxChannels = 32;
constexpr Index kMaxSamplesTimesChannels = 300'000'000; // about 1.2 GB of float data

std::shared_ptr<Audio> decodeFile (const juce::File&, juce::String& error);
bool writeWavFile (const juce::File&, const Audio&, WavFormat, Index start, Index end, juce::String& error);

// Pattern tokens: {index} {name} {note} {source}
juce::String makeFileName (const juce::String& pattern, int index, const juce::String& name,
                           int midiNote, const juce::String& source);
}
