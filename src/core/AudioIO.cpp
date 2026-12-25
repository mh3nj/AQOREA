#include "AudioIO.h"
#include "Analyzer.h"
#include <cstring>

namespace aq
{
std::uint64_t contentHash (const Audio& a)
{
    std::uint64_t h = 1469598103934665603ull;
    for (auto& c : a.ch)
        for (float v : c)
        {
            std::uint32_t bits; std::memcpy (&bits, &v, 4);
            h = (h ^ bits) * 1099511628211ull;
        }
    return h;
}

std::shared_ptr<Audio> decodeFile (const juce::File& file, juce::String& error, const std::atomic<bool>* cancel,
                                   std::atomic<float>* progress)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats(); // WAV, AIFF, FLAC, OGG, MP3
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (r == nullptr) { error = "Unsupported or damaged file: " + file.getFileName(); return {}; }

    const int ch = (int) r->numChannels;
    const Index n = (Index) r->lengthInSamples;
    if (ch < 1 || n < 1) { error = "The file contains no audio."; return {}; }
    if (ch > kMaxChannels) { error = "More than 32 channels is not supported."; return {}; }
    if (n > kMaxSamplesTimesChannels / ch) { error = "The file is too long to load into memory."; return {}; }

    if (! (r->sampleRate >= 1000.0 && r->sampleRate <= 768000.0)) { error = "Unsupported sample rate."; return {}; }

    auto a = std::make_shared<Audio>();
    a->sampleRate = r->sampleRate;
    const auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".mp3" || ext == ".ogg") a->kind = SampleKind::Lossy;
    else if (r->usesFloatingPointData)  a->kind = SampleKind::Float32;
    else a->kind = r->bitsPerSample <= 8 ? SampleKind::Int8 : r->bitsPerSample <= 16 ? SampleKind::Int16
                 : r->bitsPerSample <= 24 ? SampleKind::Int24 : SampleKind::Int32;

    try
    {
        a->ch.assign ((size_t) ch, std::vector<float> ((size_t) n));
        if (a->kind == SampleKind::Int32) a->exact.assign ((size_t) ch, std::vector<std::int32_t> ((size_t) n));

        const int chunk = 65536;
        std::vector<std::vector<int>> tmp ((size_t) ch, std::vector<int> (chunk));
        std::vector<int*> ptr;
        for (auto& t : tmp) ptr.push_back (t.data());

        for (Index pos = 0; pos < n; pos += chunk)
        {
            if (cancel != nullptr && cancel->load()) { error.clear(); return {}; }
            if (progress != nullptr) progress->store ((float) pos / (float) n);
            const int count = (int) std::min<Index> (chunk, n - pos);
            if (! r->read (ptr.data(), ch, pos, count, false)) { error = "Read error: " + file.getFileName(); return {}; }
            for (int c = 0; c < ch; ++c)
            {
                float* dst = a->ch[(size_t) c].data() + pos;
                if (r->usesFloatingPointData)
                    std::memcpy (dst, tmp[(size_t) c].data(), (size_t) count * sizeof (float));
                else
                    for (int i = 0; i < count; ++i)
                        dst[i] = (float) ((double) tmp[(size_t) c][(size_t) i] / 2147483648.0); // exact up to 24 bit
                if (! a->exact.empty())
                    std::copy_n (tmp[(size_t) c].data(), count, a->exact[(size_t) c].data() + pos);
            }
        }
    }
    catch (const std::bad_alloc&) { error = "Not enough memory to load this file."; return {}; }

    // Non-finite values in float files would break analysis and playback.
    for (auto& c : a->ch)
        for (auto& v : c)
            if (! std::isfinite (v)) { error = "The file contains invalid (NaN or infinite) samples."; return {}; }
    return a;
}

bool writeWavFile (const juce::File& file, const Audio& a, WavFormat fmt, Index start, Index end, juce::String& error)
{
    const auto bytes = encodeWav (a, fmt, start, end);
    if (bytes.empty()) { error = "Nothing to write, or the file would exceed the 4 GB WAV limit."; return false; }
    if (! file.getParentDirectory().createDirectory()) { error = "Cannot create folder: " + file.getParentDirectory().getFullPathName(); return false; }
    if (! file.replaceWithData (bytes.data(), bytes.size())) { error = "Cannot write: " + file.getFullPathName(); return false; }
    return true;
}

juce::String makeFileName (const juce::String& pattern, int index, const juce::String& name,
                           int midiNote, const juce::String& source)
{
    auto s = pattern.isEmpty() ? juce::String ("AQOREA_{index}") : pattern;
    s = s.replace ("{index}", juce::String (index).paddedLeft ('0', 3))
         .replace ("{name}", name)
         .replace ("{note}", midiNote >= 0 ? juce::String (midiName (midiNote)) : juce::String ("none"))
         .replace ("{source}", source);
    s = juce::File::createLegalFileName (s).trim();
    return (s.isEmpty() ? "AQOREA_" + juce::String (index).paddedLeft ('0', 3) : s) + ".wav";
}
}
