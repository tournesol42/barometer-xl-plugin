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

## Session 2 — 2026-12-02 ✔
- `ctl/Controller` = the browser main thread's voice logic, 1:1: params (12, same ranges/curves), tape commands
  F R + − ! $ 1 P L M S E (S/E held), rate keys, PLAY, REC (FREE toggle; QUANT punch in/out on bar lines; first take on
  an empty tape sets the loop to the nearest whole bars), threshold rec (hold REC 2 s), ENV, CLEAR (hold 1 s), DIV,
  random sub-loops (L, DIV-snapped on bar loops), gestures FREE (ms) + QUANT (ticks, whole bars), QUANT action queue.
- Host clock: 24-PPQN ticks from Ableton's position, each at its exact sample (engine runs in ≤128-sample chunks split
  on ticks). Host play/stop = MIDI Start/Stop (QUANT: lanes restart from loop start / stop). Replaces IAC.
- Improvement over the browser: a QUANT first take is exactly N bars at the host tempo (browser measured ≈3.992 s).
- Headless smoke test: 19 checks (FREE/QUANT rec, commands, clear, gestures, threshold) pass.
- Test page v2: 4 lanes with every session-2 control, parameters, keyboard like the browser, QUANT, host display.

## Session 3 — 2026-12-02 ✔
- STOCHASTIC mode in the controller, 1:1: 64 cells × 3 seeded variants (identical to the browser for the same seed,
  checked over 6 seeds), all 19 step types, sequences (FREE in ms, QUANT in ticks on the lane's DIV / whole beats),
  tap / hold (keeps rolling, strength grows) / release fade 3 s / double-tap latch, ARM + PRESSURE per lane,
  50 ms probability loop, settle back to the base rate. New session seed on every plugin load (as in the browser).
- Smoke test: +12 stochastic checks (all pass, 31 total).
- Test page v3: TAPE/STOCHASTIC switch, 8×8 playground (tooltips = the cell's variants), ARM, PRESSURE, current step.

## Session 4 — 2026-12-02 ✔
- CLOCK mode in the controller, 1:1: 13 commands (1 J B S E H I T V O X Z G; holds B S E O Z J I), note values
  1/32…1 BAR + DOT/TRI, per-lane command quantize (lane DIV in CLOCK = OFF…1 BAR), tick timers (J return, V return,
  O roll shrink, Z scan, J+I combo), shuffle, stretch pitch pairs (±12 varispeed, −24 slow stretch, others stretch),
  glide, enter/leave (QUANT forced on, restored after).
- Locked timeline = Ableton's exact position per engine chunk (no latency lead needed). Measured on the tape head:
  0.0 ms off after RESYNC, a J slice and a J+I combo (the browser had ≈ −10 ms).
- Smoke test: +13 CLOCK checks (44 total, all pass). Test page v4: mode cycle TAPE → STOCHASTIC → CLOCK, CLOCK keys,
  note values, Q per lane, pitch pair readout, keyboard.

## Session 5 — 2026-12-02 ✔
- Delay controller in the controller, 1:1: 16 clocked divisions per side landing on the next beat (JUMP/GLIDE), FREE time
  0.5 ms–4 s (crossfades spaced ≥ 45 ms), feedback L/R with LINK keeping the gap, 0↔100 holds, DJ filter, 4 sends
  (≈30 ms smoothing), CLR, 20 snapshots (tap = recall on the beat, hold 0.6 s = store), snapshot gestures (whole bars),
  tempo follow once a bar. Engine switches CLOCK delay ↔ Otis with the mode.
- Otis: scale (12 notes), speed in lit degrees −2…+2 oct (free speed with no notes), FLIP, ×2/÷2, TAPE/LOCK, SLEW.
- MIDI fader: learn from Ableton's MIDI routed to the plugin AND from any MIDI input on the Mac (opened directly,
  like the browser). The mapping is saved in ~/Library/Application Support/Days93/Barometer XL.settings.
- Smoke test: +15 delay checks (61 total, all pass). Test page v5: full delay panel (CLOCK) + Otis row (TAPE/STOCH).
- Grid page 2 (delay divisions + gesture) moves to session 6 with the grid.

## Session 6 — 2026-12-02 ✔
- Grid via serialosc (Homebrew service `sh.brew.serialosc`, started on Tommy's Mac): `GridLink` discovers the grid
  (/serialosc/list + notify, hot-plug), claims it (/sys/port, /sys/host, /sys/prefix /bxl), keys → command queue →
  controller; LEDs as two 8×8 level maps at 60 Hz, only changed quadrants. Rediscovers every 2 s while no grid.
- Controller: gridKey (TAPE / STOCH / CLOCK + delay page 2 via key 15,0; back = 15,7) and all LED pages 1:1 (blink rates,
  167 ms command flash decay, playground levels). Fixed a browser LED bug: MICRO lit the S key instead of M.
- Test: fake serialosc (tests/fake_serialosc.py) → discovery, key press, LED map verified.
- Note: the browser version needs serialosc stopped again (`brew services stop serialosc`).

## Session 7 — 2026-12-02 ✔
- The plugin window is now the browser version's own interface, built by `tools/make_ui.py` from barometer-xl.html:
  engine / overlay / MIDI-clock / input / click / grid-connect removed, the browser's timers blocked, and
  `tools/bridge.js` appended: every action → plugin command (numbers taken from the C++ enum at build time), plugin
  status (30 Hz) → the page's own V / S / PG / S.dly objects, so all drawing code runs unchanged (lanes, reels, dot
  waveforms, keys, CLOCK keys, playground, delay panel). Waveforms: 2048-bin 16-bit overviews, base64, sent on change.
- Page is pure ASCII (non-ASCII escaped per context): hosts' web views can't garble ▾ – … ■.
- To re-port a future browser-UI change: `python3 tools/make_ui.py /path/to/barometer-xl.html`.
- Checked: Chrome with a fake backend (all modes + delay, 9 action types) and the real JUCE standalone in WebKitGTK.

## Session 8 — 2026-12-02 ✔
- CLOCK command quantize (lane Q) defaults to 1/8 (Tommy).
- Full state in the Ableton set (`State.cpp`, version 2, JSON in a ValueTree, ≈3.5 KB): per lane params, loop/home/bar
  lengths, rates, DIV, ENV, gestures (events + play), ARM/PRESSURE, CLOCK note value/DOT/TRI/Q/glide; mode, QUANT,
  MONITOR; delay (divisions, feedback/link, filter, sends, glide, free times, Otis incl. scale, 20 snapshots, gesture);
  playground seed (same cell variants per set). Tapes not saved; lanes reopen stopped. Captured / applied on the audio
  thread (falls back to a direct copy when the host isn't running audio).
- Smoke test: save → load into a new instance compares everything (all pass).

## Session 9 — tapes saved inside the set (2026-12-02)
- Each lane's tape is saved with the Ableton set: only the recorded part (plus the few samples that wrap to the
  end of the buffer), 24-bit FLAC, base64 children "tape" in the state ValueTree. Empty lanes save nothing.
- Encoded/decoded on the message thread, never the audio thread. Filled into the tapes right away, or in
  prepareToPlay if the set is loaded before audio starts. Resampled (Lagrange) if the set was saved at another rate.
- Lanes come back stopped with their tape; PLAY plays it. Waveform and SIEVE features are rebuilt on load.
- Smoke: 69 checks pass (tapes restored within 1.2e-7, load before prepareToPlay at 44.1 kHz, restored lane plays).
- Fix (Tommy: "plays, but waveform not showing"): the editor resends all waveforms every 2 s (a one-off update sent
  before the page listened was lost). Also: a sample-rate change (Live restores, then sets the rate) now carries the
  tapes (resampled) and the control state into the rebuilt engine instead of dropping them.

## Session 10 — MIDI command sequencers (2026-12-02)
- Each lane: SEQ on/off, direction (→ forward, ← backward, ? random), CH 1–16, in the lane strip after DIV/Q.
  Every MIDI note on that channel fires the lane's next command in on-screen order: TAPE commands
  (F R + - ! $ 1 P L M S E) in TAPE and STOCH, the 13 CLOCK commands in CLOCK. Holds (S, E, BEAT RPT, …) follow the
  gate: note off releases. Quantize applies as for a key press (QUANT/DIV, CLOCK Q).
- Delay: the same three controls in the SNAPSHOTS row; steps through stored snapshots only (empty slots skipped).
- MIDI IN (header): the input the sequencers listen to; default the IAC bus, or All inputs. CCs (Otis fader) still
  come from every input.
- Saved with the set (state v3): per-sequencer on/dir/ch/position + the MIDI IN name. Older sets load with SEQ off.
- Smoke: 82 checks (forward/backward/random, wrap, holds, other channel ignored, CLOCK, delay stored-only, save).
- STOCH mode uses the TAPE command list (asked Tommy; default kept unless he says otherwise).

- Fix (2026-12-03, Tommy: "reopens an octave down"): in CLOCK the set saved the lanes' momentary speeds (with HALF/DBL,
  PITCH L/R) and reopening took those as the CLOCK base. Now CLOCK saves the base speed (ck.r0). Sets saved before
  the fix keep the wrong base: TAPE mode → rate key 1 on each lane → back to CLOCK. Smoke: 83 checks.

