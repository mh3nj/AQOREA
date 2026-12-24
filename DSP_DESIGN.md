# Detection and extraction

## Extraction

A one-shot is `Y[n,c] = X[n+s,c]` for a start sample `s`. The code is a range copy.

Sources of 24 bits or less are held exactly in 32-bit float. 32-bit integer sources also keep an integer copy, so they can be written back without loss. Export uses the source bit depth by default. Choosing a lower depth rounds the samples and applies no dither.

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

If Transient or Musical mode finds no peak, audible segments are used instead. Those results get low confidence.

## Tails

A region ends when its level stays below a gate for 80 ms. The gate is 60 dB under the file peak, raised if needed to stay above the noise floor. 20 ms of padding follows. A region never runs into the next one. If the sound is still audible at that point, it is marked as overlapping. Turning **Trim silence** off keeps everything up to the next region.

## Confidence

Confidence is a heuristic score built from how far the peak clears the threshold and how sharply the level rises. It is not a probability. Texture results are capped at 55%. Values under 60% are marked for checking.

Candidates that were rejected are counted and shown as ticks in the Advanced workspace, so you can add any that were real.

## Pitch

A YIN estimate between 30 Hz and 2 kHz, reported only when the signal is clearly periodic. It suggests a note and changes no audio. Chords and layered sounds often give no result or a misleading one.

## Determinism

The same audio and settings give the same regions on the same build. Results may differ by a sample or so between compilers and processors.

## Not covered

No source separation, no beat tracking and no machine learning. The method depends on a change in level or spectrum. Legato notes with little change and slow crossfades need manual markers.
