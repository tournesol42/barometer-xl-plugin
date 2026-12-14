// Barometer XL — controller (C++ port of the browser main thread's voice logic).
// Runs on the audio thread, between engine chunks, so it keeps working with the plugin window closed.
// Session 2 scope: voice params, tape commands (F R + − ! $ 1 P L M S E), rate keys, play/rec (FREE + QUANT
// bar punch-in/out, first take sets the loop to whole bars), threshold recording (hold REC 2 s), envelope,
// clear (hold 1 s), DIV, gestures (FREE in ms, QUANT in clock ticks), host transport start/stop.
#pragma once
#include "../dsp/TapeVoice.h"
#include "../dsp/DelayEngine.h"
#include <array>
#include <cstdint>

namespace bxl {

constexpr int NV = 4;
constexpr int PPQN = 24, BAR = 96;
constexpr double MAX_LOOP = 64;
constexpr int NUM_RATES = 10;
extern const double RATES[NUM_RATES];
extern const double BRATES[5];
struct Div { const char* n; int t; };
extern const Div DIVS[6];
constexpr int NUM_COMMANDS = 12;
extern const char COMMAND_KEYS[NUM_COMMANDS];       // F R + - ! $ 1 P L M S E

enum ParamId { PR_VOLUME, PR_RECLEVEL, PR_PRE, PR_FILTER, PR_PANL, PR_PANR, PR_QUALITY, PR_RATESLEW, PR_FADE, PR_ENVTHR, PR_ENVATK, PR_ENVREL, NUM_PARAMS };
struct ParamDef { const char* id; double min, max, def; };
extern const ParamDef PARAMS[NUM_PARAMS];

// an "action": a command key (k != 0, up = key released) or a rate index (k == 0)
struct Action { char k = 0; bool up = false; int r = 0; bool seq = false; double ls = 0, le = 0; };   // seq: fired by the MIDI sequencer (M / L time out)
constexpr char LOOP_K = 1;   // an action that sets the loop brackets (ls, le in tape seconds): bracket drags recorded by G·REC

struct GestEv { Action a; double t = 0; int tk = 0; bool skip1 = false; };   // skip1: just overdubbed (it was played live) — skip its next pass once
struct Gest {
    bool rec = false, play = false, quant = false, dub = false;   // dub: G·REC pressed while playing → add to the loop
    std::array<GestEv, 4096> ev; int nev = 0;
    double len = 0, t0 = 0, start = 0, last = 0; int lenT = 0, startT = 0;
};

enum RecArm { ARM_NONE, ARM_START, ARM_STOP };
enum Mode { MODE_TAPE, MODE_STOCH, MODE_CLOCK };

// ── STOCHASTIC playground ──
enum StepType { ST_HALF, ST_SLOW, ST_RATE, ST_REVRATE, ST_REV, ST_START, ST_JUMP, ST_LOOP, ST_MICRO, ST_STUTTER, ST_SHARDS,
                ST_RES, ST_GHOST, ST_CLOUD, ST_BUZZ, ST_LINK, ST_HOLD, ST_HOLDENV, ST_PAN, NUM_STEP_TYPES };
extern const char* STEP_NAMES[NUM_STEP_TYPES];
constexpr int NUM_PRESSURE = 5;
extern const double PRESSURE[NUM_PRESSURE];
struct CellVariant { int n = 0; StepType t[3]; };
struct Step { StepType type; double sec = 0, dur = 0; int ticks = 0; };
struct Sequence { bool active = false; int cell = 0; Step steps[3]; int n = 0, i = -1; bool quant = false, pending = true; double until = 0; int left = 0; };
// ── CLOCK mode ──
constexpr int NUM_CK = 13;
extern const char CLOCK_KEYS[NUM_CK];                 // 1 J B S E H I T V O X Z G
extern const char* CLOCK_NAMES[NUM_CK];
extern const char* NOTE_NAMES[6];
enum CkFn { CK_J_RETURN, CK_V_RETURN, CK_O_SHRINK, CK_Z_SCAN, CK_COMBO };
struct CkTimer { bool byTick = true; int t = 0; double ms = 0; CkFn fn; };
struct CkState {
    int nv = 2; bool dot = false, tri = false; int half = 0; bool pitchOn = false; int pair = -1; double pv[2] = { 1, 1 };
    double rotT = 0; int glide = 0; bool shuffle = false; bool held[128] = {};
    std::array<CkTimer, 32> timers; int nt = 0;
    std::array<std::pair<char, bool>, 32> q; int nq = 0;
    uint32_t flash[NUM_CK] = {}; int qi = 3; double r0 = 1; int perm[32]; int permN = 0; bool freezeOn = false;   // qi 3 = 1/8 (Tommy's default)
    bool jActive = false, combo = false; bool roll = false; double rollA = 0, rollLen = 0; int rollStage = 0;
};
// ── DELAY bus ──
constexpr int NUM_DLY_DIVS = 16;
struct DlyDiv { double b; const char* n; };
extern const DlyDiv DLY_DIVS[NUM_DLY_DIVS];
extern const char* OT_NOTES[12];
struct OtisState { double sp[2] = { 0, 0 }, raw[2] = { 0, 0 }; bool flip[2] = { false, false }; double mul[2] = { 1, 1 }; bool lock = false; double slew = 0.1; bool notes[12]; int learn = -1; bool hasMap = false; int mapCh = 0, mapCc = 0; };
struct DlySnap { bool used = false; int div[2]; double fb[2]; bool link; double flt; double sends[4]; bool free; double ft[2]; OtisState o; };
struct DlyGestEv { int t; int kind; int slot; int div[2]; double ft[2]; };   // kind 0 = snapshot, 1 = divisions, 2 = free times
struct DlyState {
    int div[2] = { 8, 8 }; double fb[2] = { 0.4, 0.4 }; bool link = true; double fbOff = 0; double flt = 0; double sends[4] = { 0, 0, 0, 0 };
    bool glide = false; DlySnap snaps[20]; int cur = -1;
    bool pend = false; bool pendHasSnap = false; int pendSnap = 0; bool pendHasDiv[2] = { false, false }; int pendDiv[2] = { 0, 0 }; bool pendFromGesture = false;
    double sentSec[2] = { 0, 0 }; bool fbHeld[2] = { false, false }; bool free = false; double ft[2] = { 0.25, 0.25 };
    double ftLast = -1e9; bool ftPending = false;
    int snapHeld = -1; double snapAt = 0; int flashStore = -1; double flashStoreAt = -1e9;
    struct { bool rec = false, play = false; std::array<DlyGestEv, 256> ev; int nev = 0; int startT = 0, lenT = 0, playStart = 0; } gs;
    OtisState o;
    DlyState() { for (bool& n : o.notes) n = true; }
};
// MIDI command sequencer: each note on the chosen channel fires the next command (lane) or stored snapshot (delay)
struct TrigSeq { bool on = false; int dir = 0; /* 0 forward, 1 backward, 2 random */ int ch = 0; /* 0–15 */ int pos = -1; char held = 0; bool heldClock = false; uint32_t fired = 0; };
struct SeqTmp { bool micro = false, grain = false, res = false, ghost = false, stut = false, loop = false; };

struct VoiceCtl {
    int v = 0;
    double params[NUM_PARAMS];
    double loopS = 0, loopE = 8;
    bool playing = false, rec = false, envOn = false;
    int bpos = 3; double hr[2] = { 1, 1 };
    bool micro = false; double microSize = 0; bool stut = false, stutE = false;
    uint32_t flash[NUM_COMMANDS] = {};              // press counters (the UI flashes a key when its count changes)
    double flashAt[NUM_COMMANDS];                  // last press (ms) for the grid's decaying flash
    double ckFlashAt[13];
    int div = 1;
    std::array<Action, 64> queue; int nq = 0;
    double home[2] = { 0, 8 }; int homeBars = 0;
    bool tapeEmpty = true; RecArm recArm = ARM_NONE; bool firstTake = false; int loopBars = 0;
    double takeRate = 1, takeStartMs = 0; int takeStartT = 0; bool hasStopAt = false; int stopAtT = 0;
    int takeTicks = 0;   // clock ticks played since the first take started: counted, so Live's loop brace or a jump back cannot stop the take from ending
    bool thrArmed = false, thrFirst = false;
    double recHoldAt = -1, clearAt = -1;            // pending hold timers (ms clock), −1 = none
    Gest gs;
    // STOCHASTIC
    bool trigPend = false; int trigCell = -1; double trigCellT0 = 0;   // STOCH sequencer: trigger waiting for the DIV tick; its held cell
    double panPos = 0, panSpread = 0.5;               // the PAN fader: both heads around panPos, ±panSpread (the old L/R pan, kept)
    double lastLoopLog = -1e9; bool loopPend = false; double pendLS = 0, pendLE = 0;   // G·REC bracket moves, ≤ 50 per second
    bool ckLP = false; double ckLS = 0, ckLE = 0;     // CLOCK: a loop move waiting for the lane's Q tick
    double microOffAt = -1, loopBackAt = -1;          // sequencer-fired M / L: when they end (ms), -1 = no timer
    uint32_t exTape = 0, exClock = 0;                 // Shift+click: command keys switched off on this lane (bit = index in COMMAND_KEYS / CLOCK_KEYS)
    int oct = 0;                                      // OCT −2…+2: every speed on the lane ×2^oct (all modes)
    bool on = true;                                   // lane on (off = bypassed: hidden, not processed, tape kept)
    bool armed = true; int pressure = 2; Sequence seq; SeqTmp seqTmp; double seqBase[2] = { 1, 1 }; bool hasSeqBase = false;
    CkState ck;
    TrigSeq trig;
};
struct PgCell { bool held = false, latched = false, fading = false; double t0 = 0, ft0 = 0, fs = 0; double flashAt = -1e9; };

class Controller {
public:
    explicit Controller(double sr, uint64_t seed = 0);   // seed 0 = from the clock (a new session each load, as in the browser)
    static inline uint64_t testSeed = 0;                   // tests: force a fixed seed
    void attach(TapeVoice* const* voices, DelayEngine* delay);   // the engine (owned by the processor)

