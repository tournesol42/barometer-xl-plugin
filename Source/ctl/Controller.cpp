// Barometer XL — controller (see Controller.h). Function names and logic follow the browser main thread.
#include "Controller.h"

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

Controller::Controller(double s) : sr(s) {
    for (int v = 0; v < NV; v++) { vc[v].v = v; for (int p = 0; p < NUM_PARAMS; p++) vc[v].params[p] = PARAMS[p].def; }
}
void Controller::attach(TapeVoice* const* vs) {
    for (int v = 0; v < NV; v++) voices[v] = vs[v];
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
void Controller::setRates(VoiceCtl& vo, double l, double r) { vo.hr[0] = l; vo.hr[1] = r; eng(vo).setRate(-1, l, r); }
void Controller::setPlaying(VoiceCtl& vo, bool on) { vo.playing = on; eng(vo).param(TapeVoice::P::playing, on); }

// ───────── actions ─────────
// User actions are quantized in QUANT mode; gesture playback calls doAction directly (already on the grid).
void Controller::userAction(int v, Action a) {
    VoiceCtl& vo = vc[v];
    if (clockAlive()) { if (vo.nq < (int)vo.queue.size()) vo.queue[(size_t)vo.nq++] = a; return; }   // fired on the next DIV tick
    gestLog(vo, a);
    doAction(vo, a);
}
void Controller::doAction(VoiceCtl& vo, const Action& a) { if (a.k) runCommand(vo, a.k, a.up); else rateKey(vo, a.r); }

void Controller::runCommand(VoiceCtl& vo, char k, bool up) {
    if (up) {
        if (k == 'S' && vo.stut) { vo.stut = false; vo.stutE = false; StutCmd m; m.on = false; eng(vo).stut(m); }   // S released
        if (k == 'E' && vo.stutE) { vo.stutE = false; eng(vo).stutEnv(true); }                                    // E released
        return;
    }
    for (int i = 0; i < NUM_COMMANDS; i++) if (COMMAND_KEYS[i] == k) vo.flash[i]++;
    const double ls = vo.loopS, le = vo.loopE;
    switch (k) {
        case 'F': vo.bpos = 3; setRates(vo, 1, 1); break;
        case 'R': vo.bpos = 3; setRates(vo, -1, -1); break;
        case '+': case '-': {
            vo.bpos = std::max(0, std::min(4, vo.bpos + (k == '+' ? 1 : -1)));
            const double sg = vo.hr[0] < 0 ? -1 : 1;
            setRates(vo, sg * BRATES[vo.bpos], sg * BRATES[vo.bpos]);
            break; }
        case '!': { const double a = BRATES[rndi(5)]; setRates(vo, a, BRATES[rndi(5)]); break; }
        case '1': eng(vo).jump(-1, ls, ls); break;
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

void Controller::togglePlay(int v) { setPlaying(vc[v], !vc[v].playing); }
void Controller::setRec(VoiceCtl& vo, bool on) { vo.rec = on; if (on) vo.tapeEmpty = false; eng(vo).param(TapeVoice::P::rec, on); }
// FREE: REC toggles immediately. QUANT (clock running): punch in/out on the next bar line; pressing again while
// armed cancels. The first take on an empty tape sets the loop to its length in (nearest) whole bars.
void Controller::toggleRec(VoiceCtl& vo) {
    if (clockAlive()) {
        if (vo.rec && vo.firstTake && vo.recArm == ARM_NONE) {
            const int t = tick, bars = std::max(1, (int)std::lround((double)(t - vo.takeStartT) / BAR)), end = vo.takeStartT + bars * BAR;
            if (end <= t) finishTake(vo, t);
            else { vo.recArm = ARM_STOP; vo.hasStopAt = true; vo.stopAtT = end; }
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
    VoiceCtl& vo = vc[v];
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
    if (vo.thrFirst) { vo.firstTake = true; vo.takeRate = std::fabs(vo.hr[0]); vo.takeStartMs = nowMs - pre * 1000; vo.takeStartT = tick; }
    vo.thrFirst = false;
}
void Controller::barRec(VoiceCtl& vo, int t) {   // on every bar line
    if (vo.recArm == ARM_NONE || vo.hasStopAt) return;
    if (vo.recArm == ARM_START) {
        vo.firstTake = vo.tapeEmpty;
        if (vo.firstTake) {
            if (vo.hr[0] < 0 || vo.hr[1] < 0) setRates(vo, std::fabs(vo.hr[0]), std::fabs(vo.hr[1]));
            vo.takeRate = std::fabs(vo.hr[0]);
            setLoop(vo.v, 0, MAX_LOOP);
            eng(vo).reset(0, 0);
            if (!vo.playing) setPlaying(vo, true);
            vo.takeStartMs = nowMs; vo.takeStartT = t;
        }
        setRec(vo, true);
    } else finishTake(vo, t);
    vo.recArm = ARM_NONE;
}
void Controller::finishTake(VoiceCtl& vo, int t) {
    setRec(vo, false);
    if (!vo.firstTake) return;
    vo.firstTake = false;
    const int ticks = std::max(1, t - vo.takeStartT);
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
void Controller::cycleDiv(int v, int d) { VoiceCtl& vo = vc[v]; vo.div = (vo.div + d + 6) % 6; }
void Controller::setQuant(bool on) { quant = on; }

// ───────── gestures ─────────
// FREE: events timed in ms, loop length = time between G·REC on and off.
// QUANT: events stored in clock ticks on the voice's DIV grid, loop length rounded to whole bars (4/4).
void Controller::gestLog(VoiceCtl& vo, const Action& a, int tickNow) {
    Gest& g = vo.gs;
    if (!g.rec || g.nev >= (int)g.ev.size()) return;
    GestEv e; e.a = a;
    if (g.quant) e.tk = std::max(0, (tickNow < 0 ? tick : tickNow) - g.startT);
    else e.t = nowMs - g.t0;
    g.ev[(size_t)g.nev++] = e;
}
void Controller::toggleGestRec(int v) {
    VoiceCtl& vo = vc[v]; Gest& g = vo.gs;
    if (!g.rec) {
        g.rec = true; g.play = false; g.nev = 0;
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
    for (auto& vo : vc) {
        if (vo.recHoldAt >= 0 && nowMs >= vo.recHoldAt) { vo.recHoldAt = -1; armThr(vo); }
        if (vo.clearAt >= 0 && nowMs >= vo.clearAt) { vo.clearAt = -1; clearTape(vo.v); }
        // FREE-mode gesture playback (ms)
        Gest& g = vo.gs;
        if (!g.play || g.quant || g.len <= 0) continue;
        const double pos = std::fmod(nowMs - g.start, g.len);
        if (pos >= g.last) { for (int i = 0; i < g.nev; i++) { const auto& e = g.ev[(size_t)i]; if (e.t >= g.last && e.t < pos) doAction(vo, e.a); } }
        else { for (int i = 0; i < g.nev; i++) { const auto& e = g.ev[(size_t)i]; if (e.t >= g.last || e.t < pos) doAction(vo, e.a); } }
        g.last = pos;
    }
}
// As in the browser, `tick` is the NEXT tick to come between clock ticks (S.tick++ after processing).
void Controller::clockTick(int t) {
    tick = t;
    if (!hostPlaying) { tick = t + 1; return; }
    if (t % BAR == 0) for (auto& vo : vc) barRec(vo, t);
    for (auto& vo : vc) if (vo.hasStopAt && t >= vo.stopAtT) { vo.hasStopAt = false; vo.recArm = ARM_NONE; finishTake(vo, t); }
    // (session 3–5: stochTick, clockModeTick, dlyTick)
    for (auto& vo : vc) {
        if (vo.nq && t % DIVS[vo.div].t == 0) {
            const int n = vo.nq; vo.nq = 0;
            for (int i = 0; i < n; i++) { const Action a = vo.queue[(size_t)i]; gestLog(vo, a, t); doAction(vo, a); }
        }
        Gest& g = vo.gs;
        if (g.play && g.quant && g.lenT && t >= g.startT) {
            const int pos = (t - g.startT) % g.lenT;
            for (int i = 0; i < g.nev; i++) if (g.ev[(size_t)i].tk == pos) doAction(vo, g.ev[(size_t)i].a);
        }
    }
    tick = t + 1;
}

} // namespace bxl
