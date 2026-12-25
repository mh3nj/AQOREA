# Changelog

## v1.1.0 (unreleased)

### Added

- Auto detection, now the default for new instances
- Full tails that may overlap the next event, with a Cut at next option and a Longest tail setting
- Cancel and progress for loading, analysis and export
- Locate file for a missing source, Copy source to folder, storage size display
- 8-bit WAV export for 8-bit sources
- Keyboard: Enter, Esc and Alt+arrows
- Test manifest, evaluation of your own recordings, cross-platform CI with pluginval and sanitizers

### Fixed

- Tails were cut at the next event
- A project whose source path came from another operating system lost its one-shot list
- A capture could drop a block without reporting it, and a sample rate change could mix rates in one take
- A mono track previewed only the left channel of a stereo source
- Saving a capture, verifying a copy and saving the original blocked the window
- A long tail could stop re-extraction from finding the events under it
- Map selection to pads did not say when one-shots were left unmapped

### Unchanged

- Plugin identity and state version. Transient, Musical and Texture detection. Regions saved by 1.0.0.

## v1.0.0 (2026-12-24)

First build.

### Added

- VST3 audio effect with input capture and WAV, AIFF, FLAC, MP3 and OGG import
- Transient, Musical and Texture detection with confidence scores and pitch suggestions
- Waveform editor with region editing, markers, zoom and undo
- Preview, source comparison and copy verification
- WAV export (16, 24, 32-bit integer, 32-bit float), original export and drag-out
- MIDI triggering, pad mapping and velocity layers
- Simple and Advanced workspaces, six themes
