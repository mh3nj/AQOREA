# Third-party components

This is a summary, not legal advice. Read each licence before distributing.

| Component | Use | Licence |
|---|---|---|
| JUCE 8.0.10 | Framework and audio codecs | AGPLv3 or the commercial JUCE 8 licence |
| VST3 SDK 3.7.12 (bundled in JUCE) | Plugin format | Steinberg proprietary VST3 licence or GPLv3 |
| FLAC and Ogg Vorbis (bundled in JUCE) | Decoding | BSD-style, see the JUCE source tree |
| pluginval 1.0.4 | Validation in CI only, not distributed | GPLv3 |
| Inter | Interface font | SIL Open Font License 1.1, see `assets/Inter-LICENSE.txt` |

## What to decide before release

- **Closed source:** you need a commercial JUCE licence, and for this SDK version, Steinberg's proprietary VST3 licence.
- **Open source:** release under AGPLv3.
- Newer VST3 SDK releases (3.8) are published under the MIT licence. Moving to them depends on the JUCE version you use.
- "VST" is a trademark of Steinberg. Follow their usage guidelines if you use the logo.
