// Barometer XL — delay bus (C++ port of the worklet's DelayProcessor + OtisSat)
// CLOCK mode: fixed write head, read distance = delay time; feedback like CC2's tape loop; JUMP (30 ms crossfade)
// or GLIDE (read distance slides). TAPE/STOCH: Otis loop per side (softcut-style head reading and writing at the
// same speed) followed by the Otis "Decimator" saturator. DJ filter (TPT SVF) sits outside the loop in both.
#pragma once
#include "Common.h"
#include <array>

namespace bxl {

constexpr int DLY_SIZE = 1 << 20, DLY_MASK = DLY_SIZE - 1;

// Otis shaper table: Env(−0.7, 0, 0.7; curves 8/−8) + scrambled harmonics 4–9 at 1/10, normalised
std::vector<float> makeOtisTable(Rng& rng);

class OtisSat {
public:
    OtisSat(double sr, const std::vector<float>* table);
    double proc(double x);
private:
    const std::vector<float>* tf; double sr;
    double lp[5], hp[5], sl[2] = { 0, 0 }, sh[2] = { 0, 0 };
    double cAmp = 0, cAtt, cRel;
    int LA; std::vector<float> dl; int di = 0; double lEnv = 0, lG = 1, lRel, gAtt, gRel;
    double mB0, mA1, mS[4] = { 0, 0, 0, 0 }, mK = 1;
    double dcX = 0, dcY = 0, dcR;
    static double bi(const double* c, double* s, double x) { const double y = c[0] * x + s[0]; s[0] = c[1] * x - c[3] * y + s[1]; s[1] = c[2] * x - c[4] * y; return y; }
};

class DelayEngine {
public:
    explicit DelayEngine(double sampleRate, uint64_t seed = 0x9E3779B97F4A7C15ull);
    // commands (same as the worklet messages)
    void time(const double* sec /*[2], NaN = leave*/, double glide);
    void fb(double l, double r) { fbT[0] = l; fbT[1] = r; }
    void filter(double v) { fltT = v; }
    void clear(bool l, bool r);
    void engine(bool otisOn) { engT = otisOn; }
    void otis(const double* len /*[2] or null*/, const double* rate /*[2] or null*/, double slew /*<0 = leave*/);
    void process(const float* inL, const float* inR, float* outL, float* outR, int n);
private:
    double sr;
    std::vector<float> buf[2]; int w = 0;
    double D[2], Dold[2] = { 0, 0 }, xf[2] = { 1, 1 }, gStep[2] = { 0, 0 }; int gN[2] = { 0, 0 };
    double fbv[2] = { 0.4, 0.4 }, fbT[2] = { 0.4, 0.4 }, flt = 0, fltT = 0, ic1[2] = { 0, 0 }, ic2[2] = { 0, 0 };
    // Otis
    std::vector<float> ob[2]; int oLen[2]; double oP[2] = { 0, 0 }, oW[2] = { -8, -8 }, oR[2] = { 1, 1 }, oRT[2] = { 1, 1 };
    double oXp[2] = { 0, 0 }, oLp[2] = { 0, 0 }, oGhost[2] = { 0, 0 }, oXf[2] = { 1, 1 }; bool oXfWrap[2] = { false, false };
    std::vector<float> table; std::vector<OtisSat> sat;
    double oSlew = 0.1; int oDir[2] = { 1, 1 }; bool otisOn = false, engT = false; double eg = 1;
    void oJump(int h, double np) { oGhost[h] = oP[h]; oXf[h] = 0; oP[h] = np; }
    static double readH(const std::vector<float>& b, double pos);
    double readO(const std::vector<float>& b, double pos, int L) const;
    double otisSample(int h, double x);
};

} // namespace bxl
