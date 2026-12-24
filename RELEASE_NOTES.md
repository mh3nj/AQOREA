# AQOREA v1.0.0

AQOREA is a VST3 effect that turns recordings into one-shots without altering the audio.

This is the v1.0.0 release. It is released under the MIT license and includes a Windows x64 VST3 build.

## What you can do

- Import a file or capture from your DAW track.
- Extract sounds in Transient, Musical or Texture mode.
- Fix boundaries, add or remove regions, rename and undo.
- Export WAV files at the source sample rate and bit depth, or drag them out.
- Trigger one-shots over MIDI without changing their pitch.
- Choose from six themes built on the AQOREA colours.

## Download contents

A Linux x86_64 VST3 (glibc 2.38 or newer), a Windows x64 VST3, and the source code.

## Known issues

- Quiet sounds under loud ones can be missed, and hits closer than about 40 ms are merged. Add markers by hand in these cases.
- Confidence scores are estimates. Check anything marked with a question mark.
- Drag-out depends on the host. Use Export if a drop is refused.
- Projects refer to source and capture files by path, so keep those files.

The full list is in [README.md](README.md#limitations).
