# AQOREA 1.1.0

AQOREA is a VST3 effect for finding one-shots in recordings and exporting exact copies of their source audio. This release includes packages for Linux x86_64, Windows x64 and universal macOS, with SHA-256 sums.

## New

- **Auto detection** is the default. It finds quiet hits over loud sounds and closely spaced hits that the earlier modes missed.
- **Full tails** are kept, including where they overlap the next event. Choose **Cut at next** for the earlier behaviour.
- Loading, analysis and export show progress and can be cancelled.
- **Locate file** and **Copy source to folder** help when projects move.

## Fixed

Cut tails, a lost one-shot list when a project moved between operating systems, unreported capture gaps, left-only mono preview, and 8-bit sources exporting as 16-bit.

## Existing projects

One-shots saved by 1.0.0 are unchanged and those projects keep their detection mode and cut tails. A project saved by 1.1.0 should not be reopened in 1.0.0 if it uses Auto or 8-bit export.

## Known limitations

- Accuracy is measured on synthetic material only.
- Full tails contain whatever else plays during them.
- Drag-out support depends on the host. Use Export if a drop is refused.

See [README.md](README.md#limitations) for the full list and [BUILD.md](BUILD.md) to build from source.
