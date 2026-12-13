// Barometer XL — tape voice (C++ port of the browser worklet's TapeProcessor, kept line-for-line where possible)
// Model: softcut-style voices. Two heads (L, R), each reads AND writes its own buffer at its own rate.
// Read: band-limited windowed-sinc interpolation, cutoff tracks rate. Write: input lowpassed with cutoff tracking
// |rate|, resampled into the buffer at the head's rate, 8 samples behind the read point. Jumps and loop wraps are
// equal-power crossfaded. Commands mirror the worklet's port messages one-to-one.
#pragma once
#include "Common.h"
#include <array>
#include <functional>

namespace bxl {

constexpr int BINS = 8192;
constexpr double PS_WIN = 0.06;   // stretch window, seconds
constexpr double THR_PRE = 0.02;  // threshold recording pre-roll, seconds
constexpr int SN = 4096, SH = 1024, SNH = SN / 2;
constexpr int GN = 2048, GH = 512, GNH = GN / 2;

struct Sub { double phase = 0, fade = 0, wPrev = 0, last = 0; int state = 0; bool fast = false, wrapF = false; };   // state 0 off, 1 in, 2 on, 3 out; fast: 3 ms fade-in; last: its last output (declick)
constexpr int NSUB = 4;   // crossfade slots per head: a jump takes a free one, so jumps closer than FADE do not cut a fading one off

struct Head {
    std::vector<float> buf; int mask;
    Sub subs[NSUB]; int act = 0;
    double dc = 0;                                        // declick: what a reused (still audible) slot was playing, faded out over 2 ms
    double rate = 1, target = 1, pan = 0, panT = 0;
    double hist[4] = { 0, 0, 0, 0 };
    SvfState pre, post;
    std::vector<float> ov; int lastBin = -1;
    std::vector<float> fE, fB; int lastFB = -1;          // SIEVE features
    std::vector<float> ring;                              // last ≈85 ms of (pre-filtered) input
    double ps = 1, psT = 1, psMix = 0, psD = 0, psWin = PS_WIN;
    double mS = 0, mE = 0;                                // micro loop
    int hiWater = 0;                                      // highest tape index written + 1 (inside the 64 s area)
    int tailLo = 1 << 30;                                 // lowest index written past the 64 s area (writes that wrap just before 0)
    explicit Head(int size) : buf(size, 0.f), mask(size - 1), ov(BINS, 0.f), fE(size >> 8, 0.f), fB(size >> 8, 0.f), ring(4096, 0.f) {
        subs[0].state = 2; subs[0].fade = 1;
    }
    double wOffset() const { return -8 * std::max(-1.0, std::min(1.0, rate * 4)); }
    void jump(double pos, bool fast = false) {           // fast: the new spot comes in at once (3 ms) so its transient survives; the old one still fades out over FADE
        Sub& a = subs[act]; if (a.state != 0) a.state = 3;
        int b = -1;
        for (int i = 0; i < NSUB; i++) if (i != act && subs[i].state == 0) { b = i; break; }       // a free slot
        if (b < 0) {                                       // all busy (jumps faster than FADE/3): reuse the quietest fading one
            double lo = 2; for (int i = 0; i < NSUB; i++) if (i != act && subs[i].fade < lo) { lo = subs[i].fade; b = i; }
            dc += subs[b].last;                            // its sound does not vanish in one sample: it fades out over 2 ms
        }
        Sub& n = subs[b];
        n.phase = pos; n.fade = 0; n.state = 1; n.fast = fast; n.wrapF = false; n.wPrev = pos + wOffset(); n.last = 0;
        act = b;
    }
    void hardReset(double pos) {                         // one slot playing at pos, the rest off (no crossfade)
        for (int i = 0; i < NSUB; i++) { subs[i].state = 0; subs[i].fade = 0; subs[i].last = 0; }
        subs[0].phase = pos; subs[0].fade = 1; subs[0].state = 2; subs[0].wPrev = pos + wOffset(); act = 0;
    }
};

struct Grain { bool on = false; double pos = 0, rate = 1, len = 1, age = 0, pl = 0.7, pr = 0.7, fade = 0; };

struct GrainCmd { bool on = false; double mix = 1, density = 4, size = 0.2, spray = 0, rev = 0, width = 0.7, detune = 0;
                  std::vector<double> rates; bool shards = false; bool hasSieve = false; double sieveLo = 0, sieveHi = 1; bool freeze = false; };
struct StutCmd { bool on = false, exact = false, resume = false; double size = 0.01, hop = 0.2, jit = 0.3, dur = 2; int shape = 0; }; // shape: 0 hold, 1 in, 2 out

struct VoiceStatus {
    double phase[2] = { 0, 0 }, rate[2] = { 1, 1 }, inPk = 0, outPk = 0, loop[2] = { 0, 0 }, env = -1; bool gate = false;
    double recRamp = 0, tapePk = 0;   // diagnostics: record envelope, loudest sample on tape L inside the loop
    bool ovReady = false;
    uint32_t ovVersion = 0;                       // bumped when the overview (waveform) changed
};

class TapeVoice {
public:
    explicit TapeVoice(double sampleRate, uint64_t seed = 1);

