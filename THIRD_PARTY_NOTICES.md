# Third-party components

This is a summary, not legal advice. Read each licence before distributing.

| Component | Use | Licence |
|---|---|---|
| JUCE 8.0.10 | Framework and audio codecs | AGPLv3 or the commercial JUCE 8 licence |
| VST3 SDK 3.7.12 (bundled in JUCE) | Plugin format | Steinberg proprietary VST3 licence or GPLv3 |
| FLAC and Ogg Vorbis (bundled in JUCE) | Decoding | BSD-style, see the JUCE source tree |
| pluginval 1.0.4 | Validation in CI only, not distributed | GPLv3 |
| Inter | Interface font | SIL Open Font License 1.1, see `assets/Inter-LICENSE.txt` |

## Distribution basis

- AQOREA is distributed under AGPLv3. These builds use JUCE under its AGPLv3 option and the bundled VST3 SDK under its GPLv3 option.
- This project does not claim the commercial JUCE or proprietary Steinberg VST3 licences for these builds.
- The JUCE version and pinned source revision are recorded in `CMakeLists.txt`. Newer VST3 SDK releases (3.8) use the MIT licence, but this project has not moved to them.
- "VST" is a trademark of Steinberg. Follow their usage guidelines if you use the logo.

This is a summary of the project's intended licensing basis, not legal advice. Review the upstream licence texts and distribution requirements before redistributing AQOREA or its dependencies.
