// Loop seam: a 1 s loop of noise-like content; level in the 120 ms after each wrap vs the middle of the loop, and the level of the
// first 5 ms after the loop start (the transient) vs the same spot played straight.
#include "dsp/TapeVoice.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <algorithm>
using namespace bxl;
static double run1(double fade, bool kickOn, bool loopOn, double* kickPk);
int main(int argc, char** argv) {
    const double fade = argc > 1 ? atof(argv[1]) : 0.11; double k1 = 0, k0 = 0;
    const double lvl = run1(fade, false, true, nullptr); run1(fade, true, true, &k1); run1(fade, true, false, &k0);
    printf("fade %.3f: level around the seam vs mid-loop %+.2f dB   kick at the loop start: looped %.3f, straight %.3f\n", fade, lvl, k1, k0);
}
static double run1(double fadeArg, bool kickOn, bool loopOn, double* kickPk) {
    const double sr = 48000; const int B = 64; const double fade = fadeArg;
    TapeVoice t(sr, 7); const int len = (int)(8 * sr);
    unsigned s = 1; for (int i = 0; i < len; i++) { s = s * 1664525u + 1013904223u; const float v = ((s >> 9) / 4194304.0f - 1) * 0.3f; t.tape(0)[(size_t)i] = v; t.tape(1)[(size_t)i] = v; }
    if (kickOn) for (int i = 0; i < 240; i++) { t.tape(0)[(size_t)(96000 + i)] = 0.9f; t.tape(1)[(size_t)(96000 + i)] = 0.9f; }   // a 5 ms "kick" at the loop start (2 s)
    t.loaded(len); t.loop(loopOn ? 2.0 : 0.0, loopOn ? 3.0 : 8.0);
    t.param(TapeVoice::P::fade, fade); t.param(TapeVoice::P::panL, 0); t.param(TapeVoice::P::panR, 0); t.param(TapeVoice::P::playing, 1);
    t.jump(-1, loopOn ? 2.5 : 1.5, loopOn ? 2.5 : 1.5);
    std::vector<float> zi(B, 0), oL(B), oR(B), rec;
    for (int b = 0; b < (int)(4.6 * sr / B); b++) { t.process(zi.data(), zi.data(), oL.data(), oR.data(), B); rec.insert(rec.end(), oL.begin(), oL.end()); }
    auto rms = [&](double a, double b) { double e = 0; int n = 0; for (int i = (int)(a * sr); i < (int)(b * sr); i++) { e += rec[(size_t)i] * rec[(size_t)i]; n++; } return std::sqrt(e / n); };
    if (kickPk) { double pk = 0; const double w = loopOn ? 2.5 : 0.5; for (int i = (int)(w * sr); i < (int)((w + 0.005) * sr); i++) pk = std::max(pk, (double)std::fabs(rec[(size_t)i])); *kickPk = pk; return 0; }
    double worst = -99; for (double w : { 1.5, 2.5, 3.5 }) worst = std::max(worst, 20 * std::log10(rms(w - 0.6 * fade, w + 0.6 * fade) / rms(w + 0.3, w + 0.45)));
    return worst;
}
