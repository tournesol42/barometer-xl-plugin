# Barometer XL — plugin

AU / VST3 version of Barometer XL (Days93), the four-voice tape mangler for monome grid, ported from the single-file browser version.

## Install a build (macOS)
1. On GitHub, open **Actions** → the latest green run → download the **Barometer-XL-macOS-…** artifact.
2. Unzip it, then unzip `Barometer-XL-AU.zip` (and/or the VST3 zip).
3. Move `Barometer XL.component` to `~/Library/Audio/Plug-Ins/Components/` (VST3: `~/Library/Audio/Plug-Ins/VST3/`).
4. The build is ad-hoc signed, not notarised. Remove the download quarantine once, in Terminal:
   `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"Barometer XL.component"`
5. Ableton: Preferences → Plug-Ins → rescan. It appears under Days93 as an audio effect.

## Layout
- `Source/dsp/` — the sound engine in plain C++ (no JUCE), a line-for-line port of the browser worklet.
- `Source/PluginProcessor.*` — the plugin: engine, host transport, (later) controller and grid.
- `Source/PluginEditor.*`, `Source/ui/` — the HTML interface in a WebView.
- `tests/` — parity tests against the browser engine, and a headless smoke test.

See `PROGRESS.md` for the state of the port.
