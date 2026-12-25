# Architecture

```
src/core     No GUI code. Testable on its own.
  Audio.h      Source buffer, region model, slicing
  Analyzer     Detection, tail estimate, pitch
  Wav.h        WAV writer
  AudioIO      Decoding, file output, file names
  Peaks.h      Min/max pyramid for drawing
  Player.h     Preview and MIDI voices
src/plugin
  Processor    VST3 entry, capture, audio callback, state
  Session      One-shots, undo, jobs, export, persistence
  Editor       Window layout and commands
  WaveView     Waveform editor
  Panels.h     One-shot list, drag handle, Advanced panel
  Look.h, Palette.h   Themes
```

`Analyzer`, `Audio.h`, `Wav.h`, `Peaks.h` and `Player.h` use only the standard library. `AudioIO` uses JUCE's codecs.

## Threads

| Thread | Work |
|---|---|
| Audio | Copies input to the capture ring buffer, adds preview voices to the output |
| Message | Owns the session: regions, selection, undo, UI |
| Worker | Decoding, analysis, waveform peaks, level and content hash |
| File worker | Export, original copy, saving captures, source copy, copy verification |
| Capture | Moves audio from the ring buffer into growing storage |

The audio callback does not allocate, read files or wait for a lock. `Player` and `Recorder` use a try-lock: if the message thread is swapping data at that moment, the block skips preview or capture. A MIDI note arriving in exactly such a block is lost.

The source buffer is immutable and shared by pointer. A worker keeps its own reference, so loading a new file cannot free audio that is still being read. Results from an outdated job are discarded.

Closing the plugin cancels loading and analysis, finishes any export or capture save in progress, and saves an unfinished capture to disk.

Loading, analysis and export report progress and can be cancelled. A cancelled export removes the files it created. Saving a capture cannot be cancelled. Writing drag files and the final snapshot on close still happen on the message thread, because the system drag needs existing files and the plugin is about to disappear.

The recorder counts every sample it could not store, including a block that arrives while the lock is held, and the status line reports the gap. A change of sample rate ends the take before audio at the new rate is accepted.

## State

Plugin state is a small XML tree: settings, theme, window size, the source file path, a hash of the decoded source and the region list. Audio is never stored in it. Captures are saved as 32-bit float WAV files and referenced by path.

On reload, the file must have the same length, sample rate and hash. MP3 and OGG sources carry no hash, because decoding may differ slightly between processors. If it is missing or different, the region list is kept and **Locate file** is offered. A path written on another operating system is preserved as text until the file is located.

The state version is still 1. Version 1.1.0 adds `tailpolicy`, `maxtail`, `hash` and `channels`, detection mode 3 (Auto) and export format 4 (8-bit). A project saved by 1.1.0 and opened in 1.0.0 loses the new properties, reads Auto as Texture and reads 8-bit export as 32-bit float. One-shot positions are preserved.

Hosts that save state from a background thread get a snapshot taken on the message thread at most 250 ms earlier.

## Plugin identity

Manufacturer code `Aqor`, plugin code `Aqr1`, bundle ID `com.aqorea.aqorea`. Keep these unchanged after release, or existing projects will not find the plugin. Change them now if you want different values.

The plugin accepts matching input and output layouts from 1 to 16 channels and passes input through unchanged.
