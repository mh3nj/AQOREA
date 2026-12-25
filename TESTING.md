# Testing

Measured on 26 December 2026 on Linux x86_64 (Ubuntu 24.04, GCC 13), 2 cores of an Intel Xeon at 2.6 GHz. These results are for the 1.1.0 changes on top of commit 7fe32f7.

## Summary

| Check | Result |
|---|---|
| Engine tests, Release | 3424 checks, 0 failures |
| Plugin tests, Release | 211 checks, 0 failures |
| Engine tests with AddressSanitizer and UndefinedBehaviorSanitizer | 3424 checks, 0 failures. One warning inside JUCE's FLAC codec. |
| Plugin tests with the same sanitizers (leak detection off) | 211 checks, 0 failures |
| Steinberg VST3 validator (SDK 3.8.1) | 47 passed, 0 failed |
| pluginval 1.0.4, strictness 10 | Passed |
| Clean configure and build, JUCE fetched by commit hash | Passed |
| GitHub Actions release build, Linux x86_64 | Build, engine tests, plugin tests and pluginval passed |
| GitHub Actions release build, macOS universal | Build, engine tests, plugin tests and pluginval passed |
| GitHub Actions release build, Windows x64 | Build, engine tests and plugin tests passed; pluginval could not start because `unzip` is unavailable on the runner |
| AddressSanitizer and UndefinedBehaviorSanitizer | Passed on Linux |
| DAW hosts | Not tested |

The engine sanitizer warning is a left shift of a negative value at juce_FlacAudioFormat.cpp line 339.

The project's own plugin sources give two float comparison warnings (Analyzer.cpp line 599, WaveView.cpp line 351). The test sources give a few more.

## Running the tests

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

This builds `aq_tests` and `aq_plugin_tests`. See [BUILD.md](BUILD.md) for options, including `AQ_SANITIZE`. On Linux without a display, run the plugin tests under `xvfb-run`.

`aq_tests --manifest` prints the fixture manifest. It is stored in `tests/manifest.csv`, and the tests fail if the two differ. `aq_tests --eval <folder>` scores your own recordings: place a `.onsets.txt` file with the true attack times next to each audio file.

## Fidelity

| Area | What was checked |
|---|---|
| WAV | 60 combinations of sample rate (22.05 to 192 kHz), channel count (1, 2, 6) and format. Exported PCM bytes match the same range of the source. |
| 8-bit | An 8-bit source exports as 8-bit unsigned PCM. |
| FLAC and AIFF | 16 and 24-bit files decode bit-exactly. |
| MP3 and OGG | Lossy, so there is no exact reference. Not measured. |
| Plugin | Input passes through unchanged. Capture stores what arrived, and a lost block is reported. |
| Playback | Preview and MIDI match the source at equal sample rates. A mono output averages the first two source channels. |
| Tails | A full region never ends before the trimmed one and starts on the same sample. Overlapping regions contain unaltered source samples. |

## Compatibility

A plugin test loads a 1.0.0 state and checks that its regions are kept and that it opens with Cut at next. The three manual modes, with Cut at next, give the same start, onset, end, overlap flag and confidence as 1.0.0 on every fixture. That comparison was run once against a build of the old code and is not part of the test programs.

## Detection

The material is synthetic: generated kicks, noise bursts, claps, cymbals and harmonic tones with known attack times. It is not recordings of instruments, vocals or field audio, so these figures do not show accuracy on real material.

Manual means the fixture's intended manual mode. Precision is the share of detections that are correct. Recall is the share of true events found.

| Set | Manual precision | Manual recall | Auto precision | Auto recall |
|---|---|---|---|---|
| Regression fixtures (131 events) | 1.000 | 1.000 | 1.000 | 1.000 |
| Hard cases (62 events) | 0.958 | 0.742 | 0.968 | 0.984 |
| Held-out variations (59 events) | 0.875 | 0.475 | 0.891 | 0.831 |

The regression fixtures and hard cases were used while tuning. The held-out variations are closer to a fair estimate, but they come from the same generator and were written by the same author as the detector.

Known failures:

| Case | Result in Auto |
|---|---|
| Hat 22 ms after a kick (V2) | 10 of 16 events missed, 2 false detections |
| Very low bass, mono (V4) | 2 false detections |
| Legato notes with a soft attack (H1) | 1 of 6 missed |
| Quiet hats over a loud pad (H2) | All found, 1 false detection |
| Heavy noise at -25 dBFS (H4) | 1 false detection |

Position error was not rescored for region ends. The tail tests cover overlap, the longest tail limit, a reverb-like tail and short hits inside a long loop.

A 10-minute stereo file at 48 kHz with 1190 kicks analyses in 2.5 seconds, with all events found.

## Not tested

- Loading in any DAW, including project reload, drag-out and MIDI routing
- Windows pluginval after the workflow's Windows archive-extraction fix
- Real recordings
- Screen readers
- An independent code review. The changes were reviewed only by their author.

## Follow-up testing

- Open a project saved with 1.0.0 in a DAW and compare its regions.
- Check capture, file drop, drag-out, MIDI, keyboard shortcuts and reload in supported DAWs.
- Run Extract on real recordings and record misses.
