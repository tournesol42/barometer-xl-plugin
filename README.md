# Barometer XL — plugin

AU / VST3 version of Barometer XL (Days93), the four-voice tape mangler for monome grid, ported from the single-file browser version.

## Install / update (macOS)
One command in Terminal installs the newest build (AU + VST3) into your user plug-in folders:

    curl -sL https://raw.githubusercontent.com/tournesol42/barometer-xl-plugin/main/install.sh | bash

Then restart Ableton. Every push to `main` builds a new release (Releases → "Build N").

## Layout
- `Source/dsp/` — the sound engine in plain C++ (no JUCE), a line-for-line port of the browser worklet.
- `Source/PluginProcessor.*` — the plugin: engine, host transport, (later) controller and grid.
- `Source/PluginEditor.*`, `Source/ui/` — the HTML interface in a WebView.
- `tests/` — parity tests against the browser engine, and a headless smoke test.

See `PROGRESS.md` for the state of the port.