    // ---- from the UI / grid (already dequeued onto the audio thread) ----
    void userAction(int v, Action a);
    void togglePlay(int v);
    void laneOn(int v, bool on);
    void setOct(int v, int oct);
    void toggleEx(int v, bool clock, int idx);
    void setPan(int v, double pos);
    double tapeLenSec(int v) const { return voices[v] ? voices[v]->written() / sr : 0; }   // recorded part of the tape
    double loopArea(int v) const { const auto& vo = vc[v]; return std::max({ tapeLenSec(v), vo.home[1], vo.loopE }); }   // host loop parameters are % of this: never 0, also on an empty tape                 // PAN fader −1 (L) … 0 (C) … +1 (R)
    void userSetLoop(int v, double s, double e);
    void ckLoop(VoiceCtl& vo, double s, double e);   // CLOCK loop move (Q grid, next Q tick, re-locked)
    void ckLoopApply(VoiceCtl& vo);
    double ckGridSec(const VoiceCtl& vo) const;
    double lockedPosPub(int v, int h) const { return lockedPos(vc[v], h); }   // tests    // brackets dragged by hand: G·REC records it (TAPE)
    void homeLoop(VoiceCtl& vo);                     // back to the original loop (recorded / last dragged)
    void laneTimers();
    bool excluded(const VoiceCtl& vo, char k, bool clock) const;
    void stochTrig(VoiceCtl& vo);                    // STOCH + SEQ: jump to a random 1/8 in the loop, a random TAPE command, a random cell held until the next trigger
    void trigRelease(VoiceCtl& vo);                 // let go of what the last trigger holds
    static double octMul(const VoiceCtl& vo) { return std::ldexp(1.0, vo.oct); }                     // LANES tile: off stops the lane and ignores its keys, grid, MIDI
    void recDown(int v); void recUp(int v);          // short press = toggle, hold 2 s = threshold arm
    void clearDown(int v); void clearUp(int v);      // hold 1 s = clear tape
    void toggleEnv(int v);
    void toggleGestRec(int v); void toggleGestPlay(int v);
    void cycleDiv(int v, int d);
    void setParam(int v, int id, double val);
    void setLoop(int v, double s, double e, bool keepHome = false);
    void setLoopSnap(int v, double s, double e);
    double beatSec(int v) const { return tpt(vc[v]) * PPQN; }    // tape seconds per 1/4 (Shift-drag magnet in the UI)     // Shift+drag: CLOCK → 1/4 steps
    void setQuant(bool on);
    void clearTape(int v);
    void setMode(Mode m);
    void clockKey(int v, char k, bool down);         // CLOCK command key (grid, screen, keyboard)
    void ckNote(int v, int i);                       // note value 0–5, 6 = dotted, 7 = triplet
    // exact host position (ticks, fractional) at the start of the current engine chunk, set by the processor
    double tickPos = 0;
    // DELAY bus (UI / grid)
    void dlySetDiv(int h, int i);
    void dlySetFb(int h, double v);
    void dlyToggleLink();
    void dlyFbJump(int h, bool on);
    void dlySetFilter(double v);
    void dlySetSend(int v, double x) { dly.sends[v] = std::max(0.0, std::min(1.0, x)); dly.cur = -1; }
    void dlyClear(bool l, bool r) { if (delay) delay->clear(l, r); }
    void dlySetGlide(bool g) { dly.glide = g; }
    void dlySetFree(bool on);
    void dlySetFreeTime(int h, double sec, bool fromGesture = false);
    void dlySnapDown(int i); void dlySnapUp(int i);
    void dlyGCycle(); void dlyGRec(); void dlyGPlay();
    // Otis (TAPE / STOCH)
    void otSetSpeed(double raw); void otSetSemi(double n); void otToggleNote(int i); void otFlip(); void otMul(double f);
    void otSetLock(bool on) { dly.o.lock = on; dly.cur = -1; otSend(); }
    void otSetSlew(double s) { dly.o.slew = s; dly.cur = -1; otSend(); }
    void otLearn(int h) { dly.o.learn = dly.o.learn == h ? -1 : h; }
    void midiCC(int status, int cc, int val);
    void midiNote(int ch, bool on);                  // the selected MIDI input: notes drive the command sequencers
    void trigSet(int v, int field, int val);         // v 0–3 lanes, 4 = delay; field 0 on, 1 dir, 2 ch
    TrigSeq dtrig;                                   // the delay's sequencer (steps through stored snapshots)       // any MIDI input: the Otis speed fader
    void dlySendAll();                              // push the whole delay state to the engine
    void pushAll();                                 // after a state restore: every lane + the delay to the engine
    DlyState dly;
    // GRID (monome 16×8, via serialosc): keys in, LED levels (0–15, row-major 16 wide) out
    void gridKey(int x, int y, bool down);
    void gridLEDs(uint8_t* L) const;
    bool dlyPage = false;                           // CLOCK mode: grid page 2 (delay divisions)
    void pgKey(int cell, bool down);                 // playground key (grid or screen)
    void toggleArm(int v) { vc[v].armed = !vc[v].armed; }
    void setPressure(int v, int p) { vc[v].pressure = std::max(0, std::min(NUM_PRESSURE - 1, p)); }
    double cellLevel(int c) const;                   // 0..1 activity (held / latched / fading) for the UI
    double cellFlash(int c) const { return std::max(0.0, 1 - (nowMs - pg[c].flashAt) / 333.0); }
    void buildCells();                               // (re)build the cells from pgSeed
    CellVariant cells[64][3];                        // this session's fixed variants per cell (seeded)

