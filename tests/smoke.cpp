// Headless smoke test of the processor + controller (no editor): drives it like the UI and the host would.
#include "../Source/PluginProcessor.h"
#include <cstdio>
struct FakeHead : juce::AudioPlayHead { double ppq = 0, bpm = 120; bool playing = false;
  juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm(bpm); p.setPpqPosition(ppq); p.setIsPlaying(playing); return p; } };
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }
int main() {
  juce::ScopedJuceInitialiser_GUI init;
  bxl::Controller::testSeed = 0xBA20;
  BarometerProcessor p; FakeHead head; p.setPlayHead(&head);
  const double sr = 48000; const int B = 256; p.setPlayConfigDetails(2, 2, sr, B); p.prepareToPlay(sr, B);
  juce::AudioBuffer<float> buf(2, B); juce::MidiBuffer midi; long long t = 0; float lvl = 0.4f;
  auto run = [&](double secs) { float pk = 0; for (int b = 0; b < (int)(secs * sr / B); b++) {
      for (int i = 0; i < B; i++) { const float v = lvl * (float)std::sin(2 * 3.14159265 * 440 * (double)(t + i) / sr); buf.setSample(0, i, v); buf.setSample(1, i, v); }
      t += B; p.processBlock(buf, midi); if (head.playing) head.ppq += B / sr * head.bpm / 60; pk = std::max(pk, buf.getMagnitude(0, B)); } return pk; };
  auto cmd = [&](int v, int type, double a = 0, double b = 0) { p.push({ v, type, a, b }); };
  p.push({ 0, C_MON, 0, 0 });                                        // monitor off: measure tape output only
  run(0.02); { const auto u0 = p.readUi(); check(u0.v[0].on && !u0.v[1].on && !u0.v[2].on && !u0.v[3].on, "new instance: lane 1 on, lanes 2-4 off"); }
  for (int v = 1; v < 4; v++) cmd(v, C_LANE_ON, 1);                  // the tests below use all four lanes
  // ── GRID via serialosc (fake serialosc from tests/fake_serialosc.py, if it is running) ──
  if (std::getenv("BXL_GRID_TEST")) {
    for (int i = 0; i < 70; i++) { juce::MessageManager::getInstance()->runDispatchLoopUntil(40); run(0.04); }   // message loop for OSC + LED timer
    auto u = p.readUi(); check(u.gridOn, "grid: found via serialosc and claimed");
    check(u.v[1].playing, "grid key (0,3) = PLAY on lane 2");
    check(u.leds[48] == 12, "grid LED for lane 2 PLAY = 12");
    std::printf(fails ? "GRID FAIL\n" : "GRID OK\n"); return fails;
  }

  // FREE recording: short REC press starts play + rec, second press stops
  cmd(0, C_SETLOOP, 0, 1); cmd(0, C_REC_DOWN); cmd(0, C_REC_UP); run(1.1);
  auto u = p.readUi(); check(u.v[0].rec && u.v[0].playing, "FREE: REC press → recording + playing");
  cmd(0, C_REC_DOWN); cmd(0, C_REC_UP); lvl = 0; run(0.6); u = p.readUi();
  check(!u.v[0].rec && u.v[0].out > 0.1, "FREE: REC press again → plays the take back");
  // commands
  cmd(0, C_ACTION, 'R'); run(0.05); u = p.readUi(); check(u.v[0].hr[0] == -1 && u.v[0].flash[1] == 1, "command R → reverse, key flash counted");
  cmd(0, C_ACTION, '+'); run(0.05); u = p.readUi(); check(u.v[0].hr[0] == -1.5, "command + → −1.5 (direction kept)");
  cmd(0, C_RATEKEY, 7); run(0.05); u = p.readUi(); check(u.v[0].hr[0] == 0.5 && u.v[0].hr[1] == 0.5, "rate key .5");
  cmd(0, C_ACTION, 'S'); run(0.1); u = p.readUi(); check(u.v[0].stut, "S held → stutter on");
  cmd(0, C_ACTION, 'S', 1); run(0.05); u = p.readUi(); check(!u.v[0].stut, "S released → off");
  cmd(0, C_ACTION, 'L'); run(0.05); u = p.readUi(); check(u.v[0].loopS >= 0 && u.v[0].loopE <= 1.0001 && u.v[0].loopE - u.v[0].loopS >= 0.0499, "L → random sub-loop inside home");
  // CLEAR: hold 1 s
  cmd(0, C_CLR_DOWN); run(0.5); cmd(0, C_CLR_UP); run(0.3); u = p.readUi(); check(u.v[0].tapePk > 0.05, "CLEAR released early → tape kept");
  cmd(0, C_CLR_DOWN); run(1.1); cmd(0, C_CLR_UP); run(0.2); u = p.readUi(); check(u.v[0].tapePk < 1e-4, "CLEAR held 1 s → tape cleared");

  // QUANT: punch in on the next bar, first take → loop = nearest whole bars
  cmd(0, C_QUANT, 1); head.playing = true; head.ppq = 3.5; lvl = 0.4f; run(0.05);
  cmd(1, C_REC_DOWN); cmd(1, C_REC_UP); run(0.1); u = p.readUi(); check(u.v[1].recArm == bxl::ARM_START && !u.v[1].rec, "QUANT: REC → armed for the next bar");
  run(0.3); u = p.readUi(); check(u.v[1].rec && u.v[1].playing, "QUANT: recording started on the bar line");
  run(4.3); cmd(1, C_REC_DOWN); cmd(1, C_REC_UP); run(0.1); u = p.readUi();   // ≈2.2 bars at 120 → nearest = 2 bars (4 s)
  check(!u.v[1].rec && std::abs(u.v[1].loopE - 4.0) < 0.02, "QUANT first take → loop = 2 bars (4.000 s)");
  std::printf("      loop = %.4f s\n", u.v[1].loopE);
  // QUANT gestures: record a command on the DIV grid, it plays back on the same tick each bar
  cmd(2, C_GREC); run(0.6); cmd(2, C_ACTION, 'R'); run(1.6); cmd(2, C_GREC); run(0.05); u = p.readUi();
  check(u.v[2].gQuant && u.v[2].gN == 1 && u.v[2].gLenT == 96 && u.v[2].gPlay, "QUANT gesture: 1 event, 1 bar loop, playing");
  cmd(2, C_ACTION, 'F'); run(0.01); run(2.1); u = p.readUi(); check(u.v[2].hr[0] == -1, "QUANT gesture replays R each bar");
  // host stop: lanes stop (QUANT)
  head.playing = false; run(0.05); u = p.readUi(); check(!u.v[1].playing && !u.v[2].playing, "host stop → QUANT lanes stop");
  cmd(0, C_QUANT, 0);

  // FREE gesture (ms)
  cmd(3, C_GREC); run(0.2); cmd(3, C_ACTION, 'R'); run(0.3); cmd(3, C_GREC); cmd(3, C_ACTION, 'F'); run(0.05); run(0.5); u = p.readUi();
  check(!u.v[3].gQuant && u.v[3].gPlay && u.v[3].hr[0] == -1, "FREE gesture replays R");
  // threshold recording: hold REC 2 s with silence, then a sound crosses ENV THR (−40 dB)
  cmd(3, C_GPLAY); cmd(3, C_CLR_DOWN); run(1.1); cmd(3, C_CLR_UP); lvl = 0;
  cmd(3, C_REC_DOWN); run(2.1); cmd(3, C_REC_UP); run(0.2); u = p.readUi(); check(u.v[3].thrArmed && !u.v[3].rec, "hold REC 2 s → threshold armed");
  lvl = 0.4f; run(0.1); u = p.readUi(); check(u.v[3].rec && u.v[3].playing && !u.v[3].thrArmed, "input crosses the threshold → recording");

  // ── STOCHASTIC ──
  for (int v = 0; v < 4; v++) { cmd(v, C_SETLOOP, 0, 2); cmd(v, C_RATEKEY, 8); }
  cmd(0, C_MODE, 1); cmd(2, C_ARM); run(0.05); u = p.readUi(); check(u.mode == 1 && !u.v[2].armed && u.v[0].armed, "STOCH mode, lane 3 disarmed");
  cmd(0, C_PG, 9, 1); run(0.02); cmd(0, C_PG, 9, 0); run(0.05); u = p.readUi();
  check(u.v[0].seqActive && u.v[1].seqActive && !u.v[2].seqActive && u.v[3].seqActive, "tap cell → a sequence on every armed lane");
  check(u.pgFlash[9] > 0.5, "tapped cell flashes");
  run(16); u = p.readUi(); check(!u.v[0].seqActive && u.v[0].hr[0] == 1 && u.v[0].hr[1] == 1, "FREE sequence ends → back to the base rate");
  // hold: keeps rolling sequences
  int launches = 0; bool was = false; cmd(0, C_PG, 63, 1);
  for (int i = 0; i < 80; i++) { run(0.1); u = p.readUi(); if (u.v[0].seqActive && !was) launches++; was = u.v[0].seqActive; }
  cmd(0, C_PG, 63, 0); run(0.05); u = p.readUi();
  std::printf("      launches while held 8 s: %d\n", launches);
  check(launches >= 3, "holding a cell keeps launching sequences on lane 1");
  check(u.pgLvl[63] > 0.2, "released after a long hold → the cell fades (not off)");
  run(3.2); u = p.readUi(); check(u.pgLvl[63] == 0, "fade over after 3 s");
  // double tap latches
  run(6); cmd(0, C_PG, 0, 1); cmd(0, C_PG, 0, 0); run(0.1); cmd(0, C_PG, 0, 1); cmd(0, C_PG, 0, 0); run(0.05); u = p.readUi();
  check(u.pgLatched[0], "double tap → latched");
  cmd(0, C_PG, 0, 1); cmd(0, C_PG, 0, 0); run(0.1); cmd(0, C_PG, 0, 1); cmd(0, C_PG, 0, 0); run(0.05); u = p.readUi();
  check(!u.pgLatched[0], "double tap again → unlatched");
  run(8);
  // QUANT: a sequence starts on the lane's DIV tick
  cmd(0, C_QUANT, 1); head.playing = true; head.ppq = 100.03; run(0.05);
  cmd(0, C_PG, 5, 1); cmd(0, C_PG, 5, 0); run(0.006); u = p.readUi();
  check(u.v[0].seqActive && u.v[0].seqStep < 0, "QUANT: sequence pending until the next DIV tick");
  run(0.2); u = p.readUi(); check(u.v[0].seqStep >= 0, "QUANT: first step started on the grid");
  head.playing = false; cmd(0, C_MODE, 0); run(0.05); u = p.readUi(); check(!u.v[0].seqActive && u.mode == 0, "back to TAPE → sequences settle");

  // ── CLOCK ──
  // lane 1 gets a fresh 2-bar QUANT take, then CLOCK mode
  cmd(0, C_QUANT, 1); cmd(1, C_CLR_DOWN); run(1.1); cmd(1, C_CLR_UP); cmd(1, C_RATEKEY, 8);
  head.playing = true; head.ppq = 15.8; lvl = 0.4f; run(0.02);
  cmd(1, C_REC_DOWN); cmd(1, C_REC_UP); run(4.3); cmd(1, C_REC_DOWN); cmd(1, C_REC_UP); run(0.3); u = p.readUi();
  check(std::abs(u.v[1].loopE - 4.0) < 1e-6 && !u.v[1].rec, "CLOCK prep: 2-bar take on lane 2");
  cmd(0, C_QUANT, 0); cmd(0, C_MODE, 2); run(0.05); u = p.readUi(); check(u.mode == 2 && u.quant, "CLOCK mode on (QUANT forced on)");
  // locked timeline: tape position = song position (ticks) × tape seconds per tick, mod loop
  auto lockedErr = [&]() { u = p.readUi(); const double want = std::fmod(head.ppq * 24 * (4.0 / 192), 4.0); double d = std::fmod(p.headPos(1, 0) - want + 6, 4.0) - 2;
                           return std::abs(d); };
  cmd(1, C_CK_KEY, '1', 1); run(0.3);
  std::printf("      resync error %.1f ms (exact head position)\n", lockedErr() * 1000);
  check(lockedErr() < 0.002, "1 (RESYNC): tape on the locked timeline");
  // J: queued to the lane quantize grid (default 1/16), a slice, then back in time
  cmd(1, C_CK_KEY, 'J', 1); cmd(1, C_CK_KEY, 'J', 0); run(0.006); u = p.readUi(); check(u.v[1].ckFlash[1] == 1, "J pressed (queued to the lane quantize grid, 1/8 default)");
  run(3.0); std::printf("      after J slice: error %.1f ms\n", lockedErr() * 1000);
  check(lockedErr() < 0.002, "J: slice played, back on the locked timeline");
  // H: half speed, H H: back to 1 and re-aligned
  cmd(1, C_CK_KEY, 'H', 1); run(0.3); u = p.readUi(); check(u.v[1].hr[0] == 0.5 && u.v[1].ckHalf == 1, "H → half speed");
  cmd(1, C_CK_KEY, 'H', 1); run(0.3); cmd(1, C_CK_KEY, 'H', 1); run(0.5); u = p.readUi();
  check(u.v[1].hr[0] == 1 && lockedErr() < 0.002, "H H → back to 1×, re-aligned");
  // I: pitch pair on; I again: off
  cmd(1, C_CK_KEY, 'I', 1); cmd(1, C_CK_KEY, 'I', 0); run(0.3); u = p.readUi(); check(u.v[1].ckPitch, "I → pitch pair on");
  cmd(1, C_CK_KEY, 'I', 1); cmd(1, C_CK_KEY, 'I', 0); run(0.5); u = p.readUi(); check(!u.v[1].ckPitch && u.v[1].hr[0] == 1 && lockedErr() < 0.002, "I again → unison, in time");
  // J + I held: combo keeps jumping; release → back in time
  cmd(1, C_CK_KEY, 'J', 1); run(0.1); cmd(1, C_CK_KEY, 'I', 1); run(0.3); u = p.readUi(); check(u.v[1].ckCombo, "J+I held → combo running");
  run(1.5); cmd(1, C_CK_KEY, 'I', 0); cmd(1, C_CK_KEY, 'J', 0); run(3.0); u = p.readUi();
  check(!u.v[1].ckCombo && u.v[1].hr[0] == 1, "J+I released → combo ends, base rate");
  std::printf("      after J+I: error %.1f ms\n", lockedErr() * 1000);
  check(lockedErr() < 0.002, "J+I: back on the locked timeline");
  // command quantize OFF: G fires at once
  cmd(1, C_DIV, -1); cmd(1, C_DIV, -1); cmd(1, C_DIV, -1); cmd(1, C_DIV, -1); run(0.02); u = p.readUi(); check(u.v[1].ckQi == 6, "lane DIV in CLOCK = command quantize (cycled to 1 BAR)");
  cmd(1, C_DIV, 1); run(0.02); cmd(1, C_CK_KEY, 'G', 1); run(0.006); u = p.readUi(); check(u.v[1].ckQi == 0 && u.v[1].ckGlide == 1, "quantize OFF → G immediately");
  // leave CLOCK: QUANT back to what it was
  cmd(0, C_MODE, 0); run(0.05); u = p.readUi(); check(u.mode == 0 && !u.quant, "leave CLOCK → QUANT restored (off)");
  head.playing = false; run(0.05);

  // ── DELAY bus ──
  head.playing = true; head.ppq = 200.1; run(0.02);
  cmd(0, C_DLY_DIV, 3); run(0.01); u = p.readUi(); check(u.dly.div[0] == 8 && u.dly.pend, "delay division change waits for the next beat");
  run(0.5); u = p.readUi(); check(u.dly.div[0] == 3 && !u.dly.pend, "… and lands on the beat (L = 4/7)");
  cmd(1, C_DLY_FB, 0.7); run(0.01); u = p.readUi(); check(std::abs(u.dly.fb[0] - 0.7) < 1e-9 && std::abs(u.dly.fb[1] - 0.7) < 1e-9, "LINK: R follows L");
  cmd(0, C_DLY_LINK); cmd(1, C_DLY_FB, 0.4); cmd(0, C_DLY_LINK); cmd(0, C_DLY_FB, 0.5); run(0.01); u = p.readUi();
  check(std::abs(u.dly.fb[0] - 0.5) < 1e-9 && std::abs(u.dly.fb[1] - 0.2) < 1e-9, "unlink, move R, relink: the gap is kept (L 50 → R 20)");
  // snapshots: hold 0.6 s stores, tap recalls on the next beat
  cmd(0, C_SNAP_DOWN, 4); run(0.7); cmd(0, C_SNAP_UP, 4); run(0.01); u = p.readUi(); check(u.dly.snaps[4].used && u.dly.cur == 4, "snapshot 5 stored (held 0.6 s)");
  cmd(0, C_DLY_DIV, 15); cmd(1, C_DLY_DIV, 0); cmd(0, C_DLY_FLT, -0.6); run(0.6); u = p.readUi(); check(u.dly.div[0] == 15 && u.dly.cur == -1, "changed after storing");
  cmd(0, C_SNAP_DOWN, 4); cmd(0, C_SNAP_UP, 4); run(0.6); u = p.readUi();
  check(u.dly.div[0] == 3 && u.dly.div[1] == 8 && u.dly.flt == 0 && u.dly.cur == 4, "tap snapshot 5 → recalled (on the beat)");
  // Otis scale + speed
  for (int i = 1; i < 12; i++) if (i != 7) cmd(0, C_OT_NOTE, i);      // R and 5 only
  cmd(0, C_OT_SEMI, 7); run(0.01); u = p.readUi(); check(u.dly.o.sp[0] == 7 && u.dly.o.sp[1] == 7, "Otis: degree 5 → +7 on L and R");
  cmd(0, C_OT_NOTE, 7); run(0.01); u = p.readUi(); check(u.dly.o.sp[0] == 0 || u.dly.o.sp[0] == 12, "5 switched off → speed snaps to the nearest lit note");
  // MIDI learn through the host's MIDI buffer: CC 21 on channel 3
  cmd(0, C_OT_NOTE, 7); cmd(0, C_OT_LEARN); run(0.01);
  { juce::MidiBuffer mb; mb.addEvent(juce::MidiMessage::controllerEvent(3, 21, 127), 0); for (int i = 0; i < B; i++) { buf.setSample(0, i, 0); buf.setSample(1, i, 0); } p.processBlock(buf, mb); }
  u = p.readUi(); check(u.dly.o.hasMap && u.dly.o.mapCc == 21 && u.dly.o.mapCh == 2 && u.dly.o.sp[0] == 24, "MIDI learn: CC 21 ch 3, top of the fader = +2 oct");
  { juce::MidiBuffer mb; mb.addEvent(juce::MidiMessage::controllerEvent(3, 21, 0), 0); p.processBlock(buf, mb); }
  u = p.readUi(); check(u.dly.o.sp[0] == -24, "fader bottom = −2 oct");
  { juce::MidiBuffer mb; mb.addEvent(juce::MidiMessage::controllerEvent(3, 21, 64), 0); p.processBlock(buf, mb); }
  u = p.readUi(); check(u.dly.o.sp[0] == 0, "fader middle = R (1×)");
  // FREE time + snapshot gesture
  cmd(0, C_DLY_FREE, 1); cmd(0, C_DLY_FT, 0.0123); run(0.1); u = p.readUi(); check(u.dly.free && std::abs(u.dly.ft[0] - 0.0123) < 1e-9, "FREE time 12.3 ms");
  cmd(0, C_DLY_FREE, 0); run(0.02);
  cmd(0, C_SNAP_DOWN, 0); run(0.7); cmd(0, C_SNAP_UP, 0); cmd(0, C_DLY_DIV, 13); run(0.6);
  cmd(0, C_DLY_GREC); run(0.6); u = p.readUi(); const int gStart = u.dly.gs.startT;
  cmd(0, C_SNAP_DOWN, 0); cmd(0, C_SNAP_UP, 0); run(2.0); cmd(0, C_DLY_GREC); run(0.05); u = p.readUi();
  check(!u.dly.gs.rec && u.dly.gs.play && u.dly.gs.nev == 1 && u.dly.gs.lenT == 96, "delay gesture: 1 recall, 1 bar, playing");
  cmd(0, C_DLY_DIV, 13); run(0.6); u = p.readUi(); const int d1 = u.dly.div[0];
  run(2.1); u = p.readUi(); check(d1 == 13 && u.dly.div[0] == 3, "delay gesture replays the snapshot recall next bar");
  (void)gStart; head.playing = false; run(0.05);


  // ── SAVE → LOAD round trip (a second plugin instance, as when Ableton reopens the set) ──
  cmd(2, C_PARAM, bxl::PR_FILTER, 0.37); cmd(2, C_PARAM, bxl::PR_PANL, -0.9); cmd(3, C_SETLOOP, 1.5, 3.25); cmd(1, C_DIV, 1);
  cmd(0, C_RATEKEY, 1); cmd(3, C_ENV); cmd(2, C_ARM); cmd(1, C_PRESSURE, 4); cmd(0, C_MON, 1, 0.55);
  cmd(0, C_DLY_DIV, 10); cmd(1, C_DLY_DIV, 2); cmd(0, C_DLY_FLT, 0.5); cmd(2, C_SEND, 0.7); cmd(0, C_OT_NOTE, 3);
  cmd(0, C_MODE, 2); cmd(1, C_CK_NOTE, 5); cmd(1, C_CK_NOTE, 7); cmd(0, C_DIV, 1); run(0.6);
  cmd(0, C_SNAP_DOWN, 9); run(0.7); cmd(0, C_SNAP_UP, 9); run(0.05);
  const auto a = p.readUi(); const auto cellsA = p.cellsJson();
  juce::MemoryBlock mb; p.getStateInformation(mb);
  std::printf("      state: %d bytes\n", (int)mb.getSize());
  BarometerProcessor q; q.setPlayHead(&head); q.setPlayConfigDetails(2, 2, sr, B); q.prepareToPlay(sr, B);
  q.setStateInformation(mb.getData(), (int)mb.getSize());
  { juce::MidiBuffer m2; juce::AudioBuffer<float> b2(2, B); b2.clear(); q.processBlock(b2, m2); q.processBlock(b2, m2); }
  const auto b = q.readUi();
  bool same = true; auto eq = [&](bool ok, const char* what) { if (!ok) { std::printf("      differs: %s\n", what); same = false; } };
  eq(b.mode == 2 && b.mode == a.mode, "mode"); eq(b.quant == a.quant, "quant"); eq(b.monOn == a.monOn, "monitor");
  for (int v = 0; v < 4; v++) {
    for (int k = 0; k < bxl::NUM_PARAMS; k++) eq(std::abs(b.v[v].params[k] - a.v[v].params[k]) < 1e-9, "params");
    eq(std::abs(b.v[v].loopS - a.v[v].loopS) < 1e-9 && std::abs(b.v[v].loopE - a.v[v].loopE) < 1e-9, "loop");
    eq(b.v[v].div == a.v[v].div && b.v[v].envOn == a.v[v].envOn && b.v[v].armed == a.v[v].armed && b.v[v].pressure == a.v[v].pressure, "lane flags");
    eq(b.v[v].hr[0] == a.v[v].hr[0], "rate"); eq(b.v[v].ckNv == a.v[v].ckNv && b.v[v].ckTri == a.v[v].ckTri && b.v[v].ckQi == a.v[v].ckQi, "clock settings");
    eq(b.v[v].gN == a.v[v].gN && b.v[v].gLenT == a.v[v].gLenT, "gestures");
  }
  eq(b.dly.div[0] == a.dly.div[0] && b.dly.div[1] == a.dly.div[1] && std::abs(b.dly.flt - a.dly.flt) < 1e-9, "delay divisions / filter");
  for (int v = 0; v < 4; v++) eq(std::abs(b.dly.sends[v] - a.dly.sends[v]) < 1e-9, "sends");
  for (int i = 0; i < 20; i++) eq(b.dly.snaps[i].used == a.dly.snaps[i].used, "snapshot slots");
  eq(b.dly.snaps[9].used && b.dly.snaps[9].div[0] == 10, "snapshot 10 contents");
  for (int i = 0; i < 12; i++) eq(b.dly.o.notes[i] == a.dly.o.notes[i], "Otis scale");
  eq(b.dly.gs.nev == a.dly.gs.nev, "delay gesture");
  eq(q.cellsJson() == cellsA, "playground cells (seed)");
  check(same, "save → load into a new instance: everything restored");
  check(!b.v[0].playing && !b.v[1].playing, "lanes come back stopped");
  // tapes: saved as 24-bit FLAC, written part only
  int nTapes = 0; double worst = 0; bool lenOk = true;
  for (int v = 0; v < 4; v++) {
    const auto* pa = p.tapeData(v, 0); const auto* qa = q.tapeData(v, 0);
    const auto* pb = p.tapeData(v, 1); const auto* qb = q.tapeData(v, 1);
    float pk = 0; for (float x : *pa) pk = std::max(pk, std::abs(x));
    if (pk < 1e-4) { float qk = 0; for (float x : *qa) qk = std::max(qk, std::abs(x)); if (qk > 0) lenOk = false; continue; }
    nTapes++;
    for (size_t i = 0; i < pa->size(); i++) worst = std::max(worst, (double)std::max(std::abs((*pa)[i] - (*qa)[i]), std::abs((*pb)[i] - (*qb)[i])));
  }
  std::printf("      tapes restored: %d, worst sample error %.2e\n", nTapes, worst);
  check(nTapes >= 2 && worst < 1e-6 && lenOk, "tapes restored sample-exact (24-bit)");
  { juce::MidiBuffer m2; juce::AudioBuffer<float> b2(2, B); for (int i = 0; i < 20; i++) { b2.clear(); q.processBlock(b2, m2); } }
  check(q.readUi().v[1].tapePk > 0.05, "restored lane shows its tape level");
  { q.push({ 0, C_MODE, 0, 0 }); q.push({ 0, C_MON, 0, 0 }); q.push({ 1, C_PLAY_TOGGLE, 0, 0 }); juce::MidiBuffer m2; juce::AudioBuffer<float> b2(2, B); float pk = 0;
    for (int i = 0; i < 100; i++) { b2.clear(); q.processBlock(b2, m2); pk = std::max(pk, b2.getMagnitude(0, B)); }
    check(q.readUi().v[1].playing && pk > 0.05, "restored lane plays its tape"); }
  { BarometerProcessor r; r.setStateInformation(mb.getData(), (int)mb.getSize());          // load before the host starts audio, at 44.1 kHz
    r.setPlayHead(&head); r.setPlayConfigDetails(2, 2, 44100, B); r.prepareToPlay(44100, B);
    juce::MidiBuffer m2; juce::AudioBuffer<float> b2(2, B); for (int i = 0; i < 20; i++) { b2.clear(); r.processBlock(b2, m2); }
    float pk = 0; for (float x : *r.tapeData(1, 0)) pk = std::max(pk, std::abs(x));
    check(pk > 0.05 && r.readUi().v[1].tapePk > 0.05, "tape loaded before prepareToPlay, at another sample rate (resampled)");
  }
  { BarometerProcessor r; r.setPlayHead(&head); r.setPlayConfigDetails(2, 2, 44100, B); r.prepareToPlay(44100, B);   // Live: prepared at a default rate,
    r.setStateInformation(mb.getData(), (int)mb.getSize());                                                          // state restored,
    r.setPlayConfigDetails(2, 2, sr, B); r.prepareToPlay(sr, B);                                                     // then the real rate
    juce::MidiBuffer m2; juce::AudioBuffer<float> b2(2, B); for (int i = 0; i < 20; i++) { b2.clear(); r.processBlock(b2, m2); }
    float pk = 0; for (float x : *r.tapeData(1, 0)) pk = std::max(pk, std::abs(x));
    const auto u2 = r.readUi();
    check(pk > 0.05 && u2.v[1].tapePk > 0.05, "tape survives a sample-rate change right after loading");
    check(std::abs(u2.v[2].params[bxl::PR_FILTER] - 0.37) < 1e-9, "control state survives it too"); }
  { BarometerProcessor e; e.setPlayConfigDetails(2, 2, sr, B); e.prepareToPlay(sr, B); juce::MemoryBlock m0; e.getStateInformation(m0);
    std::printf("      empty set state: %d bytes\n", (int)m0.getSize()); }
  // CLOCK: a set saved while HALF / PITCH L/R are on comes back at the base speed
  { cmd(0, C_MODE, 2); run(0.05); const double base = p.readUi().v[0].hr[0];
    cmd(0, C_CK_KEY, 'H', 1); cmd(0, C_CK_KEY, 'H', 0); run(0.3); cmd(0, C_CK_KEY, 'I', 1); cmd(0, C_CK_KEY, 'I', 0); run(0.3);
    const auto uh = p.readUi(); std::printf("      CLOCK base %.3f, now L %.3f R %.3f\n", base, uh.v[0].hr[0], uh.v[0].hr[1]);
    juce::MemoryBlock m4; p.getStateInformation(m4); BarometerProcessor r; r.setPlayConfigDetails(2, 2, sr, B); r.prepareToPlay(sr, B); r.setStateInformation(m4.getData(), (int)m4.getSize());
    juce::MidiBuffer m2; juce::AudioBuffer<float> b2(2, B); for (int i = 0; i < 5; i++) { b2.clear(); r.processBlock(b2, m2); }
    const auto ur = r.readUi();
    check((uh.v[0].hr[0] != base || uh.v[0].hr[1] != base) && std::abs(ur.v[0].hr[0] - base) < 1e-9 && std::abs(ur.v[0].hr[1] - base) < 1e-9, "CLOCK set reopens at its base speed (not HALF / PITCH L/R)");
    cmd(0, C_MODE, 0); run(0.05); }
  // ── LANES: off = stopped, silent, keys ignored, tape kept ──
  { if (!p.readUi().v[1].playing) cmd(1, C_PLAY_TOGGLE); run(0.3); auto ua = p.readUi(); const double tp = ua.v[1].tapePk; const bool wasPlaying = ua.v[1].playing;
    cmd(1, C_LANE_ON, 0); run(0.3); const auto f0 = p.readUi().v[1].flash[1];
    cmd(1, C_ACTION, 'R'); cmd(1, C_PLAY_TOGGLE); run(0.2); auto ub = p.readUi();
    check(wasPlaying && !ub.v[1].on && !ub.v[1].playing && ub.v[1].out < 1e-4 && ub.v[1].flash[1] == f0, "lane off: stopped, silent, keys ignored");
    cmd(1, C_LANE_ON, 1); run(0.2); cmd(1, C_PLAY_TOGGLE); run(0.3); auto uc = p.readUi();
    check(uc.v[1].on && uc.v[1].playing && uc.v[1].out > 0.05 && std::abs(uc.v[1].tapePk - tp) < 1e-6, "lane on again: tape kept, plays");
    cmd(3, C_LANE_ON, 0); run(0.05);
    juce::MemoryBlock m5; p.getStateInformation(m5); BarometerProcessor r; r.setPlayConfigDetails(2, 2, sr, B); r.prepareToPlay(sr, B); r.setStateInformation(m5.getData(), (int)m5.getSize());
    juce::MidiBuffer m2; juce::AudioBuffer<float> b2(2, B); b2.clear(); r.processBlock(b2, m2); const auto ur = r.readUi();
    check(ur.v[0].on && ur.v[1].on && ur.v[2].on && !ur.v[3].on, "which lanes are on is saved with the set");
    cmd(3, C_LANE_ON, 1); run(0.05); }
  // ── Shift+drag: CLOCK snaps loop points to 1/4 steps; TAPE does not ──
  { const double beat = 60.0 / head.bpm;
    cmd(2, C_SETLOOP, 0, 2); cmd(2, C_SETLOOP_SNAP, 0.13, 1.37); run(0.05); auto ua = p.readUi();
    check(std::abs(ua.v[2].loopS - 0.13) < 1e-9, "TAPE: Shift+drag not snapped");
    cmd(0, C_MODE, 2); run(0.05); cmd(2, C_SETLOOP, 0, 2); cmd(2, C_SETLOOP_SNAP, 0.13 + beat, 1.37 + 2 * beat); run(0.05); auto ub = p.readUi();
    const double g = ub.v[2].qgrid, qs = ub.v[2].loopS / g, qe = ub.v[2].loopE / g;     // the lane's Q grid (1/8 by default)
    std::printf("      CLOCK drag: Q grid %.4f s (beat %.4f), loop %.4f..%.4f s (%.3f..%.3f steps)\n", g, beat, ub.v[2].loopS, ub.v[2].loopE, qs, qe);
    check(std::abs(g - beat / 2) < 1e-9 && std::abs(qs - std::round(qs)) < 1e-6 && std::abs(qe - std::round(qe)) < 1e-6, "CLOCK: bracket drag → both points on the lane's Q grid (1/8)");
    cmd(2, C_SETLOOP_SNAP, 0.5 * beat + 0.01, 0.6 * beat); run(0.05); auto uc = p.readUi();
    check(uc.v[2].loopE - uc.v[2].loopS > g - 1e-6, "CLOCK: a loop is at least one Q step long");
    cmd(0, C_MODE, 0); run(0.05); }
  // ── CLOCK loop moves: Q grid, land on the next Q tick, heads re-locked; host loop params; Q OFF → 1/16 at once; G·REC ──
  { BarometerProcessor k; FakeHead hk; k.setPlayHead(&hk); k.setPlayConfigDetails(2, 2, sr, B); k.prepareToPlay(sr, B);
    juce::AudioBuffer<float> kb(2, B); juce::MidiBuffer km;
    auto krun = [&](double secs) { for (int b = 0; b < (int)std::lround(secs * sr / B); b++) { for (int i = 0; i < B; i++) { const float v = 0.3f * (float)std::sin(i * 0.05); kb.setSample(0, i, v); kb.setSample(1, i, v); }
        k.processBlock(kb, km); if (hk.playing) hk.ppq += B / sr * hk.bpm / 60; } };
    auto kc = [&](int v, int type, double a = 0, double b = 0) { k.push({ v, type, a, b }); };
    kc(0, C_MON, 0); kc(0, C_QUANT, 1); hk.ppq = 0.5; hk.playing = true; krun(0.05);
    kc(0, C_REC_DOWN); kc(0, C_REC_UP); while (hk.ppq < 4 + 16) krun(B / sr); kc(0, C_REC_DOWN); kc(0, C_REC_UP); while (hk.ppq < 24.5) krun(B / sr);   // a 4-bar take
    kc(0, C_MODE, 2); krun(0.2);
    const double beat = 60 / hk.bpm; auto u = k.readUi(); const double g = u.v[0].qgrid;
    std::printf("      CLOCK lane: loop %.3f-%.3f, Q grid %.4f\n", u.v[0].loopS, u.v[0].loopE, g);
    while (std::fmod(hk.ppq, 0.5) < 0.1 || std::fmod(hk.ppq, 0.5) > 0.3) krun(B / sr);   // between two 1/8 ticks
    k.uiSetLoop(0, 1.0 * beat + 0.03, 5.0 * beat - 0.02); krun(B / sr);
    const auto u1 = k.readUi(); const bool waited = std::abs(u1.v[0].loopS - u.v[0].loopS) < 1e-9;
    krun(0.3); const auto u2 = k.readUi();
    check(waited && std::abs(u2.v[0].loopS - beat) < 1e-6 && std::abs(u2.v[0].loopE - 5 * beat) < 1e-6, "CLOCK drag: on the Q grid, lands on the next Q tick");
    const double L2 = u2.v[0].loopE - u2.v[0].loopS, want = u2.v[0].loopS + std::fmod(hk.ppq * beat, L2);   // song position × tape per beat, in the new loop
    const double err = (std::fmod(k.headPos(0, 0) - want + 1.5 * L2, L2) - 0.5 * L2) * 1000;
    std::printf("      after the move: head vs locked timeline %.3f ms\n", err);
    check(std::abs(err) < 0.5, "CLOCK loop move: heads stay locked to Live");
    { for (auto* q : k.getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(q)) if (r->paramID == "l1_loopmove") r->setValueNotifyingHost(r->convertTo0to1(0.37f)); }
    krun(0.3); const auto u3 = k.readUi(); const double st = u3.v[0].loopS / g;
    check(std::abs(st - std::round(st)) < 1e-6 && std::abs((u3.v[0].loopE - u3.v[0].loopS) - 4 * beat) < 1e-6 && u3.v[0].loopS < u2.v[0].loopS, "CLOCK: host Loop Move on the Q grid, length kept");
    for (int i = 0; i < 3; i++) kc(0, C_DIV, -1); krun(0.05); const auto u4 = k.readUi();                                   // Q OFF → 1/16, at once
    k.uiSetLoop(0, 2.0 * beat + 0.05, 3.0 * beat); krun(B / sr); const auto u5 = k.readUi();
    check(std::abs(u4.v[0].qgrid - beat / 4) < 1e-9 && std::abs(u5.v[0].loopS - 2.0 * beat) < 1e-6, "CLOCK Q OFF: 1/16 grid, at once");
    for (int i = 0; i < 3; i++) kc(0, C_DIV, 1); krun(0.05);
    // G·REC in CLOCK records a bracket move and plays it back
    k.uiSetLoop(0, 0, 4 * beat); krun(0.3); kc(0, C_GREC); krun(0.3); k.uiSetLoop(0, 2 * beat, 6 * beat); krun(1.5); kc(0, C_GREC); krun(0.1);
    k.uiSetLoop(0, 0, 4 * beat); krun(0.1);
    bool back = false; for (int i = 0; i < 80; i++) { krun(0.05); const auto ug = k.readUi(); back |= std::abs(ug.v[0].loopS - 2 * beat) < 1e-6 && std::abs(ug.v[0].loopE - 6 * beat) < 1e-6; }
    check(k.readUi().v[0].gPlay && back, "CLOCK: G·REC replays the bracket move");
  }
  // ── CLOCK first take: the first transient survives; the take ends even if Live's playhead jumps back; OCT; STOCH trigger ──
  {
    BarometerProcessor k; FakeHead hk; k.setPlayHead(&hk); k.setPlayConfigDetails(2, 2, sr, B); k.prepareToPlay(sr, B);
    juce::AudioBuffer<float> kb(2, B); juce::MidiBuffer km; bool kick = true;
    auto krun = [&](double secs) { for (int b = 0; b < (int)std::lround(secs * sr / B); b++) {
        for (int i = 0; i < B; i++) {                                 // a 2 ms burst on every beat (the kick)
          const double q = hk.ppq + (double)i / sr * hk.bpm / 60, f = q - std::floor(q);
          const float v = kick && hk.playing && f < 0.002 * hk.bpm / 60 ? 0.9f : 0.f; kb.setSample(0, i, v); kb.setSample(1, i, v); }
        k.processBlock(kb, km); if (hk.playing) hk.ppq += B / sr * hk.bpm / 60; } };
    auto kc = [&](int v, int type, double a = 0, double b = 0) { k.push({ v, type, a, b }); };
    kc(0, C_MON, 0); kc(0, C_MODE, 2); kc(0, C_QUANT, 1); hk.ppq = 0.5; hk.playing = true; krun(0.1);
    kc(0, C_REC_DOWN); kc(0, C_REC_UP); krun(0.1);                    // armed: starts on the next bar (ppq 4)
    while (hk.ppq < 4 + 4 * 1.6) krun(B / sr);                         // 1.6 bars into the take
    kc(0, C_REC_DOWN); kc(0, C_REC_UP); krun(B / sr);                  // stop → scheduled at 2 bars (ppq 12)
    const bool sched = k.readUi().v[0].rec;
    hk.ppq = 4.0;                                                      // Live's loop brace: back to bar 2 before the stop point
    krun(1.0);                                                         // 1 s = half a bar later: 2 bars played
    const auto ua = k.readUi();
    check(sched && !ua.v[0].rec && ua.v[0].loopBars == 2, "CLOCK first take ends after 2 played bars although Live jumped back");
    const auto* tp = k.tapeData(0, 0); float first = 0, second = 0; const int beat = (int)(sr * 60 / hk.bpm);
    for (int i = 0; i < 200; i++) { first = std::max(first, std::abs((*tp)[(size_t)i])); second = std::max(second, std::abs((*tp)[(size_t)(beat + i)])); }
    std::printf("      kick on tape: first %.3f, second %.3f\n", first, second);
    check(second > 0.3f && first > 0.9f * second, "the first kick is recorded as loud as the next ones");
    // OCT: every speed ×2^oct
    kc(0, C_MODE, 0); kc(0, C_QUANT, 0); hk.playing = false; krun(0.05);
    if (!k.readUi().v[0].playing) kc(0, C_PLAY_TOGGLE);
    kc(0, C_ACTION, 'F'); krun(0.3); const double r0 = k.readUi().v[0].rate2[0];
    kc(0, C_OCT, 1); krun(0.3); const double r1 = k.readUi().v[0].rate2[0];
    kc(0, C_OCT, -2); krun(0.3); const double r2 = k.readUi().v[0].rate2[0];
    kc(0, C_ACTION, '-'); krun(0.3); const auto uo = k.readUi();
    std::printf("      OCT: rate 0 → %.3f, +1 → %.3f, -2 → %.3f, then RATE DN → %.3f (hr %.3f)\n", r0, r1, r2, uo.v[0].rate2[0], uo.v[0].hr[0]);
    check(std::abs(r0 - 1) < 0.01 && std::abs(r1 - 2) < 0.01 && std::abs(r2 - 0.25) < 0.01 && uo.v[0].hr[0] < 1 && std::abs(uo.v[0].rate2[0] - uo.v[0].hr[0] * 0.25) < 0.01,
          "OCT scales every speed; commands keep working on top");
    kc(0, C_OCT, 0); krun(0.1);
    // STOCH + SEQ: each trigger = jump + command + a cell on this lane only, held until the next trigger
    kc(1, C_LANE_ON, 1); kc(0, C_MODE, 1); kc(0, C_TRIG, 0, 1); krun(0.1);
    if (!k.readUi().v[1].playing) kc(1, C_PLAY_TOGGLE);
    auto knote = [&](bool on) { k.handleIncomingMidiMessage(nullptr, on ? juce::MidiMessage::noteOn(1, 60, (juce::uint8)100) : juce::MidiMessage::noteOff(1, 60)); };
    const auto f0 = k.readUi().v[0].trig.fired;
    knote(true); krun(B / sr); const auto us = k.readUi();
    knote(false); krun(0.05); const auto us2 = k.readUi();
    check(us.v[0].trig.fired == f0 + 1 && us.v[0].seqActive && !us.v[1].seqActive && us2.v[0].trig.held != 0,
          "STOCH trigger: command + cell on its own lane, note off ignored (held until the next trigger)");
    int onGrid = 0, n = 0; const double e8 = 60 / hk.bpm / 2;
    for (int i = 0; i < 40; i++) { knote(true); kb.clear(); km.clear(); k.processBlock(kb, km); const double ph0 = k.headPos(0, 0); krun(0.04); const auto u = k.readUi(); knote(false); krun(0.16);
      const char c = bxl::COMMAND_KEYS[u.v[0].trig.pos]; if (c == 'P' || c == 'L' || c == '1' || c == 'M') continue;
      n++; const double ph = ph0, g = std::round(ph / e8) * e8; if (std::abs(ph - g) < 0.012) onGrid++; }
    std::printf("      STOCH jumps on the 1/8 grid: %d of %d\n", onGrid, n);
    check(n > 10 && onGrid * 3 > n, "STOCH trigger jumps to a 1/8 (a cell's first step may move it on)");
    kc(0, C_QUANT, 1); hk.playing = true; hk.ppq = 8.03; krun(B / sr);   // QUANT: waits for the DIV tick (1/16)
    const auto fq = k.readUi().v[0].trig.fired; knote(true); k.processBlock(kb, km); const auto uq = k.readUi(); krun(0.2);
    check(uq.v[0].trig.fired == fq && k.readUi().v[0].trig.fired == fq + 1, "STOCH + QUANT: the trigger fires on the next DIV tick");
  }
  // ── Shift+click: a command key switched off on a lane (hand, keyboard, grid, sequencer) ──
  { BarometerProcessor x; FakeHead hx; x.setPlayHead(&hx); x.setPlayConfigDetails(2, 2, sr, B); x.prepareToPlay(sr, B);
    juce::AudioBuffer<float> xb(2, B); juce::MidiBuffer xm;
    auto xr = [&](double secs) { for (int b = 0; b < (int)std::lround(secs * sr / B); b++) { xb.clear(); x.processBlock(xb, xm); } };
    auto xc = [&](int v, int type, double a = 0, double b = 0) { x.push({ v, type, a, b }); };
    auto xn = [&]() { x.handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOn(1, 60, (juce::uint8)100)); xr(0.02); x.handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOff(1, 60)); xr(0.02); };
    xc(0, C_MON, 0); xc(0, C_EX, 0, 1); xr(0.05);                        // TAPE: R off on lane 1
    const auto f1 = x.readUi().v[0].flash[1]; xc(0, C_ACTION, 'R'); xr(0.05);
    check(x.readUi().v[0].exTape == 2 && x.readUi().v[0].flash[1] == f1, "switched-off key does nothing by hand");
    xc(0, C_TRIG, 0, 1); xr(0.02); xn(); const int p1 = x.readUi().v[0].trig.pos; xn(); const int p2 = x.readUi().v[0].trig.pos;
    check(p1 == 0 && p2 == 2, "sequencer forward skips it (F → +)");
    xc(0, C_TRIG, 1, 2); xr(0.02); bool never = true; for (int i = 0; i < 40; i++) { xn(); never &= x.readUi().v[0].trig.pos != 1; }
    check(never, "random never picks it");
    xc(0, C_EX, 1, 0); xc(0, C_MODE, 2); xr(0.05); const auto c0 = x.readUi().v[0].ckFlash[0];
    xc(0, C_CK_KEY, bxl::CLOCK_KEYS[0], 1); xc(0, C_CK_KEY, bxl::CLOCK_KEYS[0], 0); xr(0.05);
    check(x.readUi().v[0].exClock == 1 && x.readUi().v[0].ckFlash[0] == c0, "CLOCK: its own set, key does nothing");
    juce::MemoryBlock m6; x.getStateInformation(m6); BarometerProcessor y; y.setPlayConfigDetails(2, 2, sr, B); y.prepareToPlay(sr, B); y.setStateInformation(m6.getData(), (int)m6.getSize());
    xb.clear(); y.processBlock(xb, xm); check(y.readUi().v[0].exTape == 2 && y.readUi().v[0].exClock == 1, "switched-off keys saved with the set");
    xc(0, C_EX, 0, 1); xr(0.05); check(x.readUi().v[0].exTape == 0, "Shift+click again: back on"); }
  // ── Sequencer-fired M lasts ≤ 3 s, L returns after 2–4 s; by hand they stay; 1 = original loop; switching off stops ──
  { BarometerProcessor x; FakeHead hx; x.setPlayHead(&hx); x.setPlayConfigDetails(2, 2, sr, B); x.prepareToPlay(sr, B);
    juce::AudioBuffer<float> xb(2, B); juce::MidiBuffer xm;
    auto xr = [&](double secs) { for (int b = 0; b < (int)std::lround(secs * sr / B); b++) { for (int i = 0; i < B; i++) { const float v = 0.3f * (float)std::sin(i * 0.05); xb.setSample(0, i, v); xb.setSample(1, i, v); } x.processBlock(xb, xm); } };
    auto xc = [&](int v, int type, double a = 0, double b = 0) { x.push({ v, type, a, b }); };
    auto xn = [&]() { x.handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOn(1, 60, (juce::uint8)100)); xr(0.02); x.handleIncomingMidiMessage(nullptr, juce::MidiMessage::noteOff(1, 60)); xr(0.02); };
    xc(0, C_REC_DOWN); xc(0, C_REC_UP); xr(4.0); xc(0, C_REC_DOWN); xc(0, C_REC_UP); xr(0.1);   // a 4 s tape
    const auto u0 = x.readUi(); const double hs = u0.v[0].loopS, he = u0.v[0].loopE;
    auto only = [&](char k) { for (int i = 0; i < bxl::NUM_COMMANDS; i++) { const bool off = (x.readUi().v[0].exTape >> i) & 1, want = bxl::COMMAND_KEYS[i] != k; if (off != want) xc(0, C_EX, 0, i); } xr(0.02); };
    xc(0, C_TRIG, 0, 1); only('M'); xn(); const bool mOn = x.readUi().v[0].micro; xr(2.5); const bool mStill = x.readUi().v[0].micro; xr(0.7);
    check(mOn && mStill && !x.readUi().v[0].micro, "sequencer M: on, off by itself after 3 s");
    xc(0, C_ACTION, 'M'); xr(4.0); check(x.readUi().v[0].micro, "M by hand stays on"); xc(0, C_ACTION, 'M'); xr(0.05);
    only('L'); xn(); const auto ul = x.readUi(); const bool moved = ul.v[0].loopS != hs || ul.v[0].loopE != he; xr(1.9); const auto ul2 = x.readUi(); xr(2.2); const auto ul3 = x.readUi();
    check(moved && (ul2.v[0].loopS != hs || ul2.v[0].loopE != he) && ul3.v[0].loopS == hs && ul3.v[0].loopE == he, "sequencer L: back to the full loop after 2–4 s");
    xc(0, C_TRIG, 0, 0); xr(0.02); for (int i = 0; i < bxl::NUM_COMMANDS; i++) if ((x.readUi().v[0].exTape >> i) & 1) xc(0, C_EX, 0, i); xr(0.02);
    xc(0, C_ACTION, 'L'); xr(5.0); const auto uh = x.readUi(); check(uh.v[0].loopS != hs || uh.v[0].loopE != he, "L by hand stays");
    xc(0, C_ACTION, '1'); xr(0.05); const auto u1 = x.readUi(); check(u1.v[0].loopS == hs && u1.v[0].loopE == he, "1: back to the original loop");
    xc(0, C_ACTION, 'M'); xr(0.05); xc(0, C_EX, 0, 9); xr(0.05); check(bxl::COMMAND_KEYS[9] == 'M' && !x.readUi().v[0].micro, "switching M off while on stops MICRO"); }
  // ── Crossfades: no clicks from jumps faster than FADE; loop seams flat with the first transient intact; slew as softcut ──
  { using bxl::TapeVoice; const double r = 48000; const int N = 64; const int len = (int)(8 * r);
    auto mk = [&](TapeVoice& t, bool noise) { unsigned q = 1;
      for (int i = 0; i < len; i++) { float v; if (noise) { q = q * 1664525u + 1013904223u; v = ((q >> 9) / 4194304.0f - 1) * 0.3f; } else v = 0.5f * (float)std::sin(2 * M_PI * 220 * i / r);
        t.tape(0)[(size_t)i] = v; t.tape(1)[(size_t)i] = v; }
      t.loaded(len); t.param(TapeVoice::P::panL, 0); t.param(TapeVoice::P::panR, 0); t.param(TapeVoice::P::playing, 1); };
    std::vector<float> zi(N, 0), oL(N), oR(N);
    { TapeVoice t(r, 7); mk(t, false); t.loop(0, 8); t.param(TapeVoice::P::fade, 0.11);
      double prev = 0, w = 0; bool hp = false; double p = 0.37;
      auto go = [&](double secs) { for (int b = 0; b < (int)(secs * r / N); b++) { t.process(zi.data(), zi.data(), oL.data(), oR.data(), N);
        for (int i = 0; i < N; i++) { const double y = oL[(size_t)i]; if (hp) w = std::max(w, std::fabs(y - prev)); prev = y; hp = true; } } };
      go(0.5); const double base = w;
      for (double g : { 0.08, 0.04, 0.02, 0.01, 0.005 }) for (int k = 0; k < 10; k++) { p = std::fmod(p + 1.731, 7.5); t.jump(-1, p, p); go(g); }
      go(0.3); std::printf("      jumps 5-80 ms apart, FADE 110 ms: worst step %.4f (plain play %.4f)\n", w, base);
      check(w < 2 * base, "no clicks from jumps closer than FADE"); }
    { auto seam = [&](bool kick, bool loopOn, double* pk) {
        TapeVoice t(r, 7); mk(t, true);
        if (kick) for (int i = 0; i < 240; i++) { t.tape(0)[(size_t)(96000 + i)] = 0.9f; t.tape(1)[(size_t)(96000 + i)] = 0.9f; }
        t.loaded(len); t.loop(loopOn ? 2.0 : 0.0, loopOn ? 3.0 : 8.0); t.param(TapeVoice::P::fade, 0.11); t.jump(-1, loopOn ? 2.5 : 1.5, loopOn ? 2.5 : 1.5);
        std::vector<float> rec; for (int b = 0; b < (int)(3.0 * r / N); b++) { t.process(zi.data(), zi.data(), oL.data(), oR.data(), N); rec.insert(rec.end(), oL.begin(), oL.end()); }
        auto rms = [&](double a, double b) { double e = 0; int n = 0; for (int i = (int)(a * r); i < (int)(b * r); i++) { e += rec[(size_t)i] * rec[(size_t)i]; n++; } return std::sqrt(e / n); };
        if (pk) { double m = 0; for (int i = (int)(0.5 * r); i < (int)(0.505 * r); i++) m = std::max(m, (double)std::fabs(rec[(size_t)i])); *pk = m; return 0.0; }
        return 20 * std::log10(rms(1.5 - 0.066, 1.5 + 0.066) / rms(1.8, 1.95)); };
      double kl = 0, ks = 0; const double db = seam(false, true, nullptr); seam(true, true, &kl); seam(true, false, &ks);
      std::printf("      loop seam %+.2f dB, kick at the loop start %.3f (straight %.3f)\n", db, kl, ks);
      check(std::fabs(db) < 0.5 && std::fabs(kl - ks) < 0.02, "loop seam: no level bump, first transient as played straight"); }
    { TapeVoice t(r, 7); mk(t, false); t.loop(0, 8); t.param(TapeVoice::P::rateSlew, 0.1);
      t.process(zi.data(), zi.data(), oL.data(), oR.data(), N); t.setRate(-1, 2, 2);
      for (int b = 0; b < (int)(0.1 * r / N); b++) t.process(zi.data(), zi.data(), oL.data(), oR.data(), N);
      const double rr = t.status.rate[0]; std::printf("      slew 0.1 s: speed 1 → 2, after 0.1 s %.4f\n", rr);
      check(std::fabs(2 - rr) < 0.002 && std::fabs(2 - rr) > 0.0002, "rate slew as softcut: within -60 dB after the slew time"); }
  }
  // ── PAN fader, host parameters (automation), G·REC bracket moves + overdub ──
  { BarometerProcessor x; FakeHead hx; x.setPlayHead(&hx); x.setPlayConfigDetails(2, 2, sr, B); x.prepareToPlay(sr, B);
    juce::AudioBuffer<float> xb(2, B); juce::MidiBuffer xm;
    auto xr = [&](double secs) { for (int b = 0; b < (int)std::lround(secs * sr / B); b++) { for (int i = 0; i < B; i++) { const float v = 0.3f * (float)std::sin(i * 0.05); xb.setSample(0, i, v); xb.setSample(1, i, v); } x.processBlock(xb, xm); } };
    auto xc = [&](int v, int type, double a = 0, double b = 0) { x.push({ v, type, a, b }); };
    auto hp = [&](const juce::String& id) -> juce::AudioParameterFloat* { for (auto* q : x.getParameters()) if (auto* f = dynamic_cast<juce::AudioParameterFloat*>(q)) if (f->paramID == id) return f; return nullptr; };
    xc(0, C_MON, 0); xr(0.05);
    check(x.getParameters().size() == 65 && hp("l1_filter") && hp("l4_envrel") && hp("l4_loopmove") && hp("delay_feedback"), "65 host parameters (> 64: Ableton opens an empty panel)");
    auto u = x.readUi(); check(std::abs(u.v[0].params[bxl::PR_PANL] + 0.5) < 1e-9 && std::abs(u.v[0].params[bxl::PR_PANR] - 0.5) < 1e-9 && u.v[0].panPos == 0, "PAN at C = the old default spread");
    xc(0, C_PAN, 0.3); xr(0.05); u = x.readUi();
    check(std::abs(u.v[0].params[bxl::PR_PANL] + 0.2) < 1e-9 && std::abs(u.v[0].params[bxl::PR_PANR] - 0.8) < 1e-9, "PAN moves both heads, spread kept");
    xc(0, C_PAN, 1); xr(0.02); xc(0, C_PAN, 0); xr(0.02); u = x.readUi();
    check(std::abs(u.v[0].params[bxl::PR_PANL] + 0.5) < 1e-9 && std::abs(u.v[0].params[bxl::PR_PANR] - 0.5) < 1e-9, "PAN to the edge and back: spread not lost");
    auto* hf = hp("l2_filter"); hf->setValueNotifyingHost(hf->convertTo0to1(0.4f)); xr(0.02);
    check(std::abs(x.readUi().v[1].params[bxl::PR_FILTER] - 0.4) < 1e-6, "automation moves the lane's filter");
    x.setFromUi(0, 6, 0.7); xr(0.02); x.endUiGestures();
    check(std::abs(hp("l1_rateslew")->get() - 0.7f) < 1e-6 && std::abs(x.readUi().v[0].params[bxl::PR_RATESLEW] - 0.7) < 1e-6, "UI slider → host parameter → lane");
    { juce::MemoryBlock m7; x.getStateInformation(m7); BarometerProcessor y; y.setPlayConfigDetails(2, 2, sr, B); y.setStateInformation(m7.getData(), (int)m7.getSize());
      auto hy = [&](const juce::String& id) -> float { for (auto* q : y.getParameters()) if (auto* f = dynamic_cast<juce::AudioParameterFloat*>(q)) if (f->paramID == id) return f->get(); return -99; };
      y.prepareToPlay(sr, B); xb.clear(); y.processBlock(xb, xm); const auto uy = y.readUi();
      check(std::abs(hy("l2_filter") - 0.4f) < 1e-4 && std::abs(hy("l1_rateslew") - 0.7f) < 1e-4 && std::abs(uy.v[1].params[bxl::PR_FILTER] - 0.4) < 1e-4, "loaded set: host parameters show its sliders"); }
    // G·REC records bracket drags (TAPE), plays them back
    xc(0, C_REC_DOWN); xc(0, C_REC_UP); xr(4.0); xc(0, C_REC_DOWN); xc(0, C_REC_UP); xr(0.1);
    xc(0, C_GREC); xr(0.1); xc(0, C_SETLOOP, 1.0, 2.0); xr(0.4); xc(0, C_SETLOOP, 2.0, 3.0); xr(0.5); xc(0, C_GREC); xr(0.02);   // a 1 s gesture loop
    xc(0, C_SETLOOP, 0.0, 4.0); xr(0.02);                           // not recorded (G·REC off)
    bool saw12 = false, saw23 = false; for (int i = 0; i < 60; i++) { xr(0.04); const auto ug = x.readUi(); saw12 |= ug.v[0].loopS == 1.0 && ug.v[0].loopE == 2.0; saw23 |= ug.v[0].loopS == 2.0 && ug.v[0].loopE == 3.0; }
    check(x.readUi().v[0].gPlay && saw12 && saw23, "G·REC plays back the recorded bracket moves");
    // overdub: G·REC while playing adds to the loop
    const auto fR = x.readUi().v[0].flash[1]; xc(0, C_GREC); xr(0.05); const bool dub = x.readUi().v[0].gDub && x.readUi().v[0].gPlay;
    xc(0, C_ACTION, 'R'); xr(0.1); xc(0, C_GREC); xr(0.02); const auto f1 = x.readUi().v[0].flash[1];
    xr(1.1); const auto f2 = x.readUi().v[0].flash[1];
    std::printf("      overdub: R flashes %u → %u (live) → %u (one loop later)\n", (unsigned)fR, (unsigned)f1, (unsigned)f2);
    check(dub && f1 == fR + 1 && f2 == f1 + 1 && !x.readUi().v[0].gDub && x.readUi().v[0].gPlay, "G·REC overdub: added once live, then plays every loop");
    // extras: loop start / end / move as % of the recorded tape, OCT, delay send, delay feedback
    { auto setH = [&](const juce::String& id, float val) { for (auto* q : x.getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(q)) if (r->paramID == id) r->setValueNotifyingHost(r->convertTo0to1(val)); };
      if (x.readUi().v[0].gPlay) xc(0, C_GPLAY); xr(0.02);   // gestures off while testing
      const double L = x.readUi().v[0].tapeLen;
      setH("l1_loopstart", 0.25f); setH("l1_loopend", 0.75f); xr(0.05); auto ul = x.readUi();
      std::printf("      tape %.3f s: loop start/end 25 %%/75 %% → %.3f-%.3f s\n", L, ul.v[0].loopS, ul.v[0].loopE);
      check(L > 3 && std::abs(ul.v[0].loopS - 0.25 * L) < 1e-3 && std::abs(ul.v[0].loopE - 0.75 * L) < 1e-3, "automation: loop start / end (% of the tape)");
      setH("l1_loopmove", 1.0f); xr(0.05); ul = x.readUi();
      check(std::abs(ul.v[0].loopE - L) < 1e-3 && std::abs((ul.v[0].loopE - ul.v[0].loopS) - 0.5 * L) < 1e-3, "automation: loop move keeps the length");
      { bool ok = true; double minLen = 1e9;                          // End and Move modulated together: the window never collapses
        for (int i = 0; i < 60; i++) { setH("l1_loopend", 0.4f + 0.5f * (float)std::sin(i * 0.37) * 0.5f + 0.25f); setH("l1_loopmove", 0.5f + 0.5f * (float)std::sin(i * 0.23 + 1));
          xr(0.02); const auto um = x.readUi(); const double wl = um.v[0].loopE - um.v[0].loopS; minLen = std::min(minLen, wl);
          ok &= um.v[0].loopS >= -1e-9 && um.v[0].loopE <= um.v[0].tapeLen + 1e-6; }
        std::printf("      End + Move modulated: shortest window %.3f s\n", minLen);
        check(ok && minLen > 0.1 * L, "End + Move together: Move shifts the Start/End window, no collapse");
        setH("l1_loopstart", 0.25f); setH("l1_loopend", 0.5f); setH("l1_loopmove", 0.5f); xr(0.05); const auto uc = x.readUi();
        setH("l1_loopmove", 0.6f); xr(0.05); const auto ud = x.readUi();
        check(std::abs(uc.v[0].loopS - 0.25 * L) < 1e-3 && std::abs(ud.v[0].loopS - (0.25 + 0.2) * L) < 1e-3 && std::abs((ud.v[0].loopE - ud.v[0].loopS) - 0.25 * L) < 1e-3,
              "Move centre = no shift; +10 % → the window +20 % of the area"); }
      x.uiSetLoop(0, 0.1 * L, 0.6 * L); xr(0.05); ul = x.readUi();
      check(std::abs(ul.v[0].loopS - 0.1 * L) < 1e-9 && std::abs(ul.v[0].loopE - 0.6 * L) < 1e-9, "bracket drag in the plugin: exact, the host parameter only follows");
      x.push({ 0, C_CLR_NOW }); setH("l1_loopmove", 0.5f); xr(0.05); const double La = x.readUi().v[0].tapeLen;   // CLR: empty tape, the loop parameters still work
      setH("l1_loopstart", 0.2f); setH("l1_loopend", 0.4f); xr(0.05); ul = x.readUi();
      std::printf("      after CLR: area %.3f s, loop %.3f-%.3f\n", La, ul.v[0].loopS, ul.v[0].loopE);
      check(La > 1 && std::abs(ul.v[0].loopS - 0.2 * La) < 1e-3 && std::abs(ul.v[0].loopE - 0.4 * La) < 1e-3, "after CLR (empty tape) the loop parameters still move the brackets");
      setH("l1_loopend", 0.9f); xr(0.05); ul = x.readUi();
      check(std::abs(ul.v[0].loopE - 0.9 * La) < 1e-3 && std::abs(x.readUi().v[0].tapeLen - La) < 1e-9, "the % base stays put while the parameters move");
      setH("l2_oct", 1); setH("l3_send", 0.6f); setH("delay_feedback", 0.3f); xr(0.05); ul = x.readUi();
      check(ul.v[1].oct == 1 && std::abs(ul.dly.sends[2] - 0.6) < 1e-6 && std::abs(ul.dly.fb[0] - 0.3) < 1e-6, "automation: OCT, delay send, delay feedback"); }
  }
  // ── ! : weighted rates (0.75 / 1 / 1.5 often, 0.25 less, 0.5 rarely) ──
  { static const double R[6] = { 0.25, 0.5, 0.75, 1, 1.5, 2 }; int n[6] = { 0 };
    for (int i = 0; i < 1500; i++) { cmd(0, C_ACTION, '!'); run(2.0 * B / sr); for (int h = 0; h < 2; h++) { const double r = std::abs(p.readUi().v[0].hr[h]); for (int k = 0; k < 6; k++) if (std::abs(r - R[k]) < 1e-9) n[k]++; } }
    const double tot = n[0] + n[1] + n[2] + n[3] + n[4] + n[5];
    std::printf("      ! over %.0f picks: 0.25 %.1f%%  0.5 %.1f%%  0.75 %.1f%%  1 %.1f%%  1.5 %.1f%%  2 %.1f%%\n", tot, 100 * n[0] / tot, 100 * n[1] / tot, 100 * n[2] / tot, 100 * n[3] / tot, 100 * n[4] / tot, 100 * n[5] / tot);
    check(tot > 2900 && std::abs(n[0] / tot - 0.10) < 0.025 && std::abs(n[1] / tot - 0.06) < 0.02 && std::abs(n[2] / tot - 0.21) < 0.03 && std::abs(n[5] / tot - 0.21) < 0.03, "! picks with the set chances"); }
  // ── MIDI command sequencer (notes from the chosen input fire the next command) ──
  { head.playing = false; cmd(0, C_MODE, 0); cmd(0, C_QUANT, 0); run(0.05);
    auto note = [&](int ch, bool on) { p.handleIncomingMidiMessage(nullptr, on ? juce::MidiMessage::noteOn(ch + 1, 60, (juce::uint8)100) : juce::MidiMessage::noteOff(ch + 1, 60)); run(0.02); };
    auto fl = [&](int k) { return p.readUi().v[0].flash[k]; };
    const auto f0 = fl(0), f1 = fl(1);
    note(0, true); note(0, false); check(fl(0) == f0, "SEQ off: notes ignored");
    cmd(0, C_TRIG, 0, 1); cmd(0, C_TRIG, 2, 2); run(0.02);                       // lane 1: on, channel 3
    note(0, true); note(0, false); check(fl(0) == f0, "other channel ignored");
    note(2, true); note(2, false); check(fl(0) == f0 + 1, "SEQ forward: 1st note → F");
    note(2, true); note(2, false); check(fl(1) == f1 + 1 && p.readUi().v[0].trig.pos == 1, "2nd note → R");
    for (int i = 0; i < 8; i++) { note(2, true); note(2, false); }               // → index 9 (M)
    note(2, true); auto u2 = p.readUi(); check(u2.v[0].stut && u2.v[0].trig.pos == 10, "11th note → S, held while the gate is high");
    note(2, false); check(!p.readUi().v[0].stut, "note off → S released");
    note(2, true); note(2, false); note(2, true); note(2, false); check(p.readUi().v[0].trig.pos == 0, "wraps to the first command");
    cmd(0, C_TRIG, 1, 1); run(0.02); note(2, true); note(2, false); check(p.readUi().v[0].trig.pos == 11, "backward: 0 → last");
    note(2, true); note(2, false); check(p.readUi().v[0].trig.pos == 10, "backward steps down");
    cmd(0, C_TRIG, 1, 2); run(0.02); bool inRange = true; for (int i = 0; i < 20; i++) { note(2, true); note(2, false); const int q2 = p.readUi().v[0].trig.pos; inRange &= q2 >= 0 && q2 < 12; }
    check(inRange, "random stays inside the command list");
    cmd(0, C_TRIG, 1, 0); cmd(0, C_MODE, 2); run(0.05);                         // CLOCK: the 13 CLOCK commands
    { const auto c0 = p.readUi().v[0].ckFlash[0]; cmd(0, C_TRIG, 0, 0); cmd(0, C_TRIG, 0, 1); run(0.02);
      const int before = p.readUi().v[0].trig.pos; note(2, true); note(2, false); const auto u3 = p.readUi();
      check(u3.v[0].trig.pos == (before + 1) % 12 && u3.v[0].trig.held == 0, "CLOCK: next command fired, released on note off"); (void)c0; }
    cmd(0, C_MODE, 0); run(0.05);
    // delay: steps through stored snapshots only
    cmd(4, C_TRIG, 0, 1); cmd(4, C_TRIG, 2, 5); run(0.02);
    int stored = 0; for (int i = 0; i < 20; i++) stored += p.readUi().dly.snaps[i].used;
    bool onlyUsed = true; int seen = -1; for (int i = 0; i < 6; i++) { note(5, true); note(5, false); run(0.3); const auto u4 = p.readUi(); onlyUsed &= u4.dly.snaps[u4.dtrig.pos].used; if (i == 0) seen = u4.dtrig.pos; }
    check(stored > 0 && onlyUsed && seen >= 0, "delay SEQ: only stored snapshots are recalled");
    { juce::MemoryBlock m3; p.getStateInformation(m3); BarometerProcessor r; r.setPlayConfigDetails(2, 2, sr, B); r.prepareToPlay(sr, B); r.setStateInformation(m3.getData(), (int)m3.getSize());
      juce::MidiBuffer m2; juce::AudioBuffer<float> b2(2, B); b2.clear(); r.processBlock(b2, m2); const auto ur = r.readUi();
      check(ur.v[0].trig.on && ur.v[0].trig.ch == 2 && ur.dtrig.on && ur.dtrig.ch == 5, "sequencer settings saved with the set"); }
  }
  cmd(0, C_MODE, 0); run(0.05);
  std::printf("cells sample: %s\n", p.cellsJson().substring(0, 160).toRawUTF8());

  std::printf(fails ? "SMOKE FAIL (%d)\n" : "SMOKE OK\n", fails); return fails ? 1 : 0;
}
