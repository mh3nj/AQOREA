# Testing

Measured on 24 December 2026, Linux x86_64 (Ubuntu 24.04, GCC 13), 2 cores of an Intel Xeon at 2.6 GHz.

## Summary

| Check | Result |
|---|---|
| Engine tests | 1486 checks, 0 failures |
| Plugin tests | 127 checks, 0 failures |
| Steinberg VST3 validator (SDK 3.8.1) | 47 passed, 0 failed |
| pluginval, strictness 10 | Passed |
| AddressSanitizer and UndefinedBehaviorSanitizer | No findings in AQOREA code. One warning inside JUCE's FLAC codec. |
| DAW hosts | Not tested |
| Windows | Not built |

## Fidelity

Round trips cover 16, 24 and 32-bit integer and 32-bit float WAV at 22.05, 44.1, 48, 96 and 192 kHz with 1, 2 and 6 channels. The exported PCM bytes match the same range of the source file. FLAC and AIFF decode bit-exactly. MP3 and OGG were checked by hand for decoding and detection; they are lossy, so there is no exact reference.

Plugin tests confirm that input passes through unchanged, capture stores exactly what arrived, and preview and MIDI playback match the source at equal sample rates with block sizes of 1, 64, 441 and 2048.

## Detection

The test material is synthetic: generated kicks, noise bursts and harmonic tones with known attack times. It is not recordings of real instruments, vocals or field audio. Treat these numbers as a check that the engine works, not as accuracy on real material.

TP is a correct detection, FP a false one, FN a missed event. Times are the error in the attack position.

```
Detection on synthetic fixtures (default settings per mode)
fixture                            truth  TP  FP  FN   mean ms    max ms  time ms
01 isolated kick                       1   1   0   0      0.06      0.06      6.7
02 kick loop                           8   8   0   0      0.06      0.06     21.2
03 snare and clap loop                 8   8   0   0      0.00      0.00     20.6
04 closed hats                        16  16   0   0      0.00      0.02     11.6
05 open hats                           4   4   0   0      0.00      0.00     21.0
06 shaker (30 ms attack)              10  10   0   0      1.78      2.54     15.0
07 piano single note                   1   1   0   0      0.17      0.17     14.9
08 repeated piano note                 5   5   0   0      0.17      0.17     25.4
09 piano chords                        3   3   0   0      0.15      0.15     29.7
10 guitar plucks                       6   6   0   0      0.16      0.19     18.6
11 sustained guitar                    2   2   0   0      0.18      0.19     34.8
12 bass                                4   4   0   0      0.53      0.58     22.4
13 synth plucks                        8   8   0   0      0.12      0.12     14.8
14 synth pads (0.8 s attack)           2   2   0   0      2.25      2.58     44.9
15 vocal-like vibrato phrases          3   3   0   0      3.06      3.06     24.1
16 ambient texture (one region)        1   1   0   0     17.62     17.62     31.2
17 overlapping events                  3   3   0   0      2.22      3.31     14.6
18 very quiet (-56 dBFS)               8   8   0   0      0.06      0.06     21.2
19 loud, clipped                       8   8   0   0      0.00      0.00     21.5
20 noisy (-40 dBFS floor)              8   8   0   0      0.00      0.00     22.7
total: TP 109, FP 0, FN 0, precision 1.000, recall 1.000
Hard cases (measured, not required to pass)
fixture                            truth  TP  FP  FN   mean ms    max ms  time ms
H1 legato notes, soft attack           6   6   0   0     11.49     21.67     16.7
H2 quiet hats over loud pad            8   0   1   8      0.00      0.00     24.7
H3 flam: hat 30 ms after kick         16   8   0   8      0.06      0.06     24.1
H4 heavy noise (-25 dBFS)              8   8   1   0      0.49      0.50     23.4
H5 fast roll, 45 ms spacing           24  24   0   0      0.00      0.02     17.8
total: TP 46, FP 2, FN 16, precision 0.958, recall 0.742
10 min stereo 48 kHz: 1190 of 1190 events in 2.95 s
round trips: 60 rate/channel/format combinations
```

The first table was used while tuning, so it cannot show how well the detector generalises. The hard cases show two clear weaknesses: quiet hats over a loud pad are all missed, and a hat 30 ms after a kick is merged with it. In this set the detector makes no separate boundary for the second sound.

Boundary ends were tested for one property: a long decaying note is at least 50 dB down where its region ends. End positions were not otherwise scored.

A 10-minute stereo file at 48 kHz analyses in about 3 seconds.

## Still to do

1. Load the plugin in the DAWs you care about, for example Reaper, FL Studio, Ableton Live, Bitwig and Ardour.
2. In each one, check capture, file drop, drag-out, MIDI, keyboard shortcuts and project reload.
3. Run Extract on real recordings from the 20 categories and note misses.
4. Listen through long sessions in the theme you prefer.
