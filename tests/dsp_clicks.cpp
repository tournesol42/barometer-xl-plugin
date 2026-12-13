// Click test: a clean 220 Hz sine on tape, then jumps at various spacings. A click = a sample step far above the sine's own.
#include "dsp/TapeVoice.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <algorithm>
using namespace bxl;
int main(int argc, char** argv) {
    const double sr = 48000; const int B = 64;
    const double fade = argc > 1 ? atof(argv[1]) : 0.11;
    const bool sharp = argc > 2 && atoi(argv[2]);
    TapeVoice t(sr, 7);
    const int len = (int)(8 * sr);
    for (int h = 0; h < 2; h++) for (int i = 0; i < len; i++) t.tape(h)[(size_t)i] = 0.5f * (float)std::sin(2 * M_PI * 220 * i / sr);
    t.loaded(len); t.loop(0, 8);
    t.param(TapeVoice::P::fade, fade); t.param(TapeVoice::P::sharp, sharp); t.param(TapeVoice::P::panL, 0); t.param(TapeVoice::P::panR, 0);
    t.param(TapeVoice::P::playing, 1);
    std::vector<float> zi(B, 0), oL(B), oR(B);
    double prev = 0; bool havePrev = false;
    auto run = [&](double secs, double* worst) { for (int b = 0; b < (int)(secs * sr / B); b++) { t.process(zi.data(), zi.data(), oL.data(), oR.data(), B);
        for (int i = 0; i < B; i++) { const double y = oL[(size_t)i]; if (havePrev) *worst = std::max(*worst, std::fabs(y - prev)); prev = y; havePrev = true; } } };
    double base = 0; run(1.0, &base);
    const double sineStep = 0.5 * 2 * M_PI * 220 / sr;   // the sine's own largest step (×pan gain ≤ 1)
    printf("fade %.3f s%s  sine's own step %.4f  plain playback %.4f\n", fade, sharp ? " (CLOCK sharp)" : "", sineStep, base);
    const double gaps[] = { 0.5, 0.2, 0.08, 0.04, 0.02, 0.01, 0.005 };
    for (double g : gaps) {
        double w = 0; double p = 0.37;
        for (int k = 0; k < 12; k++) { p = std::fmod(p + 1.731, 7.5); t.jump(-1, p, p); run(g, &w); }
        run(0.3, &w);
        printf("  jumps every %5.0f ms: worst step %.4f  (%.1f× the sine)\n", g * 1000, w, w / sineStep);
    }
}
