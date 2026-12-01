// Barometer XL — delay bus (see DelayEngine.h). Line-for-line port of the worklet's DelayProcessor + OtisSat.
#include "DelayEngine.h"
#include <limits>

namespace bxl {

static inline long long flo(double x) { return (long long)std::floor(x); }

std::vector<float> makeOtisTable(Rng& rng) {
    const int N = 1025; std::vector<double> t(N);
    auto seg = [](double a, double b, double c, double x) { return a + (b - a) * (1 - std::exp(c * x)) / (1 - std::exp(c)); };
    for (int i = 0; i < N; i++) { const double pos = (double)i / (N - 1) * 2; t[i] = pos <= 1 ? seg(-0.7, 0, 8, pos) : seg(0, 0.7, -8, pos - 1); }
    int sc[6] = { 0, 0, 1, 1, 0, 1 };
    for (int i = 5; i > 0; i--) { const int j = (int)std::floor(rng.next() * (i + 1)); std::swap(sc[i], sc[j]); }
    const int amps[9] = { 0, 0, 0, sc[0], sc[1], sc[2], sc[3], sc[4], sc[5] };
    for (int h = 0; h < 9; h++) if (amps[h]) { const double ph = rng.next() * 2 * PI; for (int i = 0; i < N; i++) t[i] += std::sin(2 * PI * (h + 1) * i / N + ph) / 10; }
    double m = 0; for (int i = 0; i < N; i++) m = std::max(m, std::fabs(t[i]));
    std::vector<float> out(N); for (int i = 0; i < N; i++) out[i] = (float)(t[i] / m);
    return out;
}

OtisSat::OtisSat(double s, const std::vector<float>* table) : tf(table), sr(s) {
    auto bq = [&](double fc, bool isHp, double* o) {
        const double w = 2 * PI * fc / sr, c = std::cos(w), al = std::sin(w) / (2 * std::sqrt(0.5)), a0 = 1 + al;
        if (isHp) { o[0] = (1 + c) / 2 / a0; o[1] = -(1 + c) / a0; o[2] = (1 + c) / 2 / a0; o[3] = -2 * c / a0; o[4] = (1 - al) / a0; }
        else { o[0] = (1 - c) / 2 / a0; o[1] = (1 - c) / a0; o[2] = (1 - c) / 2 / a0; o[3] = -2 * c / a0; o[4] = (1 - al) / a0; }
    };
    bq(2050, false, lp); bq(1950, true, hp);
    cAtt = std::exp(-1 / (0.001 * sr)); cRel = std::exp(-1 / (0.1 * sr));
    LA = (int)std::round(0.01 * sr); dl.assign(LA, 0.f);
    lRel = std::exp(-1 / (0.05 * sr)); gAtt = 1 - std::exp(-1 / (0.002 * sr)); gRel = 1 - std::exp(-1 / (0.1 * sr));
    const double TwcD = 2 * std::tan(PI * 11500 / sr); mB0 = TwcD / (TwcD + 2); mA1 = (TwcD - 2) / (TwcD + 2);
    dcR = std::exp(-2 * PI * 10 / sr);
}

double OtisSat::proc(double x) {
    const double lo = bi(lp, sl, x), hi = bi(hp, sh, x);
    const double ax = std::fabs(x); cAmp = ax > cAmp ? ax + (cAmp - ax) * cAtt : ax + (cAmp - ax) * cRel;
    const double cg = cAmp > 0.2 ? std::pow(cAmp / 0.2, 0.3 - 1) : 1;
    const double comp = (lo * 0.04 + hi * 0.004) * cg;
    const std::vector<float>& T = *tf; const int TL = (int)T.size();
    const double u = std::max(-1.0, std::min(1.0, comp * 5)), fi = (u + 1) * 0.5 * (TL - 1);
    const int i0 = std::min(TL - 2, (int)fi); const double fr = fi - i0;
    const double shaped = T[i0] + (T[i0 + 1] - T[i0]) * fr;
    const double mix = x * 0.5 + lo * 0.5 + shaped;
    const double am = std::fabs(mix); lEnv = am > lEnv ? am : lEnv * lRel;
    const double tg = lEnv > 0.9 ? 0.9 / lEnv : 1; lG += (tg - lG) * (tg < lG ? gAtt : gRel);
    const double d = dl[di]; dl[di] = (float)mix; di = (di + 1) % LA;
    const double lim = d * lG;
    const double b0 = mB0, a1 = mA1, b4 = b0 * b0 * b0 * b0, k = mK; double* m = mS;
    const double o = m[3] + b0 * (m[2] + b0 * (m[1] + b0 * m[0]));
    const double outs = (b4 * lim + o) / (1 + b4 * k), uu = lim - k * outs;
    double past = uu, fut = b0 * past + m[0]; m[0] = b0 * past - a1 * fut;
    past = fut; fut = b0 * past + m[1]; m[1] = b0 * past - a1 * fut;
    past = fut; fut = b0 * past + m[2]; m[2] = b0 * past - a1 * fut;
    m[3] = b0 * fut - a1 * outs;
    const double dc = outs - dcX + dcR * dcY; dcX = outs; dcY = dc;
    return dc;
}

DelayEngine::DelayEngine(double s, uint64_t seed) : sr(s) {
    for (int h = 0; h < 2; h++) { buf[h].assign(DLY_SIZE, 0.f); ob[h].assign(DLY_SIZE, 0.f); D[h] = sr * 0.5; oLen[h] = (int)(sr * 0.5); }
    Rng r(seed); table = makeOtisTable(r);
    sat.emplace_back(sr, &table); sat.emplace_back(sr, &table);
}

void DelayEngine::time(const double* sec, double glide) {
    for (int h = 0; h < 2; h++) {
        if (std::isnan(sec[h])) continue;
        const double d = std::max(16.0, std::min((double)DLY_SIZE - 2048, sec[h] * sr));
        if (std::fabs(d - D[h]) < 1) continue;
        if (glide > 0) { gN[h] = (int)std::round(glide * sr); gStep[h] = (d - D[h]) / gN[h]; }
        else { Dold[h] = D[h]; D[h] = d; xf[h] = 0; gN[h] = 0; }
    }
}
void DelayEngine::clear(bool l, bool r) {
    auto& B = otisOn ? ob : buf;
    if (l) std::fill(B[0].begin(), B[0].end(), 0.f);
    if (r) std::fill(B[1].begin(), B[1].end(), 0.f);
}
void DelayEngine::otis(const double* len, const double* rate, double slew) {
    if (slew >= 0) oSlew = slew;
    for (int h = 0; h < 2; h++) {
        if (rate && !std::isnan(rate[h])) oRT[h] = rate[h];
        if (len && !std::isnan(len[h])) {
            const int L = (int)std::max(64.0, std::min((double)DLY_SIZE - 4096, std::round(len[h] * sr)));
            if (L == oLen[h]) continue;
            if (oP[h] < L) { oLen[h] = L; oXfWrap[h] = true; }
            else { oLen[h] = L; oJump(h, std::fmod(oP[h], L)); }
            oW[h] = std::fmod(std::fmod(oW[h], L) + L, L);
        }
    }
}

double DelayEngine::readH(const std::vector<float>& b, double pos) {
    const long long i = flo(pos); const double f = pos - (double)i;
    const double y0 = b[(i - 1) & DLY_MASK], y1 = b[i & DLY_MASK], y2 = b[(i + 1) & DLY_MASK], y3 = b[(i + 2) & DLY_MASK];
    const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + y1;
}
double DelayEngine::readO(const std::vector<float>& b, double pos, int L) const {
    const long long i = flo(pos); const double f = pos - (double)i;
    auto w = [&](long long k) { return (double)b[(size_t)(((k % L) + L) % L)]; };
    const double y0 = w(i - 1), y1 = w(i), y2 = w(i + 1), y3 = w(i + 2);
    const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + y1;
}

double DelayEngine::otisSample(int h, double x) {
    std::vector<float>& b = ob[h]; const int L = oLen[h];
    const double sc = oSlew > 0 ? 1 - std::exp(-1 / (oSlew * sr)) : 1;
    const double r = oR[h] += (oRT[h] - oR[h]) * sc;
    double y = readO(b, oP[h], L);
    if (oXf[h] < 1) {
        const double t = oXf[h], yo = readH(b, oGhost[h]);
        y = y * std::sin(t * PI * 0.5) + yo * std::cos(t * PI * 0.5);
        oXf[h] = std::min(1.0, t + 1 / (0.03 * sr)); oGhost[h] += r;
    }
    const double ar = std::fabs(r), a = ar > 1 ? 1 - std::exp(-2 * PI * std::min(0.45, 0.45 / ar)) : 1;
    const double xi = oLp[h] += (x - oLp[h]) * a; const double xp = oXp[h], fbk = fbv[h];
    const int dir = r > 0 ? 1 : r < 0 ? -1 : 0;
    if (dir && dir != oDir[h]) { oDir[h] = dir; oW[h] = std::fmod(std::fmod(oP[h] - 8 * dir, L) + L, L); oXp[h] = xi; }
    const double w0 = oW[h], w1 = w0 + r;
    if (r > 0) { for (long long k = flo(w0) + 1; k <= w1; k++) { const size_t j = (size_t)(((k % L) + L) % L); b[j] = (float)softclip(fbk * b[j] + xp + (xi - xp) * (k - w0) / r); } }
    else if (r < 0) { for (long long k = (long long)std::ceil(w0) - 1; k >= w1; k--) { const size_t j = (size_t)(((k % L) + L) % L); b[j] = (float)softclip(fbk * b[j] + xp + (xi - xp) * (k - w0) / r); } }
    oXp[h] = xi;
    oW[h] = w1 >= L ? w1 - L : w1 < 0 ? w1 + L : w1;
    const double p = oP[h] + r;
    if (p >= L || p < 0) {
        const double np = p >= L ? p - L : p + L;
        if (oXfWrap[h]) { oXfWrap[h] = false; oP[h] = p; oJump(h, np); } else oP[h] = np;
    } else oP[h] = p;
    if (oP[h] >= L || oP[h] < 0) oP[h] = std::fmod(std::fmod(oP[h], L) + L, L);
    return y;
}

void DelayEngine::process(const float* inL, const float* inR, float* outL, float* outR, int n) {
    flt += (fltT - flt) * 0.15;
    const double f = flt; const bool hpm = f > 0;
    const double fc = hpm ? 15 * std::pow(5000.0 / 15, f) : 20000 * std::pow(150.0 / 20000, -f);
    const double g = std::tan(PI * std::min(fc, sr * 0.45) / sr), k = 1 / 0.9;
    const double a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double xfInc = 1 / (0.03 * sr);
    const double egStep = 1 / (0.01 * sr);
    float* out[2] = { outL, outR }; const float* in[2] = { inL, inR ? inR : inL };
    for (int i = 0; i < n; i++) {
        if (engT != otisOn) { eg -= egStep; if (eg <= 0) { eg = 0; otisOn = engT; auto& B = otisOn ? ob : buf; for (auto& a : B) std::fill(a.begin(), a.end(), 0.f); } }
        else if (eg < 1) eg = std::min(1.0, eg + egStep);
        for (int h = 0; h < 2; h++) {
            const double x = in[h] ? in[h][i] : 0.0; std::vector<float>& b = buf[h];
            if (otisOn) {
                fbv[h] += (fbT[h] - fbv[h]) * 0.0005;
                const double y = sat[h].proc(otisSample(h, x)) * eg;
                const double v3 = y - ic2[h], v1 = a1 * ic1[h] + a2 * v3, v2 = ic2[h] + a2 * ic1[h] + a3 * v3;
                ic1[h] = 2 * v1 - ic1[h]; ic2[h] = 2 * v2 - ic2[h];
                out[h][i] = (float)(hpm ? y - k * v1 - v2 : v2);
                continue;
            }
            if (gN[h] > 0) { D[h] += gStep[h]; gN[h]--; }
            double y = readH(b, w - D[h]);
            if (xf[h] < 1) {
                const double t = xf[h], yo = readH(b, w - Dold[h]);
                y = y * std::sin(t * PI * 0.5) + yo * std::cos(t * PI * 0.5);
                xf[h] = std::min(1.0, t + xfInc);
            }
            fbv[h] += (fbT[h] - fbv[h]) * 0.0005;
            b[w] = (float)softclip(x + fbv[h] * y);
            const double v3 = y - ic2[h], v1 = a1 * ic1[h] + a2 * v3, v2 = ic2[h] + a2 * ic1[h] + a3 * v3;
            ic1[h] = 2 * v1 - ic1[h]; ic2[h] = 2 * v2 - ic2[h];
            out[h][i] = (float)((hpm ? y - k * v1 - v2 : v2) * eg);
        }
        w = (w + 1) & DLY_MASK;
    }
}

} // namespace bxl
