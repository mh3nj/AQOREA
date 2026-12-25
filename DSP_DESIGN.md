# Detection and extraction

## Extraction

A one-shot is `Y[n,c] = X[n+s,c]` for a start sample `s`. The code is a range copy.

Sources of 24 bits or less are held exactly in 32-bit float. 32-bit integer sources also keep an integer copy, so they can be written back without loss. Export uses the source bit depth by default, including unsigned 8-bit WAV for 8-bit sources. Choosing a lower depth rounds the samples and applies no dither.

## Terms

| Term | Meaning | AQOREA |
|---|---|---|
| Slicing | Cutting a file at markers | Yes, with Cut at next |
| One-shot extraction | Copying a sound with its attack and tail | Yes |
| Transient detection | Finding sharp changes in level or spectrum | Yes |
| Musical event detection | Finding note onsets | Basic |
| Texture segmentation | Splitting continuous material at quiet gaps | Yes |
| Stem or source separation | Pulling apart sounds that play together | No |

## Detection

1. Measure the peak and noise floor from 10 ms blocks.
2. Take short-time spectra per channel. Channels are never summed, so out-of-phase material cannot cancel.
3. Compute spectral flux on log magnitudes, comparing against the neighbouring bins of an earlier frame. This reduces false hits from vibrato.
4. Combine flux with the rise in frame energy.
5. Compare against an adaptive threshold: a local median plus an offset set by Sensitivity.
6. Pick peaks, applying hysteresis and a minimum spacing.
7. Refine each attack on a 1 ms envelope, then on individual samples.
8. Start the region at a quiet sample just before the attack (1 ms pre-roll by default).

| Mode | FFT at 48 kHz | Minimum spacing | Behaviour |
|---|---|---|---|
| Transient | 1024 | 40 ms | Sharp attacks |
| Musical | 2048 | 90 ms | Note onsets |
| Texture | 4096 | 250 ms | Audible segments separated by quiet, plus strong changes |
| Auto | 1024 | 40 ms, 18 ms for a different band | See below |

If Transient or Musical mode finds no peak, audible segments are used instead. Those results get low confidence.

### Auto

Auto adds to the steps above:

- Level rise is also measured in five bands. A rise of about 10 dB in one of the four above 150 Hz, together with real spectral change, counts as an event. This finds a quiet hat over a loud pad.
- A second event 18 to 120 ms after another is accepted when it rises in a band (2.5 kHz or higher) that the first one left alone. This finds a hat just after a kick.
- An event seen only in the upper bands has its attack located on a high-passed copy. The copy is used for timing only.
- The lowest band (under 150 Hz) cannot start an event, because it holds few bins and fluctuates on noise.
- If the adaptive threshold stays high for most of the file, the spectrum is changing all the time. The file is then analysed as Texture.

The Transient, Musical and Texture modes behave as in 1.0.0.

## Tails

A region ends when its level stays below a gate for 80 ms. The gate is 60 dB under the file peak, raised if needed to stay above the noise floor. 20 ms of padding follows.

If the sound is still audible when the next event starts, the tail policy applies.

**Cut at next** ends the region at the next event.

**Full tails** continues it. The decay rate is fitted to the stretch between the attack and the next event, and the region ends at the earliest of: the recording going quiet; 1.25 times the predicted decay time plus 150 ms; **Longest tail** after the attack. When no steady decay can be measured (a sustained or wavering sound, or a next event too close), only the first and last limits apply. The errors are meant to fall on the long side. A full tail is never shorter than the cut version.

The samples in the overlap belong to both regions and are copied unchanged into both.

## Confidence

Confidence is a heuristic score built from how far the peak clears the threshold and how sharply the level rises. It is not a probability. Texture results are capped at 55%. Values under 60% are marked for checking.

Candidates that were rejected are counted and shown as ticks in the Advanced workspace, so you can add any that were real.

## Pitch

A YIN estimate between 30 Hz and 2 kHz, reported only when the signal is clearly periodic. It suggests a note and changes no audio. Chords and layered sounds often give no result or a misleading one.

## Determinism

The same audio and settings give the same regions on the same build. Results may differ by a sample or so between compilers and processors.

## Not covered

No source separation, no beat tracking and no machine learning. The method depends on a change in level or spectrum. Legato notes with little change and slow crossfades need manual markers.
