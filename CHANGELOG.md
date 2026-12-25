# Changelog

## v1.1.0 (2026-12-26)

Compared with 1.0.0, this release adds automatic detection, configurable tails, and safer project and capture handling.

### Added

- Auto detection, selected by default for new instances
- Full tails that can overlap the next event, with options to cut at the next event and limit tail length
- Progress and cancellation for loading, analysis, and export
- Locate file, Copy source to folder, and storage size display
- 8-bit WAV export for 8-bit sources
- Enter, Esc, and Alt+arrow keyboard shortcuts
- A test manifest, recording evaluation, and cross-platform CI with pluginval and sanitizers

### Fixed

- Full tails no longer stop at the next event
- Projects keep their one-shot list when their source path was saved on another operating system
- Capture reports dropped audio blocks and starts a new take when the sample rate changes
- Mono output previews the average of the first two source channels
- Saving captures, verifying copies, and exporting the original no longer block the window
- Long tails no longer hide later events during extraction
- Map selection to pads reports one-shots that could not be mapped

### Compatibility

- Projects saved by 1.0.0 keep their one-shots and detection mode, and open with Cut at next.
- Projects saved with Auto detection or 8-bit export in 1.1.0 should not be opened in 1.0.0. That version cannot read those settings correctly.
- Plugin identity and state version remain unchanged. Transient, Musical, and Texture detection are still available.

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