## Session 11 — LANES on/off, Shift-snap loops (2026-12-04)
- LANES tile (header, after MODE): each lane on/off. A new instance opens with lane 1 only. Off = hidden, not
  processed (after a 100 ms fade-out), keys/grid/MIDI sequencer/playground ignore it, grid rows dark; its tape is kept
  and saved. At least one lane stays on. Sets saved before (state < v4) open with all four lanes on.
- The plugin window fits the content: the page reports its height ("size" event) → editor setSize. Also follows the
  delay panel. Opens at the last fitted height (else estimated from the lanes on).
- CLOCK: Shift+drag on the loop brackets snaps both points to 1/4 steps from the tape start (C_SETLOOP_SNAP; the beat
  = the lane's tape seconds per beat). Snapped loop ≥ 1/4. Other modes: unchanged.
- Smoke: 90 checks. Standalone (WebKit) checked: one lane, window shrinks.

- Fix (2026-12-04 morning, Tommy: "lane 2 lights on the grid but not in the plugin; pressing again does not turn it
  off"): the editor never sent the lanes' on state, so the page kept its default (lane 1 only). The Playwright mock
  sent the field, hiding the bug → new tests/check_status_keys.py (also a CI step): every status field the bridge
  reads must be sent by PluginEditor.cpp.
- Shift+drag in CLOCK is now magnetic (Tommy: "you don't see the points move"): the bracket follows the mouse and
  sticks within 10 px of a 1/4 line; done in the page with the lane's beat (status "beat" = tape seconds per 1/4).
- Lane on/off is only reported after the first audio block (before that the UI state is empty = all off).
- Real-window test on Linux: JUCE_JACK=1 for Linux builds; `jackd -r -d dummy -r 48000 -p 256 &`, then the Standalone
  under xvfb-run, xdotool clicks, `import -window root` screenshots. LANES 2 click → lane shows, window grows;
  click again → back to one lane.

## Session 12 — STOCH triggers, OCT, transient + rec-stop fixes, magnet lines (2026-12-04)
- STOCH + SEQ (QUANT on: on the lane's DIV tick; off: at once): each trigger jumps the playhead to a random 1/8
  (tpt·PPQN/2 from the tape start) inside the loop, fires a random TAPE command and launches a random playground
  cell on that lane only (armed or not). The command (S/E holds) and the cell stay held until the next trigger;
  note off is ignored. A held cell keeps launching on its lane, stronger over time (like holding a pad).
  Cell steps can move the head on at once (ST_JUMP/START/LOOP, micro/hold) — the 1/8 jump still happens first.
- OCT per lane (−2…+2, all modes; pill after CH; click +1, Shift+click −1): every speed ×2^oct at the engine
  boundary (setRates), CLOCK locked position/slices, grain pitches, take-rate. hr stays the pre-OCT speed. In CLOCK
  a change re-locks the heads (ckJump). Saved (state v5).
- First transient: recording onto an empty tape starts at full level (recNow; first-take reset without crossfade);
  punch in/out ramp 1.5 ms (was the 10 ms level smoothing). Loop wraps (all modes) and every jump in CLOCK ("sharp")
  bring the new spot in over 3 ms while the old one fades out over FADE. Kick test: first 0.887 vs next 0.890.
  NOTE: this deliberately departs from the browser worklet → the JS parity scripts no longer match bit-exact.
- CLOCK first take: the stop counts played ticks (takeTicks), so Live's loop brace / jumping back cannot keep it
  recording.
- Shift-drag magnet: catches within 10 px, holds until 16 px; while Shift is down in CLOCK the 1/4 lines are drawn.
- Smoke: 96 checks. Real window (JACK): OCT pill → engine → label round trip.

## Session 13 — switch command keys off per lane (2026-12-09)
- Shift+click a command key (TAPE keys or CLOCK keys) → switched off on the lane under ACTIONS ON; dark grey.
  Fully disabled (Tommy): the key, computer keyboard, grid and MIDI sequencer all skip it (userAction / clockKey
  ignore its key-down). Sequencer forward/backward step over it, random picks only the others; STOCH's random
  command too. TAPE and CLOCK keep separate sets (exTape / exClock bitmasks). Saved (state v6). Smoke: 102 checks.
- Sequencer-fired M switches itself off after 3 s; sequencer-fired L returns to the original loop after 2–4 s
  (random). By hand both stay as before (Action.seq flag; timers in laneTimers()). Switching a key off while it is
  active stops it (M off, S/E released, pending L back home, held CLOCK keys released). TAPE/STOCH 1 (TO START) now
  restores the original loop (home: recorded / last dragged) and jumps to its start. Smoke: 108 checks.

## Session 14 — crossfades checked against softcut, rate slew as Compass (2026-12-13)
- Compared with monome/softcut-lib and Compass (GoneCaving/compass: RATE_SLEW 0-2 s def 0.1, FADE 0-1 def 0.05).
- Rate slew now as softcut rate_slew_time: one-pole, within −60 dB after the slew time (coef 1−e^(−6.9/(t·sr)); was
  τ = t/4, 1.7× slower). CLOCK GLIDE keeps its old feel (its seconds ×1.725).
- Fixed: a jump closer than FADE after the previous one reused the read slot still fading out → clicks 10-25× the
  signal's own steps (tests/dsp_clicks.cpp). Now 4 crossfade slots per head + a 2 ms declick if all are busy → clean
  down to 5 ms spacing. Micro loop on/off 5.6× → 1.4×.
- Fixed: loop wraps (since 12-04 "sharp", and before) piled up: +1.3-1.4 dB at every seam, ≈+4 dB / peaks ×3 for loops
  shorter than FADE. Now the wrap crossfade happens BEFORE the seam (old pass fades over the last F of the loop, new
  pass starts F before the loop start → full level exactly at the loop start; F follows |rate| like softcut), and a
  crossfade is never longer than half the loop. Seam +0.08 dB; kick at the loop start = straight playback
  (tests/dsp_seam.cpp). CLOCK jumps keep the 3 ms fade-in.
- Smoke: 111 checks (clicks, seam, slew added).

## Session 15 — automation, PAN fader, G·REC brackets + overdub (2026-12-13)
- Host parameters (Ableton Configure/automation): 11 per lane, 44 in all — "L1 Level", Rec Level, Overdub, Filter,
  Pan, Quality, Rate Slew, Fade, Env Thr/Atk/Rel (ids l1_level …, version 1), with readable values (Hz, s, dB, L/C/R).
  UI slider → editor → setValueNotifyingHost with a touch gesture (ends 300 ms after the last move) → audio thread
  applies on change; automation the same way. Engine-side modulations (playground) are not overwritten: only changes
  are applied. Loading a set: host parameters are set to its sliders first, then the set's exact values win (lastHost
  synced after the load — host floats would otherwise nudge 0.37 → 0.3700000047).
- PAN: one fader per lane (−1 L … C … +1 R) replaces PAN L / PAN R in the UI; heads at pos ∓ spread (panPos /
  panSpread, saved; old sets: pos = mean, spread = half the difference). C = the old default (−0.5 / +0.5).
- TAPE: G·REC records bracket drags (LOOP_K actions with ls/le, ≤ 50/s, last position always logged) and Shift+drag
  between the brackets moves the whole loop (same length). Events 512 → 4096.
- G·REC overdub: pressed while the gesture loop plays → adds into it (same length; an added event skips its next pass
  once, it was played live). Pressed again → ends the overdub. Stopped → new recording as before.
- State v7. Smoke: 120 checks. UI mock + real window (PAN fader, panel) checked.
- Ableton shows every parameter of a plugin with ≤ 64 (manual: "Plug-Ins in the Device View"); with more, the panel
  starts empty and Configure adds what you touch. Added 21 (total 65): per lane Oct (int −2…+2), Delay Send, Loop Start,
  Loop End, Loop Move (0–1 = % of the recorded tape; shown in seconds; Move keeps the length) + global Delay Feedback.
  OCT / send: the host drives (UI → host only). Brackets / feedback: the UI command sets it exactly and the host
  parameter follows (echo value skipped once on the audio thread). Load: set from the saved set (loop % from the saved
  tape length). Engine-side loop changes (L, 1, G·REC playback) do not move the host parameters. Smoke: 124 checks.
- Fix (Tommy: "after CLR HOLD the Barometer loop does not follow the parameters"): the % base was the recorded tape,
  0 after CLR → ignored. Now the base is the loop area = max(recorded tape, original loop end, loop end), never 0;
  host-driven loop moves keep the original loop (keepHome) so the base does not shrink as they move. (TAPE without
  Live's clock records into the current loop window — the loop length is not set by the take.) Smoke: 126 checks.

## Session 16 — CLOCK loop moves (2026-12-14)
- CLOCK: every loop move — bracket drags, Shift+drag between them (now also in CLOCK), host Loop Start/End/Move,
  G·REC playback — snaps to the lane's Q grid (OFF → 1/16) counted from the tape start, lands on the next Q tick
  (ckLoop / ckLoopApply in clockModeTick) and the heads jump onto the locked timeline in the new loop (ckJump):
  measured 0.000 ms from Live's song position. The original loop is kept (tape↔tempo reference). Replaces the old
  Shift 1/4 magnet in CLOCK (the window snaps visibly to the Q grid; Shift shows its lines).
- G·REC records bracket moves in CLOCK too (one event per grid step, on the clock grid).
- Fix: tpt (tape seconds per tick) divided the CURRENT loop length by the ORIGINAL loop's bar count when the loop
  differed from the original (L, host/CLOCK moves) → wrong timing. Now the original loop's own length.
- Smoke: 131 checks.
- ! (random rates) now weighted per head: 0.75 / 1 / 1.5 / 2 at 21 % each, 0.25 at 10 %, 0.5 at 6 % (Tommy; 2× added). $ unchanged.
  Smoke: 132 checks.

- Fix (2026-12-17, Tommy: "modulating Loop End and Loop Move → the loop becomes tiny"): Move used to set the start
  (keeping the current length) and End an absolute end → End clamped to start+0.05 when Move had pushed the start past
  it. Now the window is computed from all three: Start/End set it, Move shifts it ((Move − 0.5)·2·area; centre = no
  shift, default 0.5, shown as ±s); at the edges it stops, length kept. A bracket drag (uiSetLoop: one path for the
  editor and the tests) sets Start/End to the drag and Move to centre. Smoke: 134 checks.

## After the trial month
- Lanes 1–4 on separate outputs (check Live's routing for audio-effect plugins first).
- Generative sequencer for delay snapshots.
- Grid page for the Otis delay in TAPE/STOCH (needs a key combination).

## Next

## Decisions (Tommy, 2026-12-02)
- MONITOR stays: dry input through, on/off + level (in Build 4+).
- Tapes are NOT saved in the set for now (he records the output to another track).
- Later wish: each lane (1–4) on its own output, so each can be recorded to its own Ableton audio track.
  To check first: whether Live gives an *audio effect* plugin's extra output buses their own routing
  (Live may only do this for instrument plugins; if so, an instrument variant with sidechain input is the route).

## Session 1 testing in Ableton (Build 6)
- Loads as AU, host tempo/position shown, MONITOR works, record + playback confirmed (TAPE −17 dB, OUT −24 dB).
- Install/update: CI publishes a release per build; `install.sh` installs it (Claude runs it via osascript).