    // ---- timing: called by the processor ----
    // before each engine chunk: host state + the controller clock (ms) at the chunk start
    void hostState(bool playing, double bpm);
    void update(double nowMs);                       // timers + FREE gesture playback
    void clockTick(int t);                           // a 24-PPQN tick lands at the start of this chunk
    void onThrHit(int v, double pre);                // engine callback (threshold crossed)

    // ---- state for the UI ----
    VoiceCtl vc[NV];
    bool quant = false, hostPlaying = false; double bpm = 120; int tick = 0; Mode mode = MODE_TAPE;
    PgCell pg[64]; int lastTapCell = -1; double lastTapT = 0; double pgSeed = 0; double lastStochMs = 0;
    double nowMs = 0;

private:
    double sr; TapeVoice* voices[NV] = {}; DelayEngine* delay = nullptr;
    Rng rng{ 0x51ED2701ull };
    double rnd() { return rng.next(); }
    int rndi(int n) { return (int)std::floor(rnd() * n); }
    bool clockAlive() const { return quant && hostPlaying; }
    void doAction(VoiceCtl& vo, const Action& a);
    void runCommand(VoiceCtl& vo, char k, bool up);
    void rateKey(VoiceCtl& vo, int i);
    void setRates(VoiceCtl& vo, double l, double r);
    void sendParam(VoiceCtl& vo, int id);
    void sendLoop(VoiceCtl& vo);
    void randomLoop(VoiceCtl& vo);
    void setRec(VoiceCtl& vo, bool on);
    void setPlaying(VoiceCtl& vo, bool on);
    void toggleRec(VoiceCtl& vo);
    void armThr(VoiceCtl& vo);
    void barRec(VoiceCtl& vo, int t);
    void finishTake(VoiceCtl& vo, int t);
    void gestLog(VoiceCtl& vo, const Action& a, int tickNow = -1);
    void transportStart(); void transportStop();
    TapeVoice& eng(const VoiceCtl& vo) { return *voices[vo.v]; }
    // STOCHASTIC
    double seeded(double n) const { const double x = std::sin(n * 12.9898 + pgSeed * 78.233) * 43758.5453; return x - std::floor(x); }
    void makeSequence(int cell, VoiceCtl& vo, Sequence& q);
    void launch(VoiceCtl& vo, int cell);
    void clearTemps(VoiceCtl& vo);
    void settle(VoiceCtl& vo);
    void nextStep(VoiceCtl& vo);
    void applyStep(VoiceCtl& vo, const Step& st);
    void stochUpdate();
    void stochTick(int t);
    // CLOCK
    bool clockOn() const { return hostPlaying; }
    double spt() const { return 60 / ((bpm > 0 ? bpm : 120) * PPQN); }
    double nvTicks(const VoiceCtl& vo) const;
    double tpt(const VoiceCtl& vo) const;
    double tapeStep(const VoiceCtl& vo) const { return 6 * tpt(vo) * std::fabs(vo.ck.r0 != 0 ? vo.ck.r0 : 1); }
    double lockedPos(const VoiceCtl& vo, int h = 0) const;
    void ckJump(VoiceCtl& vo, bool hasPos = false, double pos = 0);
    void ckAfter(VoiceCtl& vo, double ticks, CkFn fn);
    void ckRunFn(VoiceCtl& vo, CkFn fn);
    void ckBaseRates(VoiceCtl& vo);
    double ckGlideSec(const VoiceCtl& vo) const;
    void clockRun(VoiceCtl& vo, char k, bool down);
    void ckNewPair(VoiceCtl& vo);
    void ckComboStart(VoiceCtl& vo);
    void ckComboStep(VoiceCtl& vo);
    void clockModeTick(int t);
    void ckTimersMs();
    void enterClock(); void leaveClock();
    bool quantBefore = false;
public:
    bool quantBeforeClock() const { return quantBefore; }
private:
    // DELAY
    double dlyBpm() const { return bpm > 0 ? bpm : 120; }
    void dlySecs(double* out) const;
    void dlySendTime(bool glide);
    void dlySendFb();
    void dlyQueuePend();
    void dlyApplyPending();
    void dlyStore(int i);
    void dlyTick(int t);
    void dlyUpdate();                               // ms timers: snapshot hold, free-time crossfade spacing
    bool otOn() const { return mode != MODE_CLOCK; }
    double otQuant(double semi) const;
    double otRate(int h) const;
    double otLen(int h) const;
    void otSend();
    void otRequant();
    void stochGridKey(int x, int y, bool down);
    void stochLEDs(uint8_t* L) const; void clockLEDs(uint8_t* L) const; void delayLEDs(uint8_t* L) const; void tapeLEDs(uint8_t* L) const;
    void delayGridKey(int x, int y, bool down);
    int flashLv(double at) const { return (int)std::lround(15 * std::max(0.0, 1 - (nowMs - at) / 167.0)); }
};

} // namespace bxl
