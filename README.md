# AQOREA

AQOREA is a VST3 audio effect that finds the individual sounds in a recording and saves each one as a one-shot. A one-shot is a straight copy of a range of the source samples. Nothing is resynthesised, pitched, normalised or faded.

![Simple workspace](docs/images/simple.png)

## Status

Version v1.0.0. It passes its own tests, pluginval at strictness level 10 and Steinberg's VST3 validator on Linux x86_64.

A Windows x64 VST3 build is produced from source. It has not been tried in a DAW yet. See [TESTING.md](TESTING.md).

## Install

Copy the whole `AQOREA.vst3` folder to your VST3 folder, then rescan plugins.

| System | Folder |
|---|---|
| Linux | `~/.vst3/` |
| Windows (after you build it) | `C:\Program Files\Common Files\VST3\` |

The supplied Linux binary needs glibc 2.38 or newer (Ubuntu 24.04 or similar). For older systems, build from source.

## Use

1. Put AQOREA on an audio track.
2. Drop a file on the window, or press **Capture**, play your audio and press **Stop capture**.
3. Choose **Transient**, **Musical** or **Texture**, then press **Extract**.
4. Click a one-shot to hear it.
5. Press **Export**, or drag from **Drag WAV out**.

| Mode | Use it for |
|---|---|
| Transient | Drums, percussion, plucks, short effects |
| Musical | Piano, guitar, bass, synth notes |
| Texture | Pads, vocals, ambience. Check the regions by hand. |

A dashed marker with a question mark means the detection is uncertain. Drag the edges to correct a region, drag across empty space to add one, and double-click empty space to add a marker. Re-running Extract keeps every region you edited, renamed or mapped to MIDI.

**Verify copy** writes the selected region using your export settings, reads it back and compares it with the source.

## Shortcuts

| Key | Action |
|---|---|
| Space | Play or stop |
| Arrow keys | Previous or next one-shot |
| Ctrl/Cmd+Z, Ctrl/Cmd+Shift+Z | Undo, redo |
| Ctrl/Cmd+A, Ctrl/Cmd+D | Select all, duplicate |
| Delete | Remove selection |
| M | Add a marker at the mouse position |
| R | Rename |
| E | Export menu |
| F, + and - | Fit, zoom |

Some hosts keep keys for themselves. Click inside the plugin first.

## MIDI

In the **Advanced** workspace, set a MIDI note per one-shot or use **Map selection to pads**, which starts at C1 (note 36). Several one-shots on one note with different velocity ranges act as velocity layers. The note only triggers the sample and never changes its pitch. Whether a host sends MIDI to an audio effect depends on the host.

## Files AQOREA writes

| What | Where |
|---|---|
| Captured audio | `AQOREA/Captures` in the user application data folder |
| Dragged one-shots | `AQOREA/Dragged`, same place |
| Exports | The folder you choose |

The application data folder is `%APPDATA%` on Windows and `~/.config` on Linux. AQOREA never deletes these files, because a project or DAW may still refer to them. Clean them out yourself when you no longer need them.

## Limitations

- Sounds that overlap in the source stay overlapped. AQOREA cuts in time and does not separate sources.
- A quiet hit on top of a loud sustained sound can be missed. Two hits closer than about 40 ms are usually reported as one.
- Preview plays only as many channels as the plugin output has. Export keeps all channels.
- When the file and host sample rates differ, preview is resampled so the pitch stays correct. Export is never resampled.
- One-shot files do not carry over metadata from the source. "Export original" copies the source file unchanged.
- MP3 files usually decode with a few tens of milliseconds of encoder padding at the start.
- Capture stops at 30 minutes. Imports are limited to about 300 million samples across all channels.
- There are no sample collections, no pad grid and no button to cancel a running analysis.

## Documentation

[BUILD.md](BUILD.md), [ARCHITECTURE.md](ARCHITECTURE.md), [DSP_DESIGN.md](DSP_DESIGN.md), [UI_DESIGN.md](UI_DESIGN.md), [TESTING.md](TESTING.md), [CHANGELOG.md](CHANGELOG.md), [RELEASE_NOTES.md](RELEASE_NOTES.md), [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)

## License

AQOREA is released under the [MIT License](LICENSE).

## Before you sell it

JUCE is available under AGPLv3 or a commercial JUCE licence. A closed-source release needs the commercial licence, so check which tier fits your revenue on juce.com. Details are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
