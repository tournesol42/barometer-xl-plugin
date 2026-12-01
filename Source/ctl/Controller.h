// Barometer XL — controller (C++ port of the browser main thread's voice logic).
// Runs on the audio thread, between engine chunks, so it keeps working with the plugin window closed.
// Session 2 scope: voice params, tape commands (F R + − ! $ 1 P L M S E), rate keys, play/rec (FREE + QUANT
// bar punch-in/out, first take sets the loop to whole bars), threshold recording (hold REC 2 s), envelope,
// clear (hold 1 s), DIV, gestures (FREE in ms, QUANT in clock ticks), host transport start/stop.
#pragma once
#include "../dsp/TapeVoice.h"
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
struct Action { char k = 0; bool up = false; int r = 0; };

struct GestEv { Action a; double t = 0; int tk = 0; };
struct Gest {
    bool rec = false, play = false, quant = false;
    std::array<GestEv, 512> ev; int nev = 0;
    double len = 0, t0 = 0, start = 0, last = 0; int lenT = 0, startT = 0;
};

enum RecArm { ARM_NONE, ARM_START, ARM_STOP };

struct VoiceCtl {
    int v = 0;
    double params[NUM_PARAMS];
    double loopS = 0, loopE = 8;
    bool playing = false, rec = false, envOn = false;
    int bpos = 3; double hr[2] = { 1, 1 };
    bool micro = false; double microSize = 0; bool stut = false, stutE = false;
    uint32_t flash[NUM_COMMANDS] = {};              // press counters (the UI flashes a key when its count changes)
    int div = 1;
    std::array<Action, 64> queue; int nq = 0;
    double home[2] = { 0, 8 }; int homeBars = 0;
    bool tapeEmpty = true; RecArm recArm = ARM_NONE; bool firstTake = false; int loopBars = 0;
    double takeRate = 1, takeStartMs = 0; int takeStartT = 0; bool hasStopAt = false; int stopAtT = 0;
    bool thrArmed = false, thrFirst = false;
    double recHoldAt = -1, clearAt = -1;            // pending hold timers (ms clock), −1 = none
    Gest gs;
};

class Controller {
public:
    explicit Controller(double sr);
    void attach(TapeVoice* const* voices);          // the engine voices (owned by the processor)

    // ---- from the UI / grid (already dequeued onto the audio thread) ----
    void userAction(int v, Action a);
    void togglePlay(int v);
    void recDown(int v); void recUp(int v);          // short press = toggle, hold 2 s = threshold arm
    void clearDown(int v); void clearUp(int v);      // hold 1 s = clear tape
    void toggleEnv(int v);
    void toggleGestRec(int v); void toggleGestPlay(int v);
    void cycleDiv(int v, int d);
    void setParam(int v, int id, double val);
    void setLoop(int v, double s, double e, bool keepHome = false);
    void setQuant(bool on);
    void clearTape(int v);

    // ---- timing: called by the processor ----
    // before each engine chunk: host state + the controller clock (ms) at the chunk start
    void hostState(bool playing, double bpm);
    void update(double nowMs);                       // timers + FREE gesture playback
    void clockTick(int t);                           // a 24-PPQN tick lands at the start of this chunk
    void onThrHit(int v, double pre);                // engine callback (threshold crossed)

    // ---- state for the UI ----
    VoiceCtl vc[NV];
    bool quant = false, hostPlaying = false; double bpm = 120; int tick = 0;
    double nowMs = 0;

private:
    double sr; TapeVoice* voices[NV] = {};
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
};

} // namespace bxl