    // ---- commands (same names / meaning as the worklet messages) ----
    enum class P { volume, recLevel, pre, filter, rateSlew, fade, quality, panL, panR, playing, rec, envOn, envThr, envAtk, envRel, sharp };
    void recNow() { recRamp = 1; }                            // recording on an empty tape: no fade-in (keeps the first transient)
    void param(P k, double v);
    void loop(double s, double e);
    void setRate(int h, double v0, double v1);               // h = -1 both
    void jump(int h, double p0, double p1);                   // seconds
    void grain(const GrainCmd& m);
    void res(bool on, double mix = 1, double drift = 0, double jitter = 0.2, double dark = 0, bool recapture = false);
    void ghost(bool on, double mix = 1, double amt = 0.6);
    void stut(const StutCmd& m);
    void thrArm(bool on, double thr = 0, bool hasPos = false, double pos = 0);
    void gscan(double d);
    void pitch(double v0, double v1, double glide, const double* win = nullptr);
    void stutEnv(bool release, int dir = 1, double ratio = 1, double time = 1);
    void micro(bool on, bool hasAnchor = false, double anchor = 0, double size = 0);
    void reset(double p0, double p1, bool hard = false);   // hard: no crossfade (a first take on an empty tape)
    void clear();

    // process one block; in/out may alias. inR may equal inL.
    void process(const float* inL, const float* inR, float* outL, float* outR, int n);

    // status (≈30 Hz, like the worklet), threshold-hit callback
    VoiceStatus status;
    std::function<void(double)> onThrHit;
    const std::vector<float>& overview(int h) const { return heads[h].ov; }
    double headPos(int h) const { return heads[h].subs[heads[h].act].phase / sr; }   // exact, seconds (tests / UI)
    // saving the tapes with the set: how far each head has written (samples), raw tape access, rebuild after loading
    int written() const { return std::max(heads[0].hiWater, heads[1].hiWater); }
    int tailLen() const { const int lo = std::min(heads[0].tailLo, heads[1].tailLo); return lo < (int)heads[0].buf.size() ? (int)heads[0].buf.size() - lo : 0; }   // samples at the end of the buffer
    std::vector<float>& tape(int h) { return heads[h].buf; }
    void loaded(int len, int tail = 0);                           // after filling the tapes from a saved set: overview + SIEVE features

