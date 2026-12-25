# AQOREA

![AQOREA banner](docs/images/banner.webp)

AQOREA is a VST3 audio effect for finding and shaping one-shots in recordings. It marks sounds in time, then exports copies of the source audio without resynthesis, pitch changes, normalization, or fades. It does not separate instruments or layers.

[![Linux](https://img.shields.io/badge/Linux-x86__64-fcc624?logo=linux&logoColor=222)](#download)
[![Windows](https://img.shields.io/badge/Windows-x64-0078d4?logo=windows&logoColor=white)](#download)
[![macOS](https://img.shields.io/badge/macOS-universal-555555?logo=apple&logoColor=white)](#download)
[![VST3](https://img.shields.io/badge/plugin-VST3-8b5cf6)](#install)
[![License: AGPL-3.0](https://img.shields.io/badge/license-AGPL--3.0-2ea44f)](LICENSE)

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

https://github.com/user-attachments/assets/008af6bb-5b1e-4150-b688-c0c45f2b2227

## What it does

- Import audio files or capture audio from a DAW track.
- Find one-shots with Auto detection, or choose Transient, Musical, or Texture.
- Keep each sound's full tail, even where it overlaps the next event, or cut at the next event.
- Adjust boundaries, add or remove regions, rename them, and undo edits.
- Preview one-shots and export WAV files at the source sample rate and bit depth.
- Map one-shots to MIDI notes without changing their pitch.
- Choose from six themes.

| Mode | What it does |
|---|---|
| Auto | The default. Watches several frequency bands, and treats continuously changing material such as ambience as texture |
| Transient | Drums, percussion, plucks, and short effects |
| Musical | Piano, guitar, bass, and synth notes |
| Texture | Pads, vocals, and ambience |

Simple shows Auto only. The manual modes and detection settings are in **Advanced**.

### Tails

| Setting | Result |
|---|---|
| Full tails (default) | A sound that is still audible at the next event keeps playing into it. It ends when the recording goes quiet, when its own measured decay has run out, or after **Longest tail** (5 seconds) |
| Cut at next | A one-shot ends where the next event starts |

A full tail contains whatever else plays during it, because AQOREA cannot separate overlapping sounds. In a busy loop, choose **Cut at next** for clean single hits. Ends you set by hand are never moved.

Projects saved with 1.0.0 open with their one-shots unchanged, their own detection mode, and **Cut at next**.

Detection is a starting point, not a substitute for listening. A dashed marker with a question mark means its position is uncertain. Drag region edges to adjust them, drag across empty space to add a region, or double-click empty space to add a marker. Re-running Extract preserves regions you have edited, renamed, or mapped to MIDI.

## Use it

1. Add AQOREA to an audio track.
2. Drop an audio file into the plugin, or press **Capture**, play the track, then press **Stop capture**.
3. Press **Extract**. **Cancel** or Esc stops a long analysis.
4. Select a one-shot to preview it, then export it or drag it out of the plugin.

**Verify copy** exports the selected region with your current settings, reads it back, and compares it with the source.

## Projects and source files

A DAW project stores the path of the source file, the one-shot list and your settings. It does not contain audio.

- **Copy source to folder** (Advanced, Info page) copies the source next to your project and uses that copy.
- If the source cannot be found, the one-shot list is kept. Press **Locate file** and choose the same audio. A different recording is refused.
- **Show storage folder** reports how much space captures and dragged files use. AQOREA never deletes them, because a project may refer to them.

## Install

Copy the complete `AQOREA.vst3` folder from the zip to the VST3 directory used by your DAW.

| System | Default VST3 folder |
|---|---|
| Linux | `~/.vst3/` |
| Windows | `C:\Program Files\Common Files\VST3\` |
| macOS | `~/Library/Audio/Plug-Ins/VST3/` |

Some DAWs use a custom plugin path. Check the host's settings if AQOREA does not appear after a rescan.

## MIDI and keyboard

In the **Advanced** workspace, assign a MIDI note to each one-shot or use **Map selection to pads**, which starts at C1 (MIDI note 36, with middle C as C3). Multiple one-shots can share a note with different velocity ranges. MIDI triggers playback and does not transpose samples. A one-shot plays to its end; note-off is ignored. Fifteen one-shots can sound at once, and the next note takes over the oldest voice without a fade. Whether MIDI reaches an audio effect depends on the DAW.

| Key | Action |
|---|---|
| Space | Play or stop |
| Enter | Extract |
| Esc | Cancel loading, analysis or export |
| Alt+Left, Alt+Right | Move the end of the selection by 1 ms (add Shift for the start) |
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

The application data folder is `%APPDATA%` on Windows, `~/Library` on macOS and `~/.config` on Linux. AQOREA does not delete these files. Projects and DAW sessions may still refer to them.

## Limitations

- AQOREA marks regions in time; it does not separate overlapping sounds.
- Accuracy has been measured on synthetic test material only. Check the results on your own recordings.
- Two sounds closer than about 25 ms are usually read as one. Manual modes merge sounds closer than their minimum spacing.
- Very low notes and soft legato notes can be split or merged.
- A full tail can be estimated too short when a sound decays quickly at first and slowly afterwards. Drag the end if you hear a cut.
- A mono output previews the average of channels 1 and 2. A stereo output previews channels 1 and 2 of a multichannel source. Export keeps all channels.
- Preview is resampled when the host and source sample rates differ. Export is not resampled.
- One-shot exports do not preserve source metadata. **Export original** copies the source file unchanged.
- MP3 and OGG are lossy. Exports match the decoded audio, and MP3 files may include encoder padding at the start.
- Very large selections cannot be dragged out. Use Export.
- Capture stops after 30 minutes. Imports are limited to about 300 million samples across all channels.
- There is no sample collection or pad grid.
- No DAW has been tested by the developer's test process. See [TESTING.md](TESTING.md).

## Build and project notes

See [BUILD.md](BUILD.md) for build requirements and commands. Design and testing notes are in [ARCHITECTURE.md](ARCHITECTURE.md), [DSP_DESIGN.md](DSP_DESIGN.md), [UI_DESIGN.md](UI_DESIGN.md), and [TESTING.md](TESTING.md). Release history and dependency notices are in [CHANGELOG.md](CHANGELOG.md), [RELEASE_NOTES.md](RELEASE_NOTES.md), and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

AQOREA is licensed under the [GNU Affero General Public License v3.0](LICENSE). JUCE and bundled components have their own licence terms; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
