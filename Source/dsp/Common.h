// Barometer XL — shared DSP helpers (ported 1:1 from the browser worklet)
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>

namespace bxl {

constexpr double PI = 3.14159265358979323846;

// Small fast RNG (xorshift64*) — stands in for Math.random()
struct Rng {
    uint64_t s = 0x9E3779B97F4A7C15ull;
    explicit Rng(uint64_t seed = 0x9E3779B97F4A7C15ull) : s(seed ? seed : 1) {}
    double next() { s ^= s >> 12; s ^= s << 25; s ^= s >> 27; return (double)((s * 2685821657736338717ull) >> 11) * (1.0 / 9007199254740992.0); }
};

// Kaiser-windowed sinc table (N_ZC zero crossings, RES points per crossing)
constexpr int N_ZC = 8, RES = 512;
struct KernelTable {
    std::vector<float> t;
    KernelTable() {
        const int len = N_ZC * RES + 2; const double beta = 8; t.resize(len);
        auto i0 = [](double x) { double s = 1, term = 1; for (int k = 1; k < 30; k++) { term *= (x / 2) / k; s += term * term; } return s; };
        const double den = i0(beta);
        for (int i = 0; i < len; i++) {
            const double x = (double)i / RES;
            const double s = x == 0 ? 1 : std::sin(PI * x) / (PI * x);
            const double r = x / N_ZC;
            t[i] = (float)(r >= 1 ? 0 : s * i0(beta * std::sqrt(1 - r * r)) / den);
        }
    }
};
inline const KernelTable& ktab() { static KernelTable k; return k; }
inline double kern(double x) {
    x = (x < 0 ? -x : x) * RES;
    const int i = (int)x;
    if (i >= N_ZC * RES) return 0;
    const double f = x - i; const auto& t = ktab().t;
    return t[i] + (t[i + 1] - t[i]) * f;
}
inline double hermite(double t, double y0, double y1, double y2, double y3) {
    return (((0.5 * (y3 - y0) + 1.5 * (y1 - y2)) * t + (y0 - 2.5 * y1 + 2 * y2 - 0.5 * y3)) * t + 0.5 * (y2 - y0)) * t + y1;
}
inline double softclip(double v) {
    const double a = v < 0 ? -v : v;
    if (a <= 0.8) return v;
    const double c = 0.8 + 0.2 * std::tanh((a - 0.8) / 0.2);
    return v < 0 ? -c : c;
}
struct SvfState { double ic1 = 0, ic2 = 0; };
// TPT state-variable lowpass
inline double svfLP(SvfState& st, double x, double g, double k) {
    const double a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - st.ic2;
    const double v1 = a1 * st.ic1 + a2 * v3;
    const double v2 = st.ic2 + a2 * st.ic1 + a3 * v3;
    st.ic1 = 2 * v1 - st.ic1; st.ic2 = 2 * v2 - st.ic2;
    return v2;
}
inline double wrapPi(double a) { return a - 2 * PI * std::round(a / (2 * PI)); }
// JS Math.round (rounds .5 up) for wrapPi parity is not critical; std::round is used.

// Radix-2 complex FFT (same algorithm as the worklet)
struct FFT {
    int N, H; std::vector<float> cs, sn, hann; std::vector<uint16_t> rev;
    explicit FFT(int n) : N(n), H(n / 2), cs(n / 2), sn(n / 2), hann(n), rev(n) {
        for (int i = 0; i < H; i++) { cs[i] = (float)std::cos(2 * PI * i / N); sn[i] = (float)std::sin(2 * PI * i / N); }
        int bits = 0; while ((1 << bits) < N) bits++;
        for (int i = 0; i < N; i++) { int r = 0; for (int k = 0; k < bits; k++) r |= ((i >> k) & 1) << (bits - 1 - k); rev[i] = (uint16_t)r; }
        for (int i = 0; i < N; i++) hann[i] = (float)(0.5 - 0.5 * std::cos(2 * PI * i / N));
    }
    void run(float* re, float* im, bool inv) const {
        for (int i = 0; i < N; i++) { const int j = rev[i]; if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); } }
        const float sg = inv ? 1.f : -1.f;
        for (int size = 2; size <= N; size <<= 1) {
            const int half = size >> 1, step = N / size;
            for (int st = 0; st < N; st += size) for (int k = 0, t = 0; k < half; k++, t += step) {
                const double c = cs[t], s = sg * (double)sn[t]; const int a = st + k, b = a + half;
                const double xr = re[b] * c - im[b] * s, xi = re[b] * s + im[b] * c;
                re[b] = (float)(re[a] - xr); im[b] = (float)(im[a] - xi); re[a] = (float)(re[a] + xr); im[a] = (float)(im[a] + xi);
            }
        }
        if (inv) for (int i = 0; i < N; i++) { re[i] = (float)(re[i] / (double)N); im[i] = (float)(im[i] / (double)N); }
    }
};

} // namespace bxl
