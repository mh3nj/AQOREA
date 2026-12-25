# AQOREA

![AQOREA banner](docs/images/banner.webp)

AQOREA is a VST3 audio effect for finding and shaping one-shots in recordings. It marks sounds in time, then exports copies of the source audio without resynthesis, pitch changes, normalization, or fades.

[![Linux](https://img.shields.io/badge/Linux-x86__64-fcc624?logo=linux&logoColor=222)](#download)
[![Windows](https://img.shields.io/badge/Windows-x64-0078d4?logo=windows&logoColor=white)](#download)
[![macOS](https://img.shields.io/badge/macOS-universal-555555?logo=apple&logoColor=white)](#download)
[![VST3](https://img.shields.io/badge/plugin-VST3-8b5cf6)](#install)
[![License: MIT](https://img.shields.io/badge/license-MIT-2ea44f)](LICENSE)

## Download

Get the latest release and its platform packages from [GitHub Releases](https://github.com/mh3nj/AQOREA/releases/latest).

| Package | System | Notes |
|---|---|---|
| Linux x86_64 VST3 | Linux | Built on Ubuntu 22.04. Requires glibc 2.35 or newer. |
| Windows x64 VST3 | Windows 10 or newer | VST3 bundle for 64-bit hosts. |
| macOS universal VST3 | macOS | Universal binary for Apple silicon and Intel Macs. |

Each download is a zip containing the `AQOREA.vst3` bundle. Extract the whole bundle into the VST3 folder for your system, then rescan plugins in your DAW.

## Screenshots

| Simple workspace | Advanced workspace | Warm Ivory theme |
|---|---|---|
| ![Simple workspace](docs/images/simple.webp) | ![Advanced workspace](docs/images/advanced.webp) | ![Warm Ivory theme](docs/images/theme-warm-ivory.webp) |

## Demo

Video demo will be added here.

<!-- Paste a GitHub-hosted video URL on its own line here. GitHub renders user-attachments video URLs as an embedded player. -->

## What it does

- Import audio files or capture audio from a DAW track.
- Find regions in Transient, Musical, or Texture mode.
- Adjust boundaries, add or remove regions, rename them, and undo edits.
- Preview one-shots and export WAV files at the source sample rate and bit depth.
- Map one-shots to MIDI notes without changing their pitch.
- Choose from six themes.

| Mode | Good starting point |
|---|---|
| Transient | Drums, percussion, plucks, and short effects |
| Musical | Piano, guitar, bass, and synth notes |
| Texture | Pads, vocals, and ambience |

Detection is a starting point, not a substitute for listening. A dashed marker with a question mark means its position is uncertain. Drag region edges to adjust them, drag across empty space to add a region, or double-click empty space to add a marker. Re-running Extract preserves regions you have edited, renamed, or mapped to MIDI.

## Use it

1. Add AQOREA to an audio track.
2. Drop an audio file into the plugin, or press **Capture**, play the track, then press **Stop capture**.
3. Choose a detection mode and press **Extract**.
4. Select a one-shot to preview it, then export it or drag it out of the plugin.

**Verify copy** exports the selected region with your current settings, reads it back, and compares it with the source.

## Install

Copy the complete `AQOREA.vst3` folder from the zip to the VST3 directory used by your DAW.

| System | Default VST3 folder |
|---|---|
| Linux | `~/.vst3/` |
| Windows | `C:\Program Files\Common Files\VST3\` |
| macOS | `~/Library/Audio/Plug-Ins/VST3/` |

Some DAWs use a custom plugin path. Check the host's settings if AQOREA does not appear after a rescan.

## MIDI and keyboard

In the **Advanced** workspace, assign a MIDI note to each one-shot or use **Map selection to pads**, which starts at C1 (MIDI note 36). Multiple one-shots can share a note with different velocity ranges. MIDI triggers playback and does not transpose samples. Whether MIDI reaches an audio effect depends on the DAW.

| Key | Action |
|---|---|
| Space | Play or stop |
| Arrow keys | Select the previous or next one-shot |
| Ctrl/Cmd+Z, Ctrl/Cmd+Shift+Z | Undo or redo |
| Ctrl/Cmd+A, Ctrl/Cmd+D | Select all or duplicate |
| Delete | Remove the selection |
| M | Add a marker at the pointer |
| R | Rename |
| E | Open the export menu |
| F, +, - | Fit or zoom |

Click inside the plugin before using shortcuts. Some DAWs reserve keys for their own commands.

## Files AQOREA writes

| File | Location |
|---|---|
| Captures | `AQOREA/Captures` in the user application data folder |
| Dragged one-shots | `AQOREA/Dragged` in the same folder |
| Exports | The folder you choose |

The application data folder is `%APPDATA%` on Windows and `~/.config` on Linux. AQOREA does not delete these files. Projects and DAW sessions may still refer to them.

## Limitations

- AQOREA marks regions in time; it does not separate overlapping sounds.
- A quiet hit under a loud sustained sound can be missed. Hits less than about 40 ms apart are usually merged.
- Preview plays only as many channels as the plugin output supports. Export keeps all source channels.
- Preview is resampled when the host and source sample rates differ. Export is not resampled.
- One-shot exports do not preserve source metadata. **Export original** copies the source file unchanged.
- MP3 files may include encoder padding at the start.
- Capture stops after 30 minutes. Imports are limited to about 300 million samples across all channels.
- There is no sample collection, pad grid, or cancel button for a running analysis.

## Build and project notes

See [BUILD.md](BUILD.md) for build requirements and commands. Design and testing notes are in [ARCHITECTURE.md](ARCHITECTURE.md), [DSP_DESIGN.md](DSP_DESIGN.md), [UI_DESIGN.md](UI_DESIGN.md), and [TESTING.md](TESTING.md). Release history and dependency notices are in [CHANGELOG.md](CHANGELOG.md), [RELEASE_NOTES.md](RELEASE_NOTES.md), and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

AQOREA is released under the [MIT License](LICENSE). JUCE is available under AGPLv3 or a commercial licence. Review [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) before distributing a closed-source build.
