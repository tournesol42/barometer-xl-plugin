// Barometer XL — controller (see Controller.h). Function names and logic follow the browser main thread.
#include "Controller.h"
#include <chrono>

namespace bxl {

const double RATES[NUM_RATES] = { -2, -1, -0.5, -0.25, -0.125, 0.125, 0.25, 0.5, 1, 2 };
const double BRATES[5] = { 0.25, 0.5, 0.75, 1, 1.5 };   // Barometer's rate set: used by !, + and −
const Div DIVS[6] = { { "1/32", 3 }, { "1/16", 6 }, { "1/8", 12 }, { "1/4", 24 }, { "1/2", 48 }, { "1 BAR", 96 } };
const char COMMAND_KEYS[NUM_COMMANDS] = { 'F', 'R', '+', '-', '!', '$', '1', 'P', 'L', 'M', 'S', 'E' };
const ParamDef PARAMS[NUM_PARAMS] = {
    { "volume", 0, 1, 0.8 }, { "recLevel", 0, 1, 1 }, { "pre", 0, 1, 1 }, { "filter", 0, 1, 1 },
    { "panL", -1, 1, -0.5 }, { "panR", -1, 1, 0.5 }, { "quality", 0, 1, 0 }, { "rateSlew", 0, 2, 0.1 },
    { "fade", 0, 1, 0.05 }, { "envThr", -60, 0, -40 }, { "envAtk", 0, 1, 0.303 }, { "envRel", 0, 1, 0.667 } };

static double filterHz(double v) { return 20 * std::pow(1000.0, v); }      // 20 Hz – 20 kHz
static double envAtkSec(double v) { return 0.001 * std::pow(2000.0, v); }  // 1 ms – 2 s
static double envRelSec(double v) { return 0.01 * std::pow(1000.0, v); }   // 10 ms – 10 s
static double dbToLin(double v) { return std::pow(10.0, v / 20); }

Controller::Controller(double s, uint64_t seed) : sr(s) {
    if (!seed) seed = testSeed;
    if (!seed) seed = (uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count() * 0x9E3779B97F4A7C15ull;
    rng = Rng(seed);
    for (int v = 0; v < NV; v++) { vc[v].v = v; vc[v].on = v == 0; for (int p = 0; p < NUM_PARAMS; p++) vc[v].params[p] = PARAMS[p].def;   // a new instance: lane 1 only
        for (auto& f : vc[v].flashAt) f = -1e9; for (auto& f : vc[v].ckFlashAt) f = -1e9; }
    pgSeed = std::floor(rnd() * 1e6);
    buildCells();
}
void Controller::attach(TapeVoice* const* vs, DelayEngine* d) {
    for (int v = 0; v < NV; v++) voices[v] = vs[v];
    delay = d;
    dlySendAll();
    for (auto& vo : vc) { for (int p = 0; p < NUM_PARAMS; p++) sendParam(vo, p); sendLoop(vo); eng(vo).param(TapeVoice::P::playing, vo.playing); }
}

// ───────── engine messaging ─────────
void Controller::sendParam(VoiceCtl& vo, int id) {
    using P = TapeVoice::P; const double v = vo.params[id]; auto& e = eng(vo);
    switch (id) {
        case PR_VOLUME: e.param(P::volume, v); break;
        case PR_RECLEVEL: e.param(P::recLevel, v); break;
        case PR_PRE: e.param(P::pre, v); break;
        case PR_FILTER: e.param(P::filter, filterHz(v)); break;
        case PR_PANL: e.param(P::panL, v); break;
        case PR_PANR: e.param(P::panR, v); break;
        case PR_QUALITY: e.param(P::quality, v); break;
        case PR_RATESLEW: e.param(P::rateSlew, v); break;
        case PR_FADE: e.param(P::fade, v); break;
        case PR_ENVTHR: e.param(P::envThr, dbToLin(v)); break;
        case PR_ENVATK: e.param(P::envAtk, envAtkSec(v)); break;
        case PR_ENVREL: e.param(P::envRel, envRelSec(v)); break;
        default: break;
    }
}
void Controller::sendLoop(VoiceCtl& vo) { eng(vo).loop(vo.loopS, vo.loopE); }
void Controller::setParam(int v, int id, double val) {
    if (v < 0 || v >= NV || id < 0 || id >= NUM_PARAMS) return;
    vc[v].params[id] = std::max(PARAMS[id].min, std::min(PARAMS[id].max, val)); sendParam(vc[v], id);
}
// keepHome = true for random sub-loops (L); otherwise the new loop becomes the voice's home loop
// Shift+drag in CLOCK: both loop points on 1/4 steps from the tape start (a bar line: CLOCK records from the bar)
void Controller::setLoopSnap(int v, double s, double e) {
    if (mode != MODE_CLOCK) { setLoop(v, s, e); return; }
    const double beat = tpt(vc[v]) * PPQN;
    s = std::round(s / beat) * beat; e = std::round(e / beat) * beat;
    while (s + beat > MAX_LOOP + 1e-9 && s > 0) s -= beat;
    if (e < s + beat) e = s + beat;
    while (e > MAX_LOOP + 1e-9) e -= beat;
    setLoop(v, s, e);
}
void Controller::setLoop(int v, double s, double e, bool keepHome) {
    VoiceCtl& vo = vc[v]; const double minLen = 0.05;
    s = std::max(0.0, std::min(s, MAX_LOOP - minLen));
    e = std::max(s + minLen, std::min(e, MAX_LOOP));
    vo.loopS = s; vo.loopE = e; vo.loopBars = 0;
    if (!keepHome) { vo.home[0] = s; vo.home[1] = e; vo.homeBars = 0; }
    sendLoop(vo);
}
// L: random loop inside the home loop. On a bar-length home loop it snaps to the voice's DIV steps.
void Controller::randomLoop(VoiceCtl& vo) {
    const double hs = vo.home[0], he = vo.home[1], len = he - hs;
    if (vo.homeBars) {
        const int steps = std::max(1, (int)std::round((double)vo.homeBars * BAR / DIVS[vo.div].t));
        const double stepLen = len / steps;
        const int i = rndi(steps), k = 1 + rndi(steps - i);
        setLoop(vo.v, hs + i * stepLen, hs + (i + k) * stepLen, true);
    } else {
        const double minLen = std::min(len, std::max(0.05, len * 0.05));
        const double s = hs + rnd() * (len - minLen);
        setLoop(vo.v, s, s + minLen + rnd() * (he - s - minLen), true);
    }
}
void Controller::setRates(VoiceCtl& vo, double l, double r) { vo.hr[0] = l; vo.hr[1] = r; const double m = octMul(vo); eng(vo).setRate(-1, l * m, r * m); }   // hr: before OCT
void Controller::setOct(int v, int oct) {
    VoiceCtl& vo = vc[v]; oct = std::max(-2, std::min(2, oct)); if (vo.oct == oct) return;
    vo.oct = oct; setRates(vo, vo.hr[0], vo.hr[1]);
    if (mode == MODE_CLOCK && clockOn()) ckJump(vo);         // CLOCK: back on the locked timeline at the new speed
}
void Controller::setPlaying(VoiceCtl& vo, bool on) { vo.playing = on; eng(vo).param(TapeVoice::P::playing, on); }

// ───────── actions ─────────
// User actions are quantized in QUANT mode; gesture playback calls doAction directly (already on the grid).
bool Controller::excluded(const VoiceCtl& vo, char k, bool clock) const {
    const char* keys = clock ? CLOCK_KEYS : COMMAND_KEYS; const int n = clock ? NUM_CK : NUM_COMMANDS; const uint32_t m = clock ? vo.exClock : vo.exTape;
    for (int i = 0; i < n; i++) if (keys[i] == k) return (m >> i) & 1;
    return false;
}
void Controller::toggleEx(int v, bool clock, int idx) {
    VoiceCtl& vo = vc[std::max(0, std::min(3, v))]; if (idx < 0 || idx >= (clock ? NUM_CK : NUM_COMMANDS)) return;
    (clock ? vo.exClock : vo.exTape) ^= 1u << idx;
    if (!(((clock ? vo.exClock : vo.exTape) >> idx) & 1)) return;   // switched back on: nothing to stop
    const char k = clock ? CLOCK_KEYS[idx] : COMMAND_KEYS[idx];
    if (vo.trig.held == k) { if (vo.trig.heldClock) clockKey(vo.v, k, false); else { Action a; a.k = k; a.up = true; doAction(vo, a); } vo.trig.held = 0; }
    if (clock) { if (vo.ck.held[(int)k]) clockKey(vo.v, k, false); return; }
    if (k == 'M' && vo.micro) { Action a; a.k = 'M'; doAction(vo, a); }                 // switched off while on: stop it now
    if ((k == 'S' && vo.stut) || (k == 'E' && vo.stutE)) { Action a; a.k = k; a.up = true; doAction(vo, a); }
    if (k == 'L' && vo.loopBackAt >= 0) homeLoop(vo);
}
void Controller::userAction(int v, Action a) {
    VoiceCtl& vo = vc[v]; if (!vo.on) return;
    if (!a.up && excluded(vo, a.k, false)) return;               // switched off on this lane (Shift+click)
    if (clockAlive()) { if (vo.nq < (int)vo.queue.size()) vo.queue[(size_t)vo.nq++] = a; return; }   // fired on the next DIV tick
    gestLog(vo, a);
    doAction(vo, a);
}
void Controller::doAction(VoiceCtl& vo, const Action& a) {
    if (!a.k) { rateKey(vo, a.r); return; }
    if (a.k == LOOP_K) { if (mode == MODE_CLOCK) ckLoop(vo, a.ls, a.le); else setLoop(vo.v, a.ls, a.le); return; }   // a recorded bracket move
    runCommand(vo, a.k, a.up);
    if (a.up) return;
    if (a.k == 'M') vo.microOffAt = a.seq && vo.micro ? nowMs + 3000 : -1;              // sequencer: MICRO lasts at most 3 s
    if (a.k == 'L') vo.loopBackAt = a.seq ? nowMs + 2000 + rnd() * 2000 : -1;           // sequencer: back to the full loop after 2–4 s
}
void Controller::setPan(int v, double pos) {
    if (v < 0 || v >= NV) return; VoiceCtl& vo = vc[v];
    vo.panPos = std::max(-1.0, std::min(1.0, pos));
    vo.params[PR_PANL] = std::max(-1.0, std::min(1.0, vo.panPos - vo.panSpread)); sendParam(vo, PR_PANL);
    vo.params[PR_PANR] = std::max(-1.0, std::min(1.0, vo.panPos + vo.panSpread)); sendParam(vo, PR_PANR);
}
void Controller::userSetLoop(int v, double s, double e) {
    VoiceCtl& vo = vc[v];
    if (mode == MODE_CLOCK) { ckLoop(vo, s, e); if (vo.ckLP) { s = vo.ckLS; e = vo.ckLE; } }   // on the Q grid, lands on the next Q tick
    else setLoop(v, s, e);
    if (!vo.gs.rec || mode == MODE_STOCH) return;
    if (mode == MODE_CLOCK) { Action a; a.k = LOOP_K; a.ls = vo.ckLP ? vo.ckLS : vo.loopS; a.le = vo.ckLP ? vo.ckLE : vo.loopE;   // CLOCK: one event per grid step
        if (a.ls != vo.pendLS || a.le != vo.pendLE) { vo.pendLS = a.ls; vo.pendLE = a.le; gestLog(vo, a); } return; }
    vo.pendLS = vo.loopS; vo.pendLE = vo.loopE;
    if (nowMs - vo.lastLoopLog >= 20) { Action a; a.k = LOOP_K; a.ls = vo.loopS; a.le = vo.loopE; gestLog(vo, a); vo.lastLoopLog = nowMs; vo.loopPend = false; }
    else vo.loopPend = true;                                  // logged when 20 ms have passed (the last position is never lost)
}
void Controller::homeLoop(VoiceCtl& vo) { setLoop(vo.v, vo.home[0], vo.home[1], true); vo.loopBars = vo.homeBars; vo.loopBackAt = -1; }
void Controller::laneTimers() {
    for (auto& vo : vc) {
        if (vo.microOffAt >= 0 && nowMs >= vo.microOffAt) { vo.microOffAt = -1; if (vo.micro) { Action a; a.k = 'M'; doAction(vo, a); } }
        if (vo.loopBackAt >= 0 && nowMs >= vo.loopBackAt) homeLoop(vo);
        if (vo.loopPend && nowMs - vo.lastLoopLog >= 20) { vo.loopPend = false; vo.lastLoopLog = nowMs;
            if (vo.gs.rec) { Action a; a.k = LOOP_K; a.ls = vo.pendLS; a.le = vo.pendLE; gestLog(vo, a); } }
    }
}

void Controller::runCommand(VoiceCtl& vo, char k, bool up) {
    if (up) {
        if (k == 'S' && vo.stut) { vo.stut = false; vo.stutE = false; StutCmd m; m.on = false; eng(vo).stut(m); }   // S released
        if (k == 'E' && vo.stutE) { vo.stutE = false; eng(vo).stutEnv(true); }                                    // E released
        return;
    }
    for (int i = 0; i < NUM_COMMANDS; i++) if (COMMAND_KEYS[i] == k) { vo.flash[i]++; vo.flashAt[i] = nowMs; }
    const double ls = vo.loopS, le = vo.loopE;
    switch (k) {
        case 'F': vo.bpos = 3; setRates(vo, 1, 1); break;
        case 'R': vo.bpos = 3; setRates(vo, -1, -1); break;
        case '+': case '-': {
            vo.bpos = std::max(0, std::min(4, vo.bpos + (k == '+' ? 1 : -1)));
            const double sg = vo.hr[0] < 0 ? -1 : 1;
            setRates(vo, sg * BRATES[vo.bpos], sg * BRATES[vo.bpos]);
            break; }
        case '!': {                                          // each head: 0.75 / 1 / 1.5 / 2 often (21 % each), 0.25 less (10 %), 0.5 rarely (6 %)
            auto pick = [this]() { static const double R[6] = { 0.25, 0.5, 0.75, 1, 1.5, 2 }, W[6] = { 0.10, 0.06, 0.21, 0.21, 0.21, 0.21 };
                                   double r = rnd(); for (int i = 0; i < 5; i++) { if (r < W[i]) return R[i]; r -= W[i]; } return R[5]; };
            const double a = pick(); setRates(vo, a, pick()); break; }
        case '1': homeLoop(vo); eng(vo).jump(-1, vo.loopS, vo.loopS); break;   // TO START: the original loop again, from its start
        case 'P': { const double a = ls + rnd() * (le - ls); eng(vo).jump(-1, a, ls + rnd() * (le - ls)); break; }
        case 'L': randomLoop(vo); break;
        case '$': { const int i = rndi(5); vo.bpos = i; setRates(vo, BRATES[i], BRATES[i]); break; }
        case 'E':
            if (vo.stut) { const bool upd = rnd() < 0.5; const double ratio = upd ? 3 + rnd() * 5 : 0.15 + rnd() * 0.2;
                eng(vo).stutEnv(false, upd ? 1 : -1, ratio, 1 + rnd() * 2); vo.stutE = true; }
            break;
        case 'S': {
            StutCmd m; m.on = true; m.size = 0.01 + rnd() * 0.02; m.dur = 1; m.shape = 0; m.hop = 1e9; m.jit = 0; m.exact = true; m.resume = true;
            eng(vo).stut(m); vo.stut = true;
            break; }
        case 'M': {
            vo.micro = !vo.micro;
            if (vo.micro) {
                const double anchor = ls + rnd() * std::max(0.0, le - ls - 0.25);
                double size; do { size = 0.05 + rnd() * 0.2; } while (vo.microSize != 0 && std::fabs(size - vo.microSize) < 0.04);
                vo.microSize = size;
                eng(vo).micro(true, true, anchor, size);
            } else eng(vo).micro(false);
            break; }
        default: break;
    }
}
void Controller::rateKey(VoiceCtl& vo, int i) {
    if (i < 0 || i >= NUM_RATES) return;
    const double r = RATES[i]; for (int b = 0; b < 5; b++) if (BRATES[b] == std::fabs(r)) vo.bpos = b;
    setRates(vo, r, r);
}

void Controller::togglePlay(int v) { if (vc[v].on) setPlaying(vc[v], !vc[v].playing); }
void Controller::laneOn(int v, bool on) {
    VoiceCtl& vo = vc[v]; if (vo.on == on) return;
    if (!on) {                                                  // stop everything on it; the tape stays
        if (vo.trig.held) { if (vo.trig.heldClock) clockKey(v, vo.trig.held, false); else { Action a; a.k = vo.trig.held; a.up = true; userAction(v, a); } vo.trig.held = 0; }
        if (vo.seq.active) settle(vo);
        vo.gs.play = false; vo.gs.rec = false; vo.gs.dub = false; vo.nq = 0; vo.recHoldAt = -1;
        if (vo.thrArmed) { vo.thrArmed = false; eng(vo).thrArm(false); }
        vo.recArm = ARM_NONE; vo.hasStopAt = false;
        if (vo.rec) setRec(vo, false);
        setPlaying(vo, false);
    }
    vo.on = on;
}
void Controller::setRec(VoiceCtl& vo, bool on) {
    const bool fresh = on && vo.tapeEmpty;                   // empty tape: nothing to click against → record at full level at once
    vo.rec = on; if (on) vo.tapeEmpty = false; eng(vo).param(TapeVoice::P::rec, on);
    if (fresh) eng(vo).recNow();
}
// FREE: REC toggles immediately. QUANT (clock running): punch in/out on the next bar line; pressing again while
// armed cancels. The first take on an empty tape sets the loop to its length in (nearest) whole bars.
void Controller::toggleRec(VoiceCtl& vo) {
    if (clockAlive()) {
        if (vo.rec && vo.firstTake && vo.recArm == ARM_NONE) {
            const int el = vo.takeTicks + 1, bars = std::max(1, (int)std::lround((double)el / BAR));   // ticks played (to the next tick)
            if (bars * BAR <= el) { vo.takeTicks = el; finishTake(vo, tick); }
            else { vo.recArm = ARM_STOP; vo.hasStopAt = true; vo.stopAtT = bars * BAR; }     // stopAtT: in played ticks
            return;
        }
        if (vo.recArm == ARM_STOP) vo.hasStopAt = false;
        vo.recArm = vo.recArm != ARM_NONE ? ARM_NONE : (vo.rec ? ARM_STOP : ARM_START);
        return;
    }
    if (!vo.rec && !vo.playing) setPlaying(vo, true);   // REC on a stopped lane starts it
    setRec(vo, !vo.rec);
}
// Hold REC 2 s (lane not recording) → threshold arm. Short press works on release. REC while armed cancels.
void Controller::recDown(int v) {
    VoiceCtl& vo = vc[v]; if (!vo.on) return;
    if (vo.thrArmed) { vo.thrArmed = false; eng(vo).thrArm(false); return; }
    if (vo.rec || vo.recArm != ARM_NONE) { toggleRec(vo); return; }
    vo.recHoldAt = nowMs + 2000;
}
void Controller::recUp(int v) { VoiceCtl& vo = vc[v]; if (vo.recHoldAt >= 0) { vo.recHoldAt = -1; toggleRec(vo); } }
void Controller::armThr(VoiceCtl& vo) {
    vo.thrArmed = true; vo.thrFirst = vo.tapeEmpty && clockAlive();
    bool hasPos = false; double pos = 0;
    if (vo.tapeEmpty) {
        hasPos = true;
        if (vo.thrFirst) {
            if (vo.hr[0] < 0 || vo.hr[1] < 0) setRates(vo, std::fabs(vo.hr[0]), std::fabs(vo.hr[1]));
            setLoop(vo.v, 0, MAX_LOOP); pos = 0;
        } else pos = vo.loopS;
    }
    eng(vo).thrArm(true, dbToLin(vo.params[PR_ENVTHR]), hasPos, pos);
}
void Controller::onThrHit(int v, double pre) {
    VoiceCtl& vo = vc[v];
    vo.thrArmed = false; vo.rec = true; vo.playing = true; vo.tapeEmpty = false;
    if (vo.thrFirst) { vo.firstTake = true; vo.takeRate = std::fabs(vo.hr[0]) * octMul(vo); vo.takeStartMs = nowMs - pre * 1000; vo.takeStartT = tick; vo.takeTicks = 0; }
    vo.thrFirst = false;
}
void Controller::barRec(VoiceCtl& vo, int t) {   // on every bar line
    if (vo.recArm == ARM_NONE || vo.hasStopAt) return;
    if (vo.recArm == ARM_START) {
        vo.firstTake = vo.tapeEmpty;
        if (vo.firstTake) {
            if (vo.hr[0] < 0 || vo.hr[1] < 0) setRates(vo, std::fabs(vo.hr[0]), std::fabs(vo.hr[1]));
            vo.takeRate = std::fabs(vo.hr[0]) * octMul(vo);
            setLoop(vo.v, 0, MAX_LOOP);
            eng(vo).reset(0, 0, true);                        // empty tape: no crossfade, the take starts at full level
            if (!vo.playing) setPlaying(vo, true);
            vo.takeStartMs = nowMs; vo.takeStartT = t; vo.takeTicks = 0;
        }
        setRec(vo, true);
    } else finishTake(vo, t);
    vo.recArm = ARM_NONE;
}
void Controller::finishTake(VoiceCtl& vo, int t) {
    setRec(vo, false);
    if (!vo.firstTake) return;
    vo.firstTake = false;
    (void)t; const int ticks = std::max(1, vo.takeTicks);
    const int bars = std::max(1, (int)std::lround((double)ticks / BAR));
    // plugin: the host tempo is exact, so the loop is exactly `bars` bars long (the browser had to measure it)
    const double secs = hostPlaying && bpm > 0 ? (double)bars * BAR / PPQN * 60 / bpm * vo.takeRate
                                               : (nowMs - vo.takeStartMs) / 1000 * ((double)bars * BAR / ticks) * vo.takeRate;
    setLoop(vo.v, 0, std::min(MAX_LOOP, secs));
    vo.loopBars = bars; vo.homeBars = bars;
}
void Controller::toggleEnv(int v) { VoiceCtl& vo = vc[v]; vo.envOn = !vo.envOn; eng(vo).param(TapeVoice::P::envOn, vo.envOn); }
void Controller::clearTape(int v) { VoiceCtl& vo = vc[v]; eng(vo).clear(); vo.tapeEmpty = true; vo.loopBars = 0; }
void Controller::clearDown(int v) { vc[v].clearAt = nowMs + 1000; }
void Controller::clearUp(int v) { vc[v].clearAt = -1; }
void Controller::cycleDiv(int v, int d) {
    VoiceCtl& vo = vc[v];
    if (mode == MODE_CLOCK) { vo.ck.qi = (vo.ck.qi + d + 7) % 7; return; }   // CLOCK: the lane's command quantize (OFF + DIVS)
    vo.div = (vo.div + d + 6) % 6;
}
void Controller::setQuant(bool on) { quant = on; }

// ───────── gestures ─────────
// FREE: events timed in ms, loop length = time between G·REC on and off.
// QUANT: events stored in clock ticks on the voice's DIV grid, loop length rounded to whole bars (4/4).
void Controller::gestLog(VoiceCtl& vo, const Action& a, int tickNow) {
    Gest& g = vo.gs;
    if (!g.rec || g.nev >= (int)g.ev.size()) return;
    GestEv e; e.a = a;
    if (g.dub) {                                              // overdub: at the loop's current position; skip its next pass (just played live)
        if (g.quant) { if (g.lenT <= 0) return; const int d = (tickNow < 0 ? tick : tickNow) - g.startT; e.tk = ((d % g.lenT) + g.lenT) % g.lenT; }
        else { if (g.len <= 0) return; e.t = std::fmod(nowMs - g.start, g.len); }
        e.skip1 = true;
    }
    else if (g.quant) e.tk = std::max(0, (tickNow < 0 ? tick : tickNow) - g.startT);
    else e.t = nowMs - g.t0;
    g.ev[(size_t)g.nev++] = e;
}
void Controller::toggleGestRec(int v) {
    VoiceCtl& vo = vc[v]; Gest& g = vo.gs;
    if (!g.rec && g.play && g.nev) { g.rec = true; g.dub = true; return; }   // playing: overdub into the loop
    if (g.rec && g.dub) { g.rec = false; g.dub = false; return; }            // end the overdub (keeps playing)
    if (!g.rec) {
        g.rec = true; g.play = false; g.nev = 0; g.dub = false;
        g.quant = clockAlive();
        if (g.quant) { const int d = DIVS[vo.div].t; g.startT = (int)std::ceil((double)tick / d) * d; }
        else g.t0 = nowMs;
    } else {
        g.rec = false;
        if (g.quant) {
            g.lenT = std::max(BAR, (int)std::lround((double)(tick - g.startT) / BAR) * BAR);
            int n = 0; for (int i = 0; i < g.nev; i++) if (g.ev[(size_t)i].tk < g.lenT) g.ev[(size_t)n++] = g.ev[(size_t)i]; g.nev = n;
            g.len = g.lenT / (double)PPQN * (bpm > 0 ? 60000 / bpm : 500);
            if (g.nev) g.play = true;                    // stays phase-locked to where recording began
        } else {
            g.len = nowMs - g.t0;
            if (g.nev && g.len > 50) { g.play = true; g.start = nowMs; g.last = 0; }
        }
    }
}
void Controller::toggleGestPlay(int v) {
    Gest& g = vc[v].gs;
    if (g.rec) { toggleGestRec(v); return; }
    if (!g.nev) return;
    g.play = !g.play;
    if (g.play) {
        if (g.quant) g.startT = (int)std::ceil((double)tick / BAR) * BAR;   // restart on the next bar
        else { g.start = nowMs; g.last = 0; }
    }
}

// ───────── timing ─────────
// QUANT only: host play → every lane restarts from its loop start; host stop → all lanes stop
void Controller::transportStart() {
    if (!quant) return;
    for (auto& vo : vc) { eng(vo).reset(vo.loopS, vo.loopS); setPlaying(vo, true); }
}
void Controller::transportStop() {
    if (!quant) return;
    for (auto& vo : vc) {
        vo.recArm = ARM_NONE; vo.hasStopAt = false;
        if (vo.firstTake) finishTake(vo, tick);
        setPlaying(vo, false);
    }
}
void Controller::hostState(bool playing, double b) {
    if (b > 0) bpm = b;
    if (playing != hostPlaying) {
        hostPlaying = playing;
        if (playing) {
            for (auto& vo : vc) if (vo.gs.quant) vo.gs.startT = 0;   // as on MIDI Start: gestures stay on the song's bar grid
            transportStart();
        } else transportStop();
    }
}
void Controller::update(double now) {
    nowMs = now;
    if (nowMs - lastStochMs >= 50) { lastStochMs = nowMs; stochUpdate(); }
    ckTimersMs();
    dlyUpdate(); laneTimers();
    for (auto& vo : vc) {
        if (vo.recHoldAt >= 0 && nowMs >= vo.recHoldAt) { vo.recHoldAt = -1; armThr(vo); }
        if (vo.clearAt >= 0 && nowMs >= vo.clearAt) { vo.clearAt = -1; clearTape(vo.v); }
        // FREE-mode gesture playback (ms)
        Gest& g = vo.gs;
        if (!g.play || g.quant || g.len <= 0) continue;
        const double pos = std::fmod(nowMs - g.start, g.len);
        for (int i = 0; i < g.nev; i++) { auto& e = g.ev[(size_t)i];
            if (!(pos >= g.last ? (e.t >= g.last && e.t < pos) : (e.t >= g.last || e.t < pos))) continue;
            if (e.skip1) { e.skip1 = false; continue; }
            doAction(vo, e.a); }
        g.last = pos;
    }
}
// As in the browser, `tick` is the NEXT tick to come between clock ticks (S.tick++ after processing).
void Controller::clockTick(int t) {
    tick = t;
    if (!hostPlaying) { tick = t + 1; return; }
    for (auto& vo : vc) if (vo.firstTake && vo.rec) vo.takeTicks++;
    if (t % BAR == 0) for (auto& vo : vc) barRec(vo, t);
    for (auto& vo : vc) if (vo.hasStopAt && vo.takeTicks >= vo.stopAtT) { vo.hasStopAt = false; vo.recArm = ARM_NONE; finishTake(vo, t); }
    stochTick(t);
    clockModeTick(t);
    dlyTick(t);
    for (auto& vo : vc) if (vo.trigPend && t % DIVS[vo.div].t == 0) { vo.trigPend = false; stochTrig(vo); }
    for (auto& vo : vc) {
        if (vo.nq && t % DIVS[vo.div].t == 0) {
            const int n = vo.nq; vo.nq = 0;
            for (int i = 0; i < n; i++) { const Action a = vo.queue[(size_t)i]; gestLog(vo, a, t); doAction(vo, a); }
        }
        Gest& g = vo.gs;
        if (g.play && g.quant && g.lenT && t >= g.startT) {
            const int pos = (t - g.startT) % g.lenT;
            for (int i = 0; i < g.nev; i++) { auto& e = g.ev[(size_t)i]; if (e.tk != pos) continue; if (e.skip1) { e.skip1 = false; continue; } doAction(vo, e.a); }
        }
    }
    tick = t + 1;
}

// ═══════════ STOCHASTIC MODE ═══════════
// Playground: left → right = predictable → unpredictable, top → bottom = long, slow moves → short fragments.
// Tap = one sequence per armed voice. Hold = keeps rolling new sequences (stronger the longer you hold), fading out
// after release. Double-tap = latch. In QUANT, steps start and end on the voice's DIV grid.
const char* STEP_NAMES[NUM_STEP_TYPES] = { "HALF SPEED", "0.75X", "NEW RATES", "REV RATE", "REVERSE", "TO START", "SPLICE", "SUB-LOOP",
    "MICRO", "STUTTER", "SHARDS", "RESONANCE", "GHOST", "FREEZE CLOUD", "MICRO STUTTER", "RATE L=R", "STUTTER (S)", "STUTTER + ENV", "PANS" };
const double PRESSURE[NUM_PRESSURE] = { 0.3, 0.6, 1, 1.6, 2.6 };
static const double CLOUD_SETS[6][3] = { { 1, 1.5, 0 }, { 0.5, 1, 1.5 }, { 0.75, 1, 1.333 }, { 1, 1.25, 1.5 }, { 0.5, 0.667, 1 }, { 0.375, 0.75, 1.5 } };
static const int CLOUD_N[6] = { 2, 3, 3, 3, 3, 3 };
static const double SIEVES[4][2] = { { 0, 0.06 }, { 0.04, 0.18 }, { 0.15, 1 }, { 0, 1 } };   // dark / mid / bright / any
static const double PRATES[10] = { 0.25, 0.375, 0.5, 0.667, 0.75, 1, 1.25, 1.333, 1.5, 2 };

// step types per region (repeats = weighting; reverse is rare by design)
static std::vector<StepType> stepPool(double wild, double shortv) {
    if (wild < 0.3) return shortv < 0.5
        ? std::vector<StepType>{ ST_HALF, ST_SLOW, ST_RATE, ST_RATE, ST_LINK, ST_RES, ST_RES, ST_RES, ST_RES, ST_CLOUD, ST_CLOUD, ST_START }
        : std::vector<StepType>{ ST_MICRO, ST_MICRO, ST_STUTTER, ST_HOLD, ST_HOLD, ST_SHARDS, ST_SHARDS, ST_RES, ST_RES, ST_BUZZ, ST_CLOUD, ST_RATE, ST_START };
    if (wild < 0.7) return shortv < 0.5
        ? std::vector<StepType>{ ST_RATE, ST_RATE, ST_LINK, ST_LOOP, ST_RES, ST_RES, ST_RES, ST_RES, ST_CLOUD, ST_CLOUD, ST_SHARDS, ST_GHOST, ST_GHOST, ST_HOLDENV, ST_JUMP, ST_REV }
        : std::vector<StepType>{ ST_STUTTER, ST_MICRO, ST_HOLD, ST_HOLD, ST_HOLDENV, ST_SHARDS, ST_SHARDS, ST_RES, ST_RES, ST_BUZZ, ST_BUZZ, ST_GHOST, ST_GHOST, ST_RATE, ST_RATE, ST_JUMP };
    return shortv < 0.5
        ? std::vector<StepType>{ ST_RATE, ST_RATE, ST_LINK, ST_RES, ST_RES, ST_RES, ST_RES, ST_CLOUD, ST_CLOUD, ST_SHARDS, ST_HOLDENV, ST_HOLDENV, ST_LOOP, ST_JUMP, ST_PAN, ST_REVRATE }
        : std::vector<StepType>{ ST_STUTTER, ST_STUTTER, ST_MICRO, ST_HOLD, ST_HOLD, ST_HOLDENV, ST_HOLDENV, ST_SHARDS, ST_SHARDS, ST_RES, ST_RES, ST_RES, ST_BUZZ, ST_BUZZ, ST_CLOUD, ST_RATE, ST_RATE, ST_JUMP, ST_PAN };
}
// each cell has 3 fixed variants (which steps, in which order) for this session: related but different
void Controller::buildCells() {
    for (int cell = 0; cell < 64; cell++) {
        const int cx = cell % 8, cy = cell / 8; const double wild = cx / 7.0, shortv = cy / 7.0;
        const auto pool = stepPool(wild, shortv);
        for (int k = 0; k < 3; k++) {
            CellVariant& cv = cells[cell][k];
            cv.n = seeded(cell * 7 + k) < 0.35 + 0.4 * wild ? 3 : 2;
            for (int i = 0; i < cv.n; i++) cv.t[i] = pool[(size_t)std::floor(seeded(cell * 31 + k * 5 + i * 13) * (double)pool.size())];
        }
    }
}
void Controller::makeSequence(int cell, VoiceCtl& vo, Sequence& q) {
    const int cx = cell % 8, cy = cell / 8; const double wild = cx / 7.0, shortv = cy / 7.0;
    const CellVariant& variant = cells[cell][rndi(3)];
    const bool qn = clockAlive();
    const double spt = 60 / (bpm > 0 ? bpm : 120) / PPQN;                    // seconds per clock tick
    q = Sequence(); q.active = true; q.cell = cell; q.n = variant.n; q.quant = qn; q.i = -1; q.pending = true;
    for (int i = 0; i < variant.n; i++) {
        const StepType type = variant.t[i];
        double sec = (3.5 - 3.1 * shortv) * (0.5 + rnd());                    // long rows ≈ 1.7–5 s, short rows ≈ 0.2–0.6 s
        if (wild > 0.6) sec *= 0.6 + rnd() * 1.2;
        if (type == ST_BUZZ) sec = 1 + rnd() * 2;                              // micro stutter: 1–3 s periods
        if (type == ST_CLOUD) sec = std::max(sec, 1.2);                        // let a freeze cloud bloom
        if (type == ST_HOLDENV) sec = 2 + rnd() * 2;                           // S+E: room for the 1–3 s ramp
        if (type == ST_HOLD) sec = std::max(sec, 0.25);
        Step st; st.type = type; st.sec = sec;
        if (qn) {
            const int unit = wild < 0.3 && shortv < 0.5 ? PPQN : DIVS[vo.div].t;   // predictable + long: whole beats
            st.ticks = std::max(unit, (int)std::lround(sec / spt / unit) * unit);
        }
        st.dur = qn ? st.ticks * spt : sec;
        q.steps[i] = st;
    }
}
void Controller::launch(VoiceCtl& vo, int cell) {
    if (!vo.armed || !vo.on) return;
    if (!vo.seq.active) { vo.seqBase[0] = vo.hr[0]; vo.seqBase[1] = vo.hr[1]; vo.hasSeqBase = true; }   // the rate to come back to
    makeSequence(cell, vo, vo.seq);
    pg[cell].flashAt = nowMs;
    if (!vo.seq.quant) nextStep(vo);                 // FREE: start now; QUANT: start on the next DIV tick
}
void Controller::clearTemps(VoiceCtl& vo) {
    auto& e = eng(vo); auto& t = vo.seqTmp;
    if (t.micro) { vo.micro = false; e.micro(false); }
    if (t.grain) { GrainCmd g; g.on = false; e.grain(g); }
    if (t.res) e.res(false);
    if (t.ghost) e.ghost(false);
    if (t.stut) { StutCmd m; m.on = false; e.stut(m); }
    if (t.loop) { setLoop(vo.v, vo.home[0], vo.home[1], true); vo.loopBars = vo.homeBars; }
    t = SeqTmp();
}
void Controller::settle(VoiceCtl& vo) {              // after a sequence: back to normal
    clearTemps(vo);
    const double b0 = vo.hasSeqBase ? vo.seqBase[0] : 1, b1 = vo.hasSeqBase ? vo.seqBase[1] : 1;
    int b = -1; for (int i = 0; i < 5; i++) if (BRATES[i] == std::fabs(b0)) b = i; vo.bpos = b >= 0 ? b : 3;
    setRates(vo, b0, b1);
    vo.seq.active = false;
}
void Controller::nextStep(VoiceCtl& vo) {
    Sequence& q = vo.seq; if (!q.active) return;
    q.i++; q.pending = false;
    if (q.i >= q.n) { settle(vo); return; }
    const Step& st = q.steps[q.i];
    clearTemps(vo);
    applyStep(vo, st);
    if (q.quant) q.left = st.ticks; else q.until = nowMs + st.sec * 1000;
}
void Controller::applyStep(VoiceCtl& vo, const Step& st) {
    const double sg = vo.hr[0] < 0 ? -1 : 1, ls = vo.loopS, le = vo.loopE; auto& e = eng(vo);
    auto pick = [&]() { return PRATES[rndi(10)]; };
    switch (st.type) {
        case ST_HALF: setRates(vo, 0.5 * sg, 0.5 * sg); break;
        case ST_SLOW: setRates(vo, 0.75 * sg, 0.75 * sg); break;
        case ST_RATE: { const double a = pick(); setRates(vo, a, pick()); break; }
        case ST_REVRATE: { const double a = -pick(); setRates(vo, a, -pick()); break; }
        case ST_REV: setRates(vo, -vo.hr[0], -vo.hr[1]); break;
        case ST_START: e.jump(-1, ls, ls); break;
        case ST_JUMP: { const double a = ls + rnd() * (le - ls); e.jump(-1, a, ls + rnd() * (le - ls)); break; }
        case ST_LOOP: randomLoop(vo); vo.seqTmp.loop = true; break;
        case ST_MICRO: case ST_STUTTER: {
            const double anchor = ls + rnd() * std::max(0.0, le - ls - 0.25);
            const double size = st.type == ST_STUTTER ? 0.03 + rnd() * 0.05 : 0.05 + rnd() * 0.2;
            vo.micro = true; e.micro(true, true, anchor, size); vo.seqTmp.micro = true; break; }
        case ST_SHARDS: {
            GrainCmd g; g.on = true; g.shards = true; g.density = 1 + rnd() * 7; g.size = 0.005 + rnd() * 0.015; g.spray = 0;
            const double om = octMul(vo), r1 = pick() * om, r2 = pick() * om, r3 = pick() * om; g.rates = { r1, r2, r3 }; g.rev = 0;
            const int sv = rndi(4); g.hasSieve = true; g.sieveLo = SIEVES[sv][0]; g.sieveHi = SIEVES[sv][1];
            e.grain(g); vo.seqTmp.grain = true; break; }
        case ST_RES: {                                 // RESONANCE: freeze the spectrum at head L
            const double mix = 0.75 + rnd() * 0.25, jit = 0.1 + rnd() * 0.5;
            const double drift = rnd() < 0.5 ? 0 : 0.1 + rnd() * 0.5;
            const double dark = rnd() < 0.3 ? rnd() * 0.5 : 0;
            e.res(true, mix, drift, jit, dark, true); vo.seqTmp.res = true; break; }
        case ST_CLOUD: {                               // big frozen grain cloud, full stereo width
            GrainCmd g; g.on = true; g.freeze = true; g.density = 60 + rnd() * 80; g.size = 0.15 + rnd() * 0.15; g.spray = 0.03 + rnd() * 0.15;
            const int cs = rndi(6); g.rates.assign(CLOUD_SETS[cs], CLOUD_SETS[cs] + CLOUD_N[cs]); g.rev = 0; g.width = 1; g.detune = 6 + rnd() * 14;
            e.grain(g); vo.seqTmp.grain = true; break; }
        case ST_BUZZ: {                                // 5–20 ms slices repeated, fading in or out over the step
            StutCmd m; m.on = true; m.size = 0.005 + rnd() * 0.015; m.dur = st.dur; m.shape = rnd() < 0.5 ? 1 : 2; m.hop = 0.08 + rnd() * 0.3; m.jit = 0.3;
            e.stut(m); vo.seqTmp.stut = true; break; }
        case ST_LINK: { const double r = pick(); setRates(vo, r, r); break; }
        case ST_HOLD: case ST_HOLDENV: {               // S: the playhead loops 10–30 ms where it is; holdenv adds E's ramp
            StutCmd m; m.on = true; m.size = 0.01 + rnd() * 0.02; m.dur = 1; m.shape = 0; m.hop = 1e9; m.jit = 0; m.exact = true; m.resume = true;
            e.stut(m);
            if (st.type == ST_HOLDENV) {
                const bool up = rnd() < 0.5; const double ratio = up ? 3 + rnd() * 5 : 0.15 + rnd() * 0.2;
                e.stutEnv(false, up ? 1 : -1, ratio, std::min(1 + rnd() * 2, st.dur * 0.8));
                e.stutEnv(true);                       // ramp runs its own time, then holds
            }
            vo.seqTmp.stut = true; break; }
        case ST_GHOST: { const double mix = 0.7 + rnd() * 0.3; e.ghost(true, mix, 0.4 + rnd() * 0.5); vo.seqTmp.ghost = true; break; }
        case ST_PAN: setParam(vo.v, PR_PANL, -(0.2 + rnd() * 0.7)); setParam(vo.v, PR_PANR, 0.2 + rnd() * 0.7); break;
        default: break;
    }
}
double Controller::cellLevel(int c) const {
    const PgCell& p = pg[c];
    if (p.latched) return 1;
    if (p.held) return std::min(1.0, 0.3 + (nowMs - p.t0) / 2500);
    if (p.fading) return std::max(0.0, p.fs * (1 - (nowMs - p.ft0) / 3000));
    return 0;
}
// FREE-mode step timing + hold/latch/fade probabilities (every 50 ms)
void Controller::stochUpdate() {
    for (auto& vo : vc) if (vo.seq.active && !vo.seq.quant && !vo.seq.pending && nowMs >= vo.seq.until) nextStep(vo);
    if (mode != MODE_STOCH) return;
    double act[192][2]; int na = 0;
    for (int c = 0; c < 64; c++) {
        PgCell& p = pg[c];
        if (p.held) { act[na][0] = c; act[na++][1] = std::min(1.0, 0.3 + (nowMs - p.t0) / 2500); }
        if (p.latched) { act[na][0] = c; act[na++][1] = 1; }
        if (p.fading) { const double k = 1 - (nowMs - p.ft0) / 3000; if (k <= 0) p.fading = false; else { act[na][0] = c; act[na++][1] = p.fs * k; } }
    }
    for (auto& vo : vc) {
        const bool own = vo.trigCell >= 0 && vo.on;              // the lane's STOCH sequencer holds a cell for it alone
        if (vo.seq.active || !vo.on || (!(vo.armed && na) && !own)) continue;      // one sequence at a time per voice: holding chains them
        double cells[193][2]; int nc = 0;
        if (vo.armed) for (int i = 0; i < na; i++) { cells[nc][0] = act[i][0]; cells[nc++][1] = act[i][1]; }
        if (own) { cells[nc][0] = vo.trigCell; cells[nc++][1] = std::min(1.0, 0.3 + (nowMs - vo.trigCellT0) / 2500); }
        double lam = 0; for (int i = 0; i < nc; i++) lam += cells[i][1] * (0.6 + 0.9 * ((int)cells[i][0] % 8) / 7.0);
        lam *= PRESSURE[vo.pressure];
        if (rnd() < 1 - std::exp(-lam * 0.05)) {
            double tot = 0; for (int i = 0; i < nc; i++) tot += cells[i][1];
            double r = rnd() * tot; int cell = (int)cells[0][0];
            for (int i = 0; i < nc; i++) { r -= cells[i][1]; if (r <= 0) { cell = (int)cells[i][0]; break; } }
            if (vo.armed) launch(vo, cell);
            else { if (!vo.seq.active) { vo.seqBase[0] = vo.hr[0]; vo.seqBase[1] = vo.hr[1]; vo.hasSeqBase = true; } makeSequence(cell, vo, vo.seq); pg[cell].flashAt = nowMs; if (!vo.seq.quant) nextStep(vo); }
        }
    }
}
// QUANT step timing: on every clock tick
void Controller::stochTick(int t) {
    for (auto& vo : vc) {
        Sequence& q = vo.seq; if (!q.active || !q.quant) continue;
        if (q.pending) { if (t % DIVS[vo.div].t == 0) nextStep(vo); continue; }
        if (--q.left <= 0) nextStep(vo);
    }
}
void Controller::pgKey(int cell, bool down) {
    if (cell < 0 || cell >= 64) return;
    PgCell& p = pg[cell];
    if (down) {
        if (lastTapCell == cell && nowMs - lastTapT < 320) {   // double-tap: latch / unlatch
            p.latched = !p.latched; lastTapCell = -1; lastTapT = 0;
            return;
        }
        lastTapCell = cell; lastTapT = nowMs;
        p.held = true; p.t0 = nowMs; p.fading = false;
        for (auto& vo : vc) launch(vo, cell);           // tap: one sequence on every armed voice
    } else {
        const bool wasHeld = p.held; const double t0 = p.t0; p.held = false;
        if (wasHeld && nowMs - t0 > 250) { p.fading = true; p.ft0 = nowMs; p.fs = std::min(1.0, 0.3 + (nowMs - t0) / 2500); }
    }
}
void Controller::setMode(Mode m) {
    if (mode == MODE_CLOCK && m != MODE_CLOCK) leaveClock();
    const Mode was = mode;
    mode = m;
    if (m == MODE_CLOCK && was != MODE_CLOCK) enterClock();
    for (auto& vo : vc) eng(vo).param(TapeVoice::P::sharp, m == MODE_CLOCK ? 1 : 0);   // CLOCK: jumps keep their transients
    if (m != was) for (auto& vo : vc) if (vo.trig.held || vo.trigCell >= 0 || vo.trigPend) { if (vo.trig.heldClock && was != MODE_CLOCK) vo.trig.heldClock = false; trigRelease(vo); }
    if (delay) { delay->engine(otOn()); otSend(); }
    for (auto& p : pg) { p.held = p.latched = p.fading = false; }
    if (m != MODE_STOCH) for (auto& vo : vc) if (vo.seq.active) settle(vo);
    if (m != MODE_CLOCK) dlyPage = false;
}

// ═══════════ CLOCK MODE ═══════════
// Beat-locked actions in note values. Taps and holds land on the lane's command quantize grid; lanes keep a "locked"
// timeline position (where the tape would be if nothing had been played with) and return to it after J, V, O.
// Plugin: the timeline is Ableton's exact position at each engine chunk, so no latency lead is needed.
const char CLOCK_KEYS[NUM_CK] = { '1', 'J', 'B', 'S', 'E', 'H', 'I', 'T', 'V', 'O', 'X', 'Z', 'G' };
const char* CLOCK_NAMES[NUM_CK] = { "RESYNC", "JUMP", "BEAT RPT", "STUTTER", "STUT ENV", "HALF/DBL", "PITCH L/R", "ROTATE", "REV NOTE", "LOOP ROLL", "SHUFFLE", "FREEZE", "GLIDE" };
const char* NOTE_NAMES[6] = { "1/32", "1/16", "1/8", "1/4", "1/2", "1 BAR" };
static const char* CK_HOLD = "BSEOZJI";            // J and I are taps, but their release matters for J+I held
static bool isHold(char k) { for (const char* p = CK_HOLD; *p; p++) if (*p == k) return true; return false; }
static const double NOTE_W[6] = { 1.0 / 32, 1.0 / 16, 1.0 / 8, 1.0 / 4, 1.0 / 2, 1 };
static const int PITCH_PAIRS[18][2] = { { 0, 7 }, { 0, -5 }, { -12, 12 }, { 0, 12 }, { -12, 0 }, { 7, -5 }, { -5, 7 }, { 0, -12 }, { 12, 7 }, { -7, 0 }, { 5, 0 },
                                        { 0, 5 }, { -12, -5 }, { 7, 12 }, { -24, 0 }, { 0, -24 }, { -24, 7 }, { -24, -12 } };
static const double GLIDE_BEATS[3] = { 0, 0.25, 1 };
static const double HALF_F[3] = { 1, 0.5, 2 };
constexpr double PS_WIN_MAIN = 0.06;
constexpr int STEP16 = 6;
static const int CK_QT[7] = { 0, 3, 6, 12, 24, 48, 96 };   // OFF + DIVS

double Controller::nvTicks(const VoiceCtl& vo) const {
    const auto& c = vo.ck; double t = NOTE_W[c.nv] * BAR; if (c.dot) t *= 1.5; if (c.tri) t *= 2.0 / 3; return std::max(1.0, t);
}
// tape seconds per clock tick at rate 1: exact for bar-recorded loops (loop length / its ticks), else from the tempo
double Controller::tpt(const VoiceCtl& vo) const {      // tape seconds per clock tick
    if (vo.loopBars) return (vo.loopE - vo.loopS) / (vo.loopBars * BAR);
    if (vo.homeBars) return (vo.home[1] - vo.home[0]) / (vo.homeBars * BAR);   // the original loop's own length (was: the current loop's — wrong after L / moves)
    return spt();
}
// CLOCK: loop moves on the lane's Q grid (OFF: 1/16) counted from the tape start; they land on the next Q tick and the heads
// jump to where they would be in the new loop at that song position (stays locked to Live). The original loop is kept: it
// is the tape↔tempo reference.
double Controller::ckGridSec(const VoiceCtl& vo) const { const int q = CK_QT[vo.ck.qi] ? CK_QT[vo.ck.qi] : PPQN / 4; return q * tpt(vo); }
void Controller::ckLoop(VoiceCtl& vo, double s, double e) {
    const double g = ckGridSec(vo);
    if (g > 0) { s = std::max(0.0, std::round(s / g) * g); e = std::round(e / g) * g; if (e < s + g) e = s + g; while (e > MAX_LOOP + 1e-9) { e -= g; if (s > e - g) s = e - g; } }
    vo.ckLS = s; vo.ckLE = e; vo.ckLP = true;
    if (!clockOn() || !CK_QT[vo.ck.qi]) ckLoopApply(vo);
}
void Controller::ckLoopApply(VoiceCtl& vo) {
    vo.ckLP = false;
    setLoop(vo.v, vo.ckLS, vo.ckLE, true);
    if (clockOn()) ckJump(vo);
}
// where the tape would be now if it had simply run in time since the song start (plus rotation)
double Controller::lockedPos(const VoiceCtl& vo, int h) const {
    const auto& c = vo.ck; const double s0 = vo.loopS, L = vo.loopE - vo.loopS;
    if (!clockOn()) return voices[vo.v]->status.phase[h];
    double x = (tickPos + c.rotT) * tpt(vo) * c.r0 * c.pv[h] * octMul(vo);   // an octave channel runs at ×2 / ×0.5; OCT likewise
    x = std::fmod(std::fmod(x, L) + L, L);
    return s0 + x;
}
// pos: a tape position for both heads, or none = each head back to its own locked position
void Controller::ckJump(VoiceCtl& vo, bool hasPos, double pos) {
    const double L = vo.loopE - vo.loopS; double ps[2];
    for (int h = 0; h < 2; h++) { const double p = hasPos ? pos : lockedPos(vo, h); ps[h] = vo.loopS + std::fmod(std::fmod(p - vo.loopS, L) + L, L); }
    eng(vo).reset(ps[0], ps[1]);
}
void Controller::ckAfter(VoiceCtl& vo, double ticks, CkFn fn) {   // after a number of clock ticks (or the same time without a clock)
    auto& c = vo.ck; if (c.nt >= (int)c.timers.size()) return;
    CkTimer tm; tm.fn = fn;
    if (clockOn()) { tm.byTick = true; tm.t = tick + (int)std::lround(ticks); }
    else { tm.byTick = false; tm.ms = nowMs + ticks * spt() * 1000; }
    c.timers[(size_t)c.nt++] = tm;
}
void Controller::ckTimersMs() {
    for (auto& vo : vc) {
        auto& c = vo.ck;
        for (int i = 0; i < c.nt;) {
            if (!c.timers[(size_t)i].byTick && nowMs >= c.timers[(size_t)i].ms) { const CkFn f = c.timers[(size_t)i].fn; c.timers[(size_t)i] = c.timers[(size_t)--c.nt]; ckRunFn(vo, f); }
            else i++;
        }
    }
}
void Controller::ckRunFn(VoiceCtl& vo, CkFn fn) {
    auto& c = vo.ck;
    switch (fn) {
        case CK_J_RETURN: c.jActive = false; if (!c.combo) ckJump(vo); break;
        case CK_V_RETURN: ckBaseRates(vo); ckJump(vo); break;
        case CK_O_SHRINK:
            if (!c.roll || c.rollStage >= 3) break;
            c.rollStage++; c.rollLen /= 2; eng(vo).loop(c.rollA, c.rollA + c.rollLen); ckAfter(vo, PPQN, CK_O_SHRINK); break;
        case CK_Z_SCAN: if (!c.freezeOn) break; eng(vo).gscan(tapeStep(vo)); ckAfter(vo, nvTicks(vo), CK_Z_SCAN); break;
        case CK_COMBO: ckComboStep(vo); break;
    }
}
void Controller::ckBaseRates(VoiceCtl& vo) { const auto& c = vo.ck; const double f = HALF_F[c.half]; setRates(vo, c.r0 * f * c.pv[0], c.r0 * f * c.pv[1]); }
double Controller::ckGlideSec(const VoiceCtl& vo) const { return GLIDE_BEATS[vo.ck.glide] * 60 / (bpm > 0 ? bpm : 120); }

// a key press from grid, screen or keyboard: holds and taps go to the lane's quantize grid when the clock runs
void Controller::clockKey(int v, char k, bool down) {
    VoiceCtl& vo = vc[v]; auto& c = vo.ck; if ((!vo.on || excluded(vo, k, true)) && down) return;
    if (down && isHold(k)) c.held[(int)k] = true;
    if (!down) { if (!isHold(k) || !c.held[(int)k]) return; c.held[(int)k] = false; }
    for (int i = 0; i < NUM_CK; i++) if (CLOCK_KEYS[i] == k && down) { c.flash[i]++; vo.ckFlashAt[i] = nowMs; }
    if (clockOn() && CK_QT[c.qi]) { if (c.nq < (int)c.q.size()) c.q[(size_t)c.nq++] = { k, down }; }
    else clockRun(vo, k, down);                     // OFF = right away
}
void Controller::ckNote(int v, int i) {
    auto& c = vc[v].ck;
    if (i < 6) c.nv = i; else if (i == 6) { c.dot = !c.dot; c.tri = false; } else { c.tri = !c.tri; c.dot = false; }
}
void Controller::clockRun(VoiceCtl& vo, char k, bool down) {
    auto& c = vo.ck; auto& e = eng(vo); const double s0 = vo.loopS, e0 = vo.loopE, L = e0 - s0, st = tapeStep(vo);
    switch (k) {
        case '1': c.rotT = 0; c.half = 0; ckBaseRates(vo); ckJump(vo); break;
        case 'J': {                                  // random slice on the 1/16 grid, random note-value length, then back in time
            if (!down) break;
            if (c.held[(int)'I']) { ckComboStart(vo); break; }   // J + I held: keep jumping, new pitch pair on every jump
            const int n = std::max(1, (int)std::floor(L / st)); const double start = s0 + rndi(n) * st;
            static const double LM[4] = { 0.5, 1, 1, 2 }; const double len = std::max(STEP16 / 2.0, nvTicks(vo) * LM[rndi(4)]);
            c.jActive = true; ckJump(vo, true, start); ckAfter(vo, len, CK_J_RETURN); break; }
        case 'B': {                                  // beat repeat of the chosen note value while held (heads keep running: stays in time)
            StutCmd m;
            if (down) { m.on = true; m.size = nvTicks(vo) * spt(); m.dur = 1; m.shape = 0; m.hop = 1e9; m.jit = 0; m.exact = true; }
            else c.held[(int)'E'] = false;
            e.stut(m); break; }
        case 'S': {                                  // stutter at the playhead while held: 10–30 ms
            StutCmd m;
            if (down) { m.on = true; m.size = 0.01 + rnd() * 0.02; m.dur = 1; m.shape = 0; m.hop = 1e9; m.jit = 0; m.exact = true; }
            else c.held[(int)'E'] = false;
            e.stut(m); break; }
        case 'E':
            if (!down) { e.stutEnv(true); break; }
            if (c.held[(int)'S']) { const bool up = rnd() < 0.5; const double ratio = up ? 3 + rnd() * 5 : 0.15 + rnd() * 0.2; e.stutEnv(false, up ? 1 : -1, ratio, 1 + rnd() * 2); }
            else if (c.held[(int)'B']) { const bool up = rnd() < 0.35; e.stutEnv(false, up ? 1 : -1, up ? 2 : 0.25, BAR * spt()); }
            break;
        case 'H': c.half = (c.half + 1) % 3; ckBaseRates(vo); if (c.half == 0) ckJump(vo); break;
        case 'I': {                                  // stretch pitch pair L/R (time unchanged); second tap back to unison
            if (!down) break;
            if (c.held[(int)'J']) { ckComboStart(vo); break; }
            const double pv0[2] = { c.pv[0], c.pv[1] };
            if (c.pitchOn) { c.pitchOn = false; c.pv[0] = c.pv[1] = 1; e.pitch(1, 1, ckGlideSec(vo)); }
            else ckNewPair(vo);
            ckBaseRates(vo);
            if ((c.pv[0] != pv0[0] || c.pv[1] != pv0[1]) && !c.jActive && !c.combo) ckJump(vo);
            break; }
        case 'T': c.rotT = std::fmod(c.rotT + (1 + rndi(15)) * STEP16, (double)BAR * std::max(1, vo.loopBars ? vo.loopBars : (vo.homeBars ? vo.homeBars : 1))); ckJump(vo); break;
        case 'V': { const double f = HALF_F[c.half]; setRates(vo, -c.r0 * f * c.pv[0], -c.r0 * f * c.pv[1]); ckAfter(vo, nvTicks(vo), CK_V_RETURN); break; }
        case 'O':                                    // loop roll: 1 bar → ½ → ¼ → ⅛ while held, one step per beat
            if (down) {
                const double barT = BAR * tpt(vo) * std::fabs(c.r0) * octMul(vo), len0 = std::min(barT, L);
                const double a = s0 + std::floor((lockedPos(vo) - s0) / len0) * len0;
                c.roll = true; c.rollA = a; c.rollLen = len0; c.rollStage = 0;
                e.loop(a, std::min(e0, a + len0));
                ckAfter(vo, PPQN, CK_O_SHRINK);
            } else { c.roll = false; sendLoop(vo); ckJump(vo); }
            break;
        case 'X': c.shuffle = !c.shuffle; c.permN = 0; if (!c.shuffle) ckJump(vo); break;
        case 'Z':                                    // freeze a cloud at the playhead, step it forward one 1/16 every note value
            if (down) {
                c.freezeOn = true;
                GrainCmd g; g.on = true; g.freeze = true; g.density = 70; g.size = 0.12; g.spray = 0.02; g.rates = { octMul(vo) }; g.rev = 0; g.width = 0.8; g.detune = 4;
                e.grain(g); ckAfter(vo, nvTicks(vo), CK_Z_SCAN);
            } else { c.freezeOn = false; GrainCmd g; g.on = false; e.grain(g); }
            break;
        case 'G': c.glide = (c.glide + 1) % 3; e.param(TapeVoice::P::rateSlew, ckGlideSec(vo) * 1.725); break;
        default: break;
    }
}
// a new L/R pitch pair. Octaves (±12) = varispeed: clean tape pitch, the channel loops over 2 bars / half a bar on the
// grid; other intervals = stretch (pitch changes, timing does not); −24 = half-speed tape stretched one more octave down
void Controller::ckNewPair(VoiceCtl& vo) {
    auto& c = vo.ck; int i; do i = rndi(18); while (i == c.pair); c.pair = i; c.pitchOn = true;
    double psv[2], win[2];
    for (int h = 0; h < 2; h++) {
        const int st2 = PITCH_PAIRS[i][h]; const bool oct = std::abs(st2) == 12;
        c.pv[h] = oct ? std::pow(2.0, st2 / 12.0) : st2 == -24 ? 0.5 : 1;
        psv[h] = oct ? 1 : st2 == -24 ? 0.5 : std::pow(2.0, st2 / 12.0);
        win[h] = st2 == -24 ? 0.18 : PS_WIN_MAIN;
    }
    eng(vo).pitch(psv[0], psv[1], ckGlideSec(vo), win);
}
// J + I held: jump to a new slice with a new pitch pair, again and again; on release the current slice finishes, then back in time
void Controller::ckComboStart(VoiceCtl& vo) { auto& c = vo.ck; if (c.combo) return; c.combo = true; ckComboStep(vo); }
void Controller::ckComboStep(VoiceCtl& vo) {
    auto& c = vo.ck;
    if (!(c.held[(int)'J'] && c.held[(int)'I'])) { c.combo = false; c.jActive = false; ckBaseRates(vo); ckJump(vo); return; }
    const double s0 = vo.loopS, e0 = vo.loopE, st = tapeStep(vo); const int n = std::max(1, (int)std::floor((e0 - s0) / st));
    ckNewPair(vo); ckBaseRates(vo);
    static const double LM[4] = { 0.5, 1, 1, 2 }; const double len = std::max(STEP16 / 2.0, nvTicks(vo) * LM[rndi(4)]);
    c.jActive = true; ckJump(vo, true, s0 + rndi(n) * st);
    ckAfter(vo, len, CK_COMBO);
}
void Controller::clockModeTick(int t) {
    if (mode != MODE_CLOCK) return;
    for (auto& vo : vc) {
        auto& c = vo.ck;
        if (vo.ckLP && (!CK_QT[c.qi] || t % CK_QT[c.qi] == 0)) ckLoopApply(vo);
        if (c.nq && (!CK_QT[c.qi] || t % CK_QT[c.qi] == 0)) {
            const int n = c.nq; std::pair<char, bool> q[32]; for (int i = 0; i < n; i++) q[i] = c.q[(size_t)i]; c.nq = 0;
            for (int i = 0; i < n; i++) clockRun(vo, q[i].first, q[i].second);
        }
        if (c.nt) {                                  // due tick timers (in order of registration)
            CkFn due[32]; int nd = 0;
            for (int i = 0; i < c.nt;) { if (c.timers[(size_t)i].byTick && t >= c.timers[(size_t)i].t) { due[nd++] = c.timers[(size_t)i].fn; for (int j = i; j < c.nt - 1; j++) c.timers[(size_t)j] = c.timers[(size_t)j + 1]; c.nt--; } else i++; }
            for (int i = 0; i < nd; i++) ckRunFn(vo, due[i]);
        }
        if (c.shuffle && !c.roll) {                  // slices of the chosen note value, in a new order every bar
            const int nt = (int)std::lround(nvTicks(vo));
            if (nt >= 3 && BAR % nt == 0 && t % nt == 0) {
                const int n = BAR / nt, i = (t % BAR) / nt;
                if (i == 0 || c.permN != n) { c.permN = n; for (int j = 0; j < n; j++) c.perm[j] = j; for (int j = n - 1; j > 0; j--) { const int r = rndi(j + 1); std::swap(c.perm[j], c.perm[r]); } }
                const double sl = nt * tpt(vo) * std::fabs(c.r0) * octMul(vo), L = vo.loopE - vo.loopS;
                const double barStart = lockedPos(vo) - i * sl;
                double pos = barStart + c.perm[i] * sl; pos = vo.loopS + std::fmod(std::fmod(pos - vo.loopS, L) + L, L);
                ckJump(vo, true, pos);
            }
        }
    }
}
void Controller::enterClock() {
    quantBefore = quant; setQuant(true);
    for (auto& vo : vc) {
        auto& c = vo.ck; c.r0 = vo.hr[0] != 0 ? vo.hr[0] : 1; c.half = 0; c.rotT = 0; std::fill(std::begin(c.held), std::end(c.held), false); c.nq = 0; c.nt = 0;
        eng(vo).param(TapeVoice::P::fade, 0.006);      // short jumps for slicing
        eng(vo).param(TapeVoice::P::rateSlew, ckGlideSec(vo) * 1.725);
    }
}
void Controller::leaveClock() {
    for (auto& vo : vc) {
        auto& c = vo.ck; auto& e = eng(vo);
        { StutCmd m; m.on = false; e.stut(m); } { GrainCmd g; g.on = false; e.grain(g); } e.pitch(1, 1, 0);
        const bool moved = c.half || c.pitchOn;
        c.pitchOn = false; c.pv[0] = c.pv[1] = 1; c.combo = false; c.jActive = false; c.shuffle = false; c.freezeOn = false; c.roll = false;
        std::fill(std::begin(c.held), std::end(c.held), false); c.nq = 0; c.nt = 0;
        if (moved) { c.half = 0; setRates(vo, c.r0, c.r0); }
        sendLoop(vo); sendParam(vo, PR_FADE); sendParam(vo, PR_RATESLEW);
    }
    setQuant(quantBefore);
}

// ═══════════ DELAY bus ═══════════
// 16 divisions per side (straight + CC2's odd fractions), feedback L/R with link, DJ filter, a send per lane,
// 20 snapshots. Division changes and snapshot recalls land on the next beat (JUMP or GLIDE).
const DlyDiv DLY_DIVS[NUM_DLY_DIVS] = { { 1.0 / 4, "1/16" }, { 1.0 / 3, "1/8T" }, { 1.0 / 2, "1/8" }, { 4.0 / 7, "4/7" }, { 3.0 / 5, "3/5" },
    { 2.0 / 3, "1/4T" }, { 3.0 / 4, "1/8." }, { 4.0 / 5, "4/5" }, { 1, "1/4" }, { 5.0 / 4, "5/16" }, { 4.0 / 3, "1/2T" },
    { 3.0 / 2, "1/4." }, { 7.0 / 4, "7/16" }, { 2, "1/2" }, { 3, "1/2." }, { 4, "1 BAR" } };
const char* OT_NOTES[12] = { "R", "m2", "M2", "m3", "M3", "4", "TT", "5", "m6", "M6", "m7", "M7" };

// ── OTIS (TAPE / STOCH): tape-speed re-pitch, quantized to the notes switched on in SCALE ──
double Controller::otQuant(double semi) const {
    const auto& o = dly.o; bool any = false; for (bool n : o.notes) any |= n; if (!any) return semi;
    double best = 0; bool has = false;
    for (int n = -24; n <= 24; n++) if (o.notes[((n % 12) + 12) % 12] && (!has || std::fabs(n - semi) < std::fabs(best - semi))) { best = n; has = true; }
    return best;
}
double Controller::otRate(int h) const { return (dly.o.flip[h] ? -1 : 1) * std::pow(2.0, dly.o.sp[h] / 12); }
double Controller::otLen(int h) const {
    double sec = (dly.free ? dly.ft[h] : DLY_DIVS[dly.div[h]].b * 60 / dlyBpm()) * dly.o.mul[h];
    if (dly.o.lock) sec *= std::pow(2.0, dly.o.sp[h] / 12);
    return std::min(21.0, sec);
}
void Controller::otSend() { if (!delay) return; const double len[2] = { otLen(0), otLen(1) }, rate[2] = { otRate(0), otRate(1) }; delay->otis(len, rate, dly.o.slew); }
void Controller::otSetSpeed(double raw) { auto& o = dly.o; const double q = otQuant(raw); o.raw[0] = o.raw[1] = raw; o.sp[0] = o.sp[1] = q; dly.cur = -1; otSend(); }
void Controller::otRequant() { auto& o = dly.o; for (int h = 0; h < 2; h++) o.raw[h] = o.sp[h] = otQuant(o.sp[h]); otSend(); }
void Controller::otToggleNote(int i) { if (i < 0 || i > 11) return; dly.o.notes[i] = !dly.o.notes[i]; dly.cur = -1; otRequant(); }
void Controller::otSetSemi(double n) { auto& o = dly.o; n = std::max(-24.0, std::min(24.0, n)); o.raw[0] = o.raw[1] = o.sp[0] = o.sp[1] = n; dly.cur = -1; otSend(); }
void Controller::otFlip() { const bool f = !dly.o.flip[0]; dly.o.flip[0] = dly.o.flip[1] = f; dly.cur = -1; otSend(); }
void Controller::otMul(double f) { auto& o = dly.o; const double m = std::max(1.0 / 16, std::min(16.0, o.mul[0] * f)); o.mul[0] = o.mul[1] = m; dly.cur = -1; otSend(); }
// MIDI fader: MIDI learn, then that CC drives the speed (any input, any channel). With notes on, the fader steps
// through every scale degree from −2 to +2 octaves; with none on, it is a free speed.
void Controller::midiCC(int st, int cc, int v) {
    if ((st & 0xF0) != 0xB0) return;
    auto& o = dly.o; const int ch = st & 15;
    if (o.learn >= 0) { o.hasMap = true; o.mapCh = ch; o.mapCc = cc; o.learn = -1; }
    if (o.hasMap && o.mapCh == ch && o.mapCc == cc) {
        int l[49], n = 0; for (int s2 = -24; s2 <= 24; s2++) if (o.notes[((s2 % 12) + 12) % 12]) l[n++] = s2;
        if (n) otSetSemi(l[(int)std::lround(v / 127.0 * (n - 1))]); else otSetSpeed(-24 + 48 * v / 127.0);
    }
}

// ── MIDI command sequencer ──
static int trigStep(TrigSeq& t, int n, int r) {             // next index in 0..n-1 (r = a random index)
    if (n <= 0) return -1;
    if (t.dir == 2) t.pos = r;
    else if (t.dir == 1) t.pos = t.pos <= 0 || t.pos >= n ? n - 1 : t.pos - 1;
    else t.pos = t.pos < 0 || t.pos >= n - 1 ? 0 : t.pos + 1;
    return t.pos;
}
void Controller::midiNote(int ch, bool on) {
    for (auto& vo : vc) {
        auto& t = vo.trig; if (!t.on || t.ch != ch || !vo.on) continue;
        if (mode == MODE_STOCH) {                           // STOCH: a trigger holds until the next one (note off ignored)
            if (!on) continue;
            if (clockAlive()) vo.trigPend = true; else stochTrig(vo);
            continue;
        }
        if (t.held) {                                       // release the previous command (holds follow the gate)
            if (t.heldClock) clockKey(vo.v, t.held, false); else { Action a; a.k = t.held; a.up = true; userAction(vo.v, a); }
            t.held = 0;
        }
        if (!on) continue;
        const bool ck = mode == MODE_CLOCK; const int n = ck ? NUM_CK : NUM_COMMANDS; const uint32_t ex = ck ? vo.exClock : vo.exTape;
        int allowed[16], na = 0; for (int q = 0; q < n; q++) if (!((ex >> q) & 1)) allowed[na++] = q;
        if (!na) continue;                                    // every key switched off: nothing to fire
        int i;
        if (t.dir == 2) i = allowed[rndi(na)];
        else { i = t.pos; for (int q = 0; q < n; q++) { i = t.dir == 1 ? (i <= 0 || i >= n ? n - 1 : i - 1) : (i < 0 || i >= n - 1 ? 0 : i + 1); if (!((ex >> i) & 1)) break; } }
        t.pos = i;
        const char k = ck ? CLOCK_KEYS[i] : COMMAND_KEYS[i];
        if (ck) clockKey(vo.v, k, true); else { Action a; a.k = k; a.up = false; a.seq = true; userAction(vo.v, a); }
        t.held = k; t.heldClock = ck; t.fired++;
    }
    auto& t = dtrig;
    if (on && t.on && t.ch == ch) {                          // delay: next stored snapshot (empty slots skipped)
        int used[20], n = 0; for (int i = 0; i < 20; i++) if (dly.snaps[i].used) used[n++] = i;
        if (n) {
            int j = -1; for (int q = 0; q < n; q++) if (used[q] == t.pos) j = q;   // where we are among the stored ones
            TrigSeq tmp = t; tmp.pos = j;
            if (j < 0 && t.dir != 2) {                          // the current slot was emptied: continue from its neighbour
                if (t.dir == 0) { tmp.pos = -1; for (int q = 0; q < n; q++) if (used[q] < t.pos) tmp.pos = q; }
                else { tmp.pos = n; for (int q = n - 1; q >= 0; q--) if (used[q] > t.pos) tmp.pos = q; }
            }
            const int q = trigStep(tmp, n, rndi(n));
            t.pos = used[q]; t.fired++;
            dly.pendHasSnap = true; dly.pendSnap = t.pos; dlyQueuePend();
        }
    }
}
void Controller::trigRelease(VoiceCtl& vo) {
    auto& t = vo.trig;
    if (t.held) { if (t.heldClock) clockKey(vo.v, t.held, false); else { Action a; a.k = t.held; a.up = true; doAction(vo, a); } t.held = 0; }
    vo.trigCell = -1; vo.trigPend = false;
}
void Controller::stochTrig(VoiceCtl& vo) {
    if (!vo.on) return;
    trigRelease(vo);
    // 1) the playhead: a random 1/8 (Live's grid, counted from the tape start) inside the loop
    const double e8 = tpt(vo) * PPQN / 2;
    const long long k0 = (long long)std::ceil(vo.loopS / e8 - 1e-9), k1 = (long long)std::ceil(vo.loopE / e8 - 1e-9) - 1;
    const double p = k1 >= k0 ? (double)(k0 + rndi((int)(k1 - k0 + 1))) * e8 : vo.loopS;
    eng(vo).jump(-1, p, p);
    // 2) a random TAPE command, as if pressed (holds S/E until the next trigger)
    int allowed[16], na = 0; for (int q = 0; q < NUM_COMMANDS; q++) if (!((vo.exTape >> q) & 1)) allowed[na++] = q;
    if (na) {                                                // (all keys switched off: no command, just the jump and the cell)
        const int ci = allowed[rndi(na)]; Action a; a.k = COMMAND_KEYS[ci]; a.seq = true;
        gestLog(vo, a); doAction(vo, a);
        vo.trig.held = a.k; vo.trig.heldClock = false; vo.trig.pos = ci;
    }
    vo.trig.fired++;
    // 3) a random playground cell on this lane only, held until the next trigger (holding keeps launching, stronger over time)
    const int cell = rndi(64);
    if (!vo.seq.active) { vo.seqBase[0] = vo.hr[0]; vo.seqBase[1] = vo.hr[1]; vo.hasSeqBase = true; }
    makeSequence(cell, vo, vo.seq); pg[cell].flashAt = nowMs;
    nextStep(vo);                                           // starts now (on the DIV tick when QUANT), right after the jump
    vo.trigCell = cell; vo.trigCellT0 = nowMs;
}
void Controller::trigSet(int v, int field, int val) {
    TrigSeq& t = v == 4 ? dtrig : vc[std::max(0, std::min(3, v))].trig;
    if (field == 0) {
        t.on = val != 0;
        if (!t.on && v < 4) trigRelease(vc[v]);           // switched off: let go of what it holds
    }
    else if (field == 1) t.dir = std::max(0, std::min(2, val));
    else if (field == 2) t.ch = std::max(0, std::min(15, val));
}

void Controller::dlySecs(double* out) const { for (int h = 0; h < 2; h++) out[h] = dly.free ? dly.ft[h] : DLY_DIVS[dly.div[h]].b * 60 / dlyBpm(); }
void Controller::dlySendTime(bool glide) {
    if (!delay) return;
    otSend();
    double sec[2]; dlySecs(sec); dly.sentSec[0] = sec[0]; dly.sentSec[1] = sec[1];
    delay->time(sec, glide ? 60 / dlyBpm() : 0);
}
void Controller::dlySendFb() {
    if (!delay) return; double f[2];
    for (int h = 0; h < 2; h++) f[h] = dly.fbHeld[h] ? (dly.fb[h] > 0 ? 0 : 1) : dly.fb[h];
    delay->fb(f[0], f[1]);
}
void Controller::pushAll() {
    for (auto& vo : vc) {
        for (int p = 0; p < NUM_PARAMS; p++) sendParam(vo, p);
        sendLoop(vo); setRates(vo, vo.hr[0], vo.hr[1]);
        eng(vo).param(TapeVoice::P::envOn, vo.envOn);
        if (mode == MODE_CLOCK) { eng(vo).param(TapeVoice::P::fade, 0.006); eng(vo).param(TapeVoice::P::rateSlew, ckGlideSec(vo) * 1.725); }
        eng(vo).param(TapeVoice::P::sharp, mode == MODE_CLOCK ? 1 : 0);
    }
    dlySendAll();
}
void Controller::dlySendAll() {
    if (!delay) return;
    delay->engine(otOn()); otSend(); dlySendTime(false); dlySendFb(); delay->filter(dly.flt);
}
// things that land on the next beat: division changes and snapshot recalls
void Controller::dlyQueuePend() { dly.pend = true; if (!clockOn()) dlyApplyPending(); }
void Controller::dlyApplyPending() {
    if (!dly.pend) return; dly.pend = false;
    const bool fromG = dly.pendFromGesture; dly.pendFromGesture = false;
    if (dly.pendHasSnap) {
        dly.pendHasSnap = false;
        const DlySnap& sn = dly.snaps[dly.pendSnap];
        if (sn.used) {
            for (int h = 0; h < 2; h++) { dly.div[h] = sn.div[h]; dly.fb[h] = sn.fb[h]; dly.ft[h] = sn.ft[h]; }
            dly.link = sn.link; dly.fbOff = sn.fb[1] - sn.fb[0]; dly.flt = sn.flt; for (int v = 0; v < 4; v++) dly.sends[v] = sn.sends[v];
            dly.free = sn.free; const int learn = dly.o.learn; const bool hm = dly.o.hasMap; const int mc = dly.o.mapCh, mcc = dly.o.mapCc;
            dly.o = sn.o; dly.o.learn = learn; dly.o.hasMap = hm; dly.o.mapCh = mc; dly.o.mapCc = mcc;   // the MIDI mapping is not part of a snapshot
            dly.cur = dly.pendSnap; dlySendAll(); dlySendTime(dly.glide);
            if (dly.gs.rec && !fromG && dly.gs.nev < (int)dly.gs.ev.size()) { DlyGestEv e{}; e.t = tick - dly.gs.startT; e.kind = 0; e.slot = dly.pendSnap; dly.gs.ev[(size_t)dly.gs.nev++] = e; }
        } else return;
    }
    if (dly.pendHasDiv[0] || dly.pendHasDiv[1]) {
        for (int h = 0; h < 2; h++) if (dly.pendHasDiv[h]) { dly.div[h] = dly.pendDiv[h]; dly.pendHasDiv[h] = false; }
        dlySendTime(dly.glide);
        if (dly.gs.rec && !fromG && dly.gs.nev < (int)dly.gs.ev.size()) { DlyGestEv e{}; e.t = tick - dly.gs.startT; e.kind = 1; e.div[0] = dly.div[0]; e.div[1] = dly.div[1]; dly.gs.ev[(size_t)dly.gs.nev++] = e; }
    }
}
void Controller::dlySetDiv(int h, int i) {
    if (h < 0 || h > 1 || i < 0 || i >= NUM_DLY_DIVS) return;
    dly.pendHasDiv[h] = true; dly.pendDiv[h] = i; dlyQueuePend();
}
// linked: the other side follows and keeps the gap it had when LINK was switched on (e.g. L 40 / R 70 stays 30 apart)
void Controller::dlySetFb(int h, double v) {
    v = std::max(0.0, std::min(1.0, v)); dly.fb[h] = v;
    if (dly.link) dly.fb[1 - h] = std::max(0.0, std::min(1.0, v + (h == 0 ? dly.fbOff : -dly.fbOff)));
    dly.cur = -1; dlySendFb();
}
void Controller::dlyToggleLink() { dly.link = !dly.link; if (dly.link) dly.fbOff = dly.fb[1] - dly.fb[0]; }
void Controller::dlyFbJump(int h, bool on) { dly.fbHeld[h] = on; if (dly.link) dly.fbHeld[1 - h] = on; dlySendFb(); }
void Controller::dlySetFilter(double v) { dly.flt = std::fabs(v) < 0.04 ? 0 : std::max(-1.0, std::min(1.0, v)); dly.cur = -1; if (delay) delay->filter(dly.flt); }
void Controller::dlySetFree(bool on) { dly.free = on; dly.cur = -1; dly.pend = false; dly.pendHasSnap = dly.pendHasDiv[0] = dly.pendHasDiv[1] = false; dlySendTime(dly.glide); }
// immediate; JUMP = crossfade (no pitch change), GLIDE = tape slide. Crossfades are spaced ≥ 45 ms while dragging.
void Controller::dlySetFreeTime(int h, double sec, bool fromGesture) {
    dly.ft[h] = std::max(0.0005, std::min(4.0, sec)); if (!fromGesture) dly.cur = -1;
    if (dly.gs.rec && !fromGesture && dly.gs.nev < (int)dly.gs.ev.size()) { DlyGestEv e{}; e.t = tick - dly.gs.startT; e.kind = 2; e.ft[0] = dly.ft[0]; e.ft[1] = dly.ft[1]; dly.gs.ev[(size_t)dly.gs.nev++] = e; }
    if (!delay || !dly.free) return;
    dly.ftPending = true; dlyUpdate();
}
void Controller::dlyStore(int i) {
    DlySnap& sn = dly.snaps[i]; sn.used = true;
    for (int h = 0; h < 2; h++) { sn.div[h] = dly.div[h]; sn.fb[h] = dly.fb[h]; sn.ft[h] = dly.ft[h]; }
    sn.link = dly.link; sn.flt = dly.flt; for (int v = 0; v < 4; v++) sn.sends[v] = dly.sends[v]; sn.free = dly.free; sn.o = dly.o;
    dly.cur = i;
}
// snapshot key: tap = recall (next beat), hold 0.6 s = store
void Controller::dlySnapDown(int i) { if (i < 0 || i >= 20) return; dly.snapHeld = i; dly.snapAt = nowMs + 600; }
void Controller::dlySnapUp(int i) {
    if (dly.snapHeld != i) return; dly.snapHeld = -1;
    if (dly.snaps[i].used) { dly.pendHasSnap = true; dly.pendSnap = i; dlyQueuePend(); }
}
void Controller::dlyUpdate() {
    if (dly.snapHeld >= 0 && nowMs >= dly.snapAt) { dlyStore(dly.snapHeld); dly.flashStore = dly.snapHeld; dly.flashStoreAt = nowMs; dly.snapHeld = -1; }
    if (dly.ftPending && nowMs - dly.ftLast >= 45) {
        dly.ftPending = false; dly.ftLast = nowMs;
        if (delay && dly.free) { dly.sentSec[0] = dly.ft[0]; dly.sentSec[1] = dly.ft[1]; delay->time(dly.ft, dly.glide ? 0.15 : 0); otSend(); }
    }
}
// snapshot gestures: recorded recalls / division and free-time changes on the clock, length = whole bars, loops
void Controller::dlyGRec() {
    auto& g = dly.gs;
    if (!g.rec) { g.rec = true; g.play = false; g.nev = 0; g.startT = (int)std::ceil((double)tick / BAR) * BAR; }
    else {
        g.rec = false; g.lenT = std::max(BAR, (int)std::lround((double)(tick - g.startT) / BAR) * BAR);
        int n = 0; for (int i = 0; i < g.nev; i++) if (g.ev[(size_t)i].t >= 0 && g.ev[(size_t)i].t < g.lenT) g.ev[(size_t)n++] = g.ev[(size_t)i]; g.nev = n;
        if (g.nev) { g.play = true; g.playStart = (int)std::ceil((double)tick / BAR) * BAR; }
    }
}
void Controller::dlyGCycle() { auto& g = dly.gs; if (g.rec) dlyGRec(); else if (g.play) g.play = false; else dlyGRec(); }
void Controller::dlyGPlay() { auto& g = dly.gs; if (!g.nev || g.rec) return; g.play = !g.play; if (g.play) g.playStart = (int)std::ceil((double)tick / BAR) * BAR; }
void Controller::dlyTick(int t) {
    if (t % PPQN == 0) dlyApplyPending();
    auto& g = dly.gs;
    if (g.play && g.lenT && t >= g.playStart) {
        const int ph = (t - g.playStart) % g.lenT;
        for (int i = 0; i < g.nev; i++) { const auto& e = g.ev[(size_t)i]; if (e.t != ph) continue;
            if (e.kind == 0) { dly.pend = true; dly.pendHasSnap = true; dly.pendSnap = e.slot; dly.pendFromGesture = true; dlyApplyPending(); }
            else if (e.kind == 1) { dly.pend = true; dly.pendHasDiv[0] = dly.pendHasDiv[1] = true; dly.pendDiv[0] = e.div[0]; dly.pendDiv[1] = e.div[1]; dly.pendFromGesture = true; dlyApplyPending(); }
            else { dly.ft[0] = e.ft[0]; dly.ft[1] = e.ft[1]; dlySetFreeTime(0, e.ft[0], true); } }
    }
    // follow tempo changes: re-time (gently) once a bar if the tempo has moved
    if (t % BAR == 0 && delay && !dly.free) {
        double sec[2]; dlySecs(sec);
        if (std::fabs(sec[0] - dly.sentSec[0]) > 0.004 * sec[0] || std::fabs(sec[1] - dly.sentSec[1]) > 0.004 * sec[1]) {
            dly.sentSec[0] = sec[0]; dly.sentSec[1] = sec[1]; delay->time(sec, 0.25); otSend(); }
    }
}

// ═══════════ GRID ═══════════
// TAPE / CLOCK: two rows per lane. TAPE row 1 = commands, row 2 = PLAY REC CLR G·REC G·PLAY ENV + 10 rate keys.
// CLOCK row 1 = the 13 CLOCK keys, row 2 = PLAY REC CLR G·REC G·PLAY ENV + note values, DOT, TRI; key (15,0) → page 2.
// STOCH: left half = lanes (ARM + 5-key PRESSURE / PLAY REC CLR), right half = the 8×8 playground.
void Controller::gridKey(int x, int y, bool down) {
    if (x < 0 || x > 15 || y < 0 || y > 7) return;
    if (mode == MODE_STOCH) { stochGridKey(x, y, down); return; }
    const int v = y >> 1; VoiceCtl& vo = vc[v];
    if (mode == MODE_CLOCK && dlyPage) { delayGridKey(x, y, down); return; }
    if (mode == MODE_CLOCK && x == 15 && y == 0) { if (down) dlyPage = true; return; }   // → delay page
    if (!vo.on && down) return;                                                           // lane off
    if (mode == MODE_CLOCK) {
        if ((y & 1) == 0) { if (x < NUM_CK) clockKey(v, CLOCK_KEYS[x], down); return; }
        if (x >= 6 && x <= 13) { if (down) ckNote(v, x - 6); return; }
        if (x >= 14) return;
    }
    if ((y & 1) == 0) {
        if (x < NUM_COMMANDS) { const char k = COMMAND_KEYS[x];
            if (down || k == 'S' || k == 'E') { Action a; a.k = k; a.up = !down; userAction(v, a); } }
        return;
    }
    if (x == 2) { if (down) clearDown(v); else clearUp(v); return; }
    if (x == 1) { if (down) recDown(v); else recUp(v); return; }
    if (!down) return;
    if (x == 0) togglePlay(v);
    else if (x == 3) toggleGestRec(v);
    else if (x == 4) toggleGestPlay(v);
    else if (x == 5) toggleEnv(v);
    else if (x >= 6) { Action a; a.k = 0; a.r = x - 6; userAction(v, a); }
}
void Controller::stochGridKey(int x, int y, bool down) {
    if (x >= 8) { pgKey(y * 8 + (x - 8), down); return; }
    const int v = y >> 1; if (!vc[v].on && down) return;
    if ((y & 1) == 0) {
        if (!down) return;
        if (x == 0) toggleArm(v); else if (x >= 1 && x <= 5) setPressure(v, x - 1);
        return;
    }
    if (x == 2) { if (down) clearDown(v); else clearUp(v); return; }
    if (x == 1) { if (down) recDown(v); else recUp(v); return; }
    if (!down) return;
    if (x == 0) togglePlay(v);
}
void Controller::delayGridKey(int x, int y, bool down) {
    if (!down) return;
    if (y == 0 || y == 1) { if (dly.free) dlySetFreeTime(y, 0.0005 * std::pow(8000.0, x / 15.0)); else dlySetDiv(y, x); }
    else if (y == 7 && x == 0) dlyGCycle();
    else if (y == 7 && x == 15) dlyPage = false;
}
static int recLv(const VoiceCtl& vo, double now) {
    if (vo.thrArmed) return ((long long)(now / 500)) % 2 ? 15 : 2;
    if (vo.recArm != ARM_NONE) return ((long long)(now / 150)) % 2 ? 15 : 4;
    return vo.rec ? 15 : 3;
}
void Controller::tapeLEDs(uint8_t* L) const {
    for (const auto& vo : vc) {
        const int a = vo.v * 32, b = a + 16;
        for (int i = 0; i < NUM_COMMANDS; i++) L[a + i] = (uint8_t)std::max(3, flashLv(vo.flashAt[i]));
        if (vo.micro) L[a + 9] = 15;                   // M (the browser's index 10 was off by one after $ moved; M is key 9)
        L[b] = vo.playing ? 12 : 3; L[b + 1] = (uint8_t)recLv(vo, nowMs); L[b + 2] = vo.clearAt >= 0 ? 15 : 2;
        L[b + 3] = vo.gs.rec ? 15 : 2; L[b + 4] = vo.gs.play ? 12 : (vo.gs.nev ? 4 : 1);
        const double env = voices[vo.v] ? voices[vo.v]->status.env : -1;
        L[b + 5] = vo.envOn ? (uint8_t)(3 + std::lround(std::max(0.0, env) * 12)) : 2;
        for (int i = 0; i < NUM_RATES; i++) L[b + 6 + i] = RATES[i] == 1 ? 2 : 1;
        for (int i = 0; i < NUM_RATES; i++) if (RATES[i] == vo.hr[1]) L[b + 6 + i] = 8;   // R head
        for (int i = 0; i < NUM_RATES; i++) if (RATES[i] == vo.hr[0]) L[b + 6 + i] = 15;  // L head
    }
}
void Controller::clockLEDs(uint8_t* L) const {
    for (const auto& vo : vc) {
        const auto& c = vo.ck; const int a = vo.v * 32, b = a + 16;
        for (int i = 0; i < NUM_CK; i++) {
            const char k = CLOCK_KEYS[i]; int lv = std::max(3, flashLv(vo.ckFlashAt[i]));
            if (isHold(k) && c.held[(int)k]) lv = 15;
            if (k == 'H') { static const int H[3] = { 3, 9, 15 }; lv = H[c.half]; }
            if (k == 'I' && c.pitchOn) lv = 12;
            if (k == 'X' && c.shuffle) lv = 12;
            if (k == 'G') { static const int G[3] = { 3, 8, 14 }; lv = G[c.glide]; }
            L[a + i] = (uint8_t)lv;
        }
        L[b] = vo.playing ? 12 : 3; L[b + 1] = (uint8_t)recLv(vo, nowMs); L[b + 2] = vo.clearAt >= 0 ? 15 : 2;
        L[b + 3] = vo.gs.rec ? 15 : 2; L[b + 4] = vo.gs.play ? 12 : (vo.gs.nev ? 4 : 1);
        const double env = voices[vo.v] ? voices[vo.v]->status.env : -1;
        L[b + 5] = vo.envOn ? (uint8_t)(3 + std::lround(std::max(0.0, env) * 12)) : 2;
        for (int i = 0; i < 6; i++) L[b + 6 + i] = i == c.nv ? 15 : 3;
        L[b + 12] = c.dot ? 12 : 2; L[b + 13] = c.tri ? 12 : 2;
    }
}
void Controller::delayLEDs(uint8_t* L) const {   // page 2: L / R divisions (or free time), gesture key, back key
    const bool blink = ((long long)(nowMs / 150)) % 2;
    for (int h = 0; h < 2; h++) for (int x = 0; x < 16; x++) {
        if (dly.free) { const int p = (int)std::lround(std::log(dly.ft[h] / 0.0005) / std::log(8000.0) * 15); L[h * 16 + x] = x == p ? 15 : x < p ? 6 : 1; }
        else L[h * 16 + x] = dly.div[h] == x ? 15 : (dly.pend && dly.pendHasDiv[h] && dly.pendDiv[h] == x) ? (blink ? 12 : 4) : 2;
    }
    L[112] = dly.gs.rec ? (blink ? 15 : 5) : dly.gs.play ? 12 : (dly.gs.nev ? 4 : 2);
    L[127] = 9;
}
void Controller::stochLEDs(uint8_t* L) const {
    for (const auto& vo : vc) {
        const int a = vo.v * 32, b = a + 16;
        L[a] = vo.armed ? 12 : 2;
        for (int i = 0; i < 5; i++) L[a + 1 + i] = i <= vo.pressure ? (uint8_t)(4 + i * 2) : 1;
        if (vo.seq.active) L[a + 7] = (uint8_t)(6 + std::lround(6 * std::fabs(std::sin(nowMs / 120))));   // voice busy
        L[b] = vo.playing ? 12 : 3; L[b + 1] = (uint8_t)recLv(vo, nowMs); L[b + 2] = vo.clearAt >= 0 ? 15 : 2;
    }
    for (int c = 0; c < 64; c++) {
        const int x = 8 + c % 8, y = c / 8; const PgCell& p = pg[c]; int lv = 2;
        if (p.latched) lv = 11 + (int)std::lround(4 * std::fabs(std::sin(nowMs / 250)));
        else if (p.held) lv = 7 + (int)std::lround(8 * std::min(1.0, 0.3 + (nowMs - p.t0) / 2500));
        else if (p.fading) lv = std::max(2, (int)std::lround(10 * p.fs * (1 - (nowMs - p.ft0) / 3000)));
        lv = std::max(lv, (int)std::lround(cellFlash(c) * 15));
        L[y * 16 + x] = (uint8_t)std::min(15, lv);
    }
}
void Controller::gridLEDs(uint8_t* L) const {
    std::fill(L, L + 128, (uint8_t)0);
    if (mode == MODE_STOCH) stochLEDs(L);
    else if (mode == MODE_CLOCK) { if (dlyPage) delayLEDs(L); else { clockLEDs(L); L[15] = 9; } }
    else tapeLEDs(L);
    if (mode == MODE_CLOCK && dlyPage) return;
    for (int v = 0; v < NV; v++) if (!vc[v].on)                  // lane off: its two rows dark (STOCH: left half only)
        for (int y = 2 * v; y < 2 * v + 2; y++) for (int x = 0; x < (mode == MODE_STOCH ? 8 : 16); x++)
            if (!(mode == MODE_CLOCK && x == 15 && y == 0)) L[y * 16 + x] = 0;
}

} // namespace bxl
