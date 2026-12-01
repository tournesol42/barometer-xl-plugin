# Port progress

Plan: about 6–9 sessions. Engine in C++; control logic (TAPE / STOCH / CLOCK, gestures, delay snapshots, grid)
moves into the processor so the plugin runs with its window closed; the HTML interface is reused in a WebView.

## Session 1 — 2026-12-01 ✔
- JUCE 8.0.4 CMake project: AU, VST3, Standalone. GitHub Actions builds universal macOS binaries (ad-hoc signed, auval run).
- `TapeVoice` = the worklet's TapeProcessor, 1:1. Parity test vs the browser engine (same random sequence):
  bit-exact for tape/rec/rates/jumps/quality/stretch/stutter/grains/shards/micro/stutter-envelope/env follower;
  RESONANCE and GHOST within −105 dB (float rounding in cos/atan2).
- `DelayEngine` = DelayProcessor + Otis loop + Otis saturator, 1:1: bit-exact.
- Processor: 4 voices + delay bus, lock-free UI→audio command FIFO, host tempo / position / play state, versioned state.
- Test page in the WebView (play/rec/clear/rate/loop/send per voice, delay engine/time/feedback/speed, host transport, meters).
- Headless smoke test (Linux): record → playback → delay tail OK.

## Next
- Session 2: controller part 1 — voice parameters (PARAMS), tape commands (F R + − ! $ 1 P L M S E), threshold
  recording, envelope, gestures (FREE + QUANT), host clock in 24-PPQN ticks replacing IAC.
- Session 3: STOCHASTIC mode (playground, steps, sequencing).
- Session 4: CLOCK mode (commands, quantize, stretch pitch, J+I combo).
- Session 5: delay controller (divisions, free, snapshots, gestures, Otis scale/speed/MIDI fader, page 2).
- Session 6: grid via serialosc (OSC/UDP), all LED pages.
- Session 7: full HTML interface wired to the processor (state mirror), waveforms/reels.
- Session 8: state save/restore of everything (tapes optional), polish, Ableton testing fixes.

## Open questions for Tommy
- Dry signal: the browser had a MONITOR (live input to output). As an insert effect, should the plugin pass the dry
  input through (with a level), or output only the tapes + delay?
- Save the tape audio inside the Ableton set (large: up to 4 × 64 s stereo), or only the settings?
