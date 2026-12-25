# AQOREA 1.0.0

AQOREA is a VST3 effect for finding one-shots in recordings and exporting exact copies of their source audio.

This release includes VST3 packages for Linux x86_64, Windows x64, and universal macOS (Apple silicon and Intel), along with the source code. Linux packages require glibc 2.35 or newer.

## Features

- Import audio or capture it from a DAW track.
- Detect regions in Transient, Musical, or Texture mode.
- Adjust boundaries, add or remove regions, rename them, and undo changes.
- Export WAV files at the source sample rate and bit depth, or drag them out of the plugin.
- Trigger one-shots over MIDI without changing their pitch.
- Choose from six themes.

## Known limitations

- Quiet hits under loud sustained sounds can be missed, and hits closer than about 40 ms may be merged. Add or adjust markers when needed.
- Detection confidence is an estimate. Review uncertain regions.
- Drag-out support depends on the host. Use Export if a drop is refused.
- Projects refer to source and capture files by path, so keep those files available.

See [README.md](README.md#limitations) for the full list of limitations and [BUILD.md](BUILD.md) to build from source.