    double sr;
private:
    double maxLoop; int size; double binSize;
    std::vector<Head> heads;
    double loopStart = 0, loopEnd;
    bool playing = false, rec = false;
    double recLevel = 1, recRamp = 0, preLevel = 1, volume = 0.8, outLvl = 0, postHz = 20000;
    double rateSlew = 0.1, fadeTime = 0.05, quality = 0; bool sharp = false;   // sharp: CLOCK (every jump comes in at once)
    bool envOn = false; double envThr = 0.01, envAtk = 0.01, envRel = 1.0, det = 0, env = 0, vca = 1; bool gate = false;
    double inPk = 0, outPk = 0; int ringW = 0;
    double psGlide = 0;
    bool thrArmed = false, thrHasPos = false; double thrThr = 0, thrPos = 0;
    int statusCount = 0; bool ovDirty = true; int ovCount = 0;
    bool microOn = false; double microStart = 0, microCount = 0, microSize = 0;
    std::vector<Grain> grains;
    bool gShards = false; bool gHasSieve = false; double gSieveLo = 0, gSieveHi = 1;
    double gMix = 0, gMixT = 0, gDensity = 4, gSize = 0.2, gSpray = 0.3; bool gFreeze = false;
    double gCenter = 0; std::vector<double> gRates{ 1.0 }; double gRev = 0, gNext = 0, gWidth = 0.7, gDet = 0;
    // stutter
    struct SEnv { double L0, ratio; bool up; double n, N; bool held, done; double pStop = 1; bool hasPStop = false; };
    bool sHasEnv = false; SEnv sEnv{};
    double sJit = 0.3; bool sExact = false, sResume = false; double sHeadPos[2] = { 0, 0 }; bool sOn = false;
    double sPos = 0; int sLen = 480; int sAge = 0; double sSize = 0.01, sAnchor = 0, sHop = 0.2, sHopN = 0;
    double sE = 0, sEA = 0, sEB = 1, sEN = 1, sEI = 0; int sKill = 0;
    // resonance
    bool rOn = false; double rMix = 0, rMixT = 0, rDrift = 0, rJit = 0.2, rDark = 0;
    std::vector<float> rRe, rIm, rMag[2], rPh[2], rAdv[2], rTmpM[2], rTmpP[2], rOut[2], rM0[2], rP0[2];
    double rPosA = 0; int rRead = 0, rCount = 0, rStage = 0, rBase = 0;
    // ghost
    bool hOn = false; double hMix = 0, hMixT = 0, hAmt = 0.6;
    std::vector<float> hIn[2]; int hW = 0; std::vector<float> hRe, hIm, hXi[4], hOut[2];
    int hRead = 0, hCount = 0, hStage = 0, hBase = 0, hInEnd = 0;
    Rng rng;
    const FFT& F4(); const FFT& F2();

    double rnd() { return rng.next(); }
    void recomputeBin(Head& hd, int bin);
    double readSample(const Head& hd, double phase) const;
    void writeSpan(Head& hd, Sub& s, double preF, double recF);
    void computeFeat(Head& hd, int blk);
    void spawnShard(Grain& g);
    void spawnGrain();
    static double readHerm(const std::vector<float>& buf, double pos) {
        const int m = (int)buf.size() - 1; const double fl = std::floor(pos); const long long i = (long long)fl; const double f = pos - fl;
        return hermite(f, buf[(i - 1) & m], buf[i & m], buf[(i + 1) & m], buf[(i + 2) & m]);
    }
    void resAnalyse(double p, std::vector<float>* mag, std::vector<float>* ph);
    void resFrameA(double p);
    void resFrameB(bool blend);
    void resCapture(double p) { resFrameA(p); resFrameB(false); }
    void resSynth(int base);
    void resWork();
    void ghostIn();
    void ghostOut(int base);
    void stutEnvStep();
    void thrStart(bool hasPos, double pos);
    double readPS(const Head& hd, double ph) const;
    void psStep(Head& hd, double gc);
    void pickStut();
    void pickMicro(Head& hd);
    double wrapIntoLoop(double p) const { return wrapIntoLoop(p, loopStart, loopEnd); }
    static double wrapIntoLoop(double p, double s, double e) { const double len = e - s; double r = std::fmod(p - s, len); if (r < 0) r += len; return s + r; }
};

} // namespace bxl
