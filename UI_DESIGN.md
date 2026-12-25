# Interface

## Layout

The window has a header, a toolbar, the waveform, the one-shot list with a preview panel, and a status line. **Advanced** adds one column on the right with three pages: Detection, One-shot and Info. Simple is the default. The window resizes from 940 x 620.

The toolbar holds the tail policy and the detection modes. Simple shows Auto alone; a project that uses a manual mode shows all four so it can be seen and changed. Extract and Export turn into Cancel while they work, and a thin bar above the waveform shows progress. When the source is missing, **Locate file** sits on the waveform.

![Advanced workspace](docs/images/advanced.webp)

## Colour

Six themes come from the logo families. Coral Plum is the default.

| Theme | Background | Accent |
|---|---|---|
| Coral Plum | `#25232B` | `#D95743` |
| Analog Amber | `#292630` | `#C8922F` |
| Deep Teal | `#202B2C` | `#4FA39F` |
| Night Violet | `#292637` | `#988ED0` |
| Moss | `#2A2F25` | `#99AF5D` |
| Warm Ivory | `#F3EEE6` | `#B5412E` |

Accents for Teal, Violet, Amber and Moss are lighter than the logo colours so they stay readable on dark surfaces. The light theme uses a darker coral.

Coral is used for the Extract button, the selection, active switches and errors. Waveforms and surfaces stay neutral. Dark themes use a warm off-white for text to reduce glare.

The tests check WCAG contrast for every theme: text on background at least 7:1, secondary text and button labels at least 4.5:1, accent on surface at least 3:1. Whether a theme is comfortable over a long session is something only use will show.

![Warm Ivory](docs/images/theme-warm-ivory.webp)

## Type and logo

Inter Regular and SemiBold are embedded. The mark and wordmark are drawn from the supplied SVG files and recoloured per theme.

## Waveform

Thin bars under the time ruler show the length of each one-shot on two rows, so overlapping tails can be seen. Drawing uses a min/max pyramid and is cached, so the playhead moves without redrawing it. At close zoom it draws individual samples. Up to eight channels are shown.

Uncertain regions use a dashed marker and a question mark, so the warning does not depend on colour.

## Accessibility

Controls have tooltips and the main actions have keyboard shortcuts. Screen reader support relies on JUCE defaults and has not been tested. Most buttons do not take keyboard focus, so tab navigation is limited.
