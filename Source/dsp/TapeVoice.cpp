// Barometer XL — tape voice (see TapeVoice.h). Line-for-line port of the browser worklet's TapeProcessor.
#include "TapeVoice.h"

namespace bxl {

static inline long long flo(double x) { return (long long)std::floor(x); }

const FFT& TapeVoice::F4() { static FFT f(SN); return f; }
const FFT& TapeVoice::F2() { static FFT f(GN); return f; }

TapeVoice::TapeVoice(double sampleRate, uint64_t seed) : sr(sampleRate), rng(seed) {
    maxLoop = 64 * sr;
    int sz = 1; while (sz < maxLoop + sr * 4) sz <<= 1;
    size = sz;
    binSize = std::ceil(maxLoop / BINS);
    heads.emplace_back(size); heads.emplace_back(size);
    heads[0].pan = heads[0].panT = -0.5;
    heads[1].pan = heads[1].panT = 0.5;
    loopEnd = maxLoop;
    grains.resize(64);
    rRe.assign(SN, 0.f); rIm.assign(SN, 0.f);
    for (int c = 0; c < 2; c++) {
        rMag[c].assign(SNH + 1, 0.f); rPh[c].assign(SNH + 1, 0.f); rAdv[c].assign(SNH + 1, 0.f);
        rTmpM[c].assign(SNH + 1, 0.f); rTmpP[c].assign(SNH + 1, 0.f); rOut[c].assign(SN * 2, 0.f);
        rM0[c].assign(SNH + 1, 0.f); rP0[c].assign(SNH + 1, 0.f);
        hIn[c].assign(GN * 2, 0.f); hOut[c].assign(GN * 2, 0.f);
    }
    hRe.assign(GN, 0.f); hIm.assign(GN, 0.f);
    for (auto& x : hXi) x.assign(GNH + 1, 0.f);
    F4(); F2(); ktab();
}

// ───────── commands ─────────
void TapeVoice::param(P k, double v) {
    switch (k) {
        case P::volume: volume = v; break;
        case P::recLevel: recLevel = v; break;
        case P::pre: preLevel = v; break;
        case P::filter: postHz = v; break;
        case P::rateSlew: rateSlew = v; break;
        case P::fade: fadeTime = v; break;
        case P::sharp: sharp = v > 0.5; break;
        case P::quality: quality = v; break;
        case P::panL: heads[0].panT = v; break;
        case P::panR: heads[1].panT = v; break;
        case P::playing: playing = v != 0; break;
        case P::rec: rec = v != 0; break;
        case P::envOn: envOn = v != 0; break;
        case P::envThr: envThr = v; break;
        case P::envAtk: envAtk = std::max(0.0005, v); break;
        case P::envRel: envRel = std::max(0.005, v); break;
    }
}
void TapeVoice::loop(double s0, double e0) {
    double s = std::max(0.0, std::min(s0 * sr, maxLoop - 0.05 * sr));
    double e = std::max(s + 0.05 * sr, std::min(e0 * sr, maxLoop));
    loopStart = s; loopEnd = e;
}
void TapeVoice::setRate(int h, double v0, double v1) {
    for (int i = 0; i < 2; i++) if (h == -1 || h == i) heads[i].target = i == 0 ? v0 : v1;
}
void TapeVoice::jump(int h, double p0, double p1) {
    for (int i = 0; i < 2; i++) if (h == -1 || h == i) heads[i].jump((i == 0 ? p0 : p1) * sr, sharp);
}
void TapeVoice::grain(const GrainCmd& m) {
    if (m.on) {
        gMixT = m.mix;
        gDensity = std::max(0.2, m.density); gSize = std::max(0.01, m.size); gSpray = m.spray;
        gRates = m.rates.empty() ? std::vector<double>{ 1.0 } : m.rates; gRev = m.rev;
        gShards = m.shards; gHasSieve = m.hasSieve; gSieveLo = m.sieveLo; gSieveHi = m.sieveHi;
        gFreeze = m.freeze; gWidth = m.width; gDet = m.detune;
        if (gFreeze) { const Head& hd = heads[0]; gCenter = hd.subs[hd.act].phase; }
        if (gNext > sr / gDensity) gNext = 0;
    } else gMixT = 0;
}
void TapeVoice::res(bool on, double mix, double drift, double jitter, double dark, bool recapture) {
    if (on) {
        rMixT = mix; rDrift = drift; rJit = jitter; rDark = dark;
        if (!rOn || recapture) { const Head& hd = heads[0]; resCapture(hd.subs[hd.act].phase); }
        if (!rOn) rCount = (int)std::floor(rnd() * 8) * 128;
        rOn = true;
    } else rMixT = 0;
}
void TapeVoice::ghost(bool on, double mix, double amt) {
    if (on) {
        hMixT = mix; hAmt = amt;
        if (!hOn) hCount = (int)std::floor(rnd() * 4) * 128;
        hOn = true;
    } else hMixT = 0;
}
void TapeVoice::stut(const StutCmd& m) {
    if (m.on) {
        const Head& hd = heads[0];
        sExact = m.exact; sHasEnv = false;
        if (m.resume) {
            if (!(sOn && sResume && !sKill)) for (int i = 0; i < 2; i++) sHeadPos[i] = heads[i].subs[heads[i].act].phase;
            sResume = true;
        } else sResume = false;
        sSize = m.size > 0 ? m.size : 0.01; sHop = m.hop > 0 ? m.hop : 0.2; sJit = m.jit;
        sAnchor = sResume ? sHeadPos[0] : hd.subs[hd.act].phase; pickStut(); sHopN = 0;
        sEA = m.shape == 1 ? 0 : 1; sEB = m.shape == 2 ? 0 : 1;
        sEN = std::max(1.0, (m.dur > 0 ? m.dur : 2) * sr); sEI = 0; sKill = 0; sOn = true;
    } else if (sOn) {
        sKill = 1;
        if (sResume) { for (int i = 0; i < 2; i++) heads[i].jump(sHeadPos[i]); sResume = false; }
    }
}
void TapeVoice::thrArm(bool on, double thr, bool hasPos, double pos) { thrArmed = on; thrThr = thr; thrHasPos = hasPos; thrPos = pos; }
void TapeVoice::gscan(double d) { gCenter = wrapIntoLoop(gCenter + d * sr); }
void TapeVoice::pitch(double v0, double v1, double glide, const double* win) {
    psGlide = glide;
    heads[0].psT = v0; heads[1].psT = v1;
    heads[0].psWin = win ? win[0] : PS_WIN; heads[1].psWin = win ? win[1] : PS_WIN;
}
void TapeVoice::stutEnv(bool release, int dir, double ratio, double time) {
    if (release) { if (sHasEnv) sEnv.held = false; }
    else if (sOn && !sKill) {
        sEnv = SEnv{ (double)sLen, ratio, dir > 0, 0, std::max(1.0, time * sr), true, false };
        sHasEnv = true;
    }
}
void TapeVoice::micro(bool on, bool hasAnchor, double anchor, double sz) {
    microOn = on;
    if (microOn) {
        microStart = hasAnchor ? std::max(loopStart, std::min(anchor * sr, loopEnd)) : loopStart;
        microSize = sz;
        for (auto& hd : heads) pickMicro(hd);
        microCount = 0;
    }
}
void TapeVoice::reset(double p0, double p1, bool hard) {
    for (int hi = 0; hi < 2; hi++) {
        Head& hd = heads[hi]; const double pos = (hi == 0 ? p0 : p1) * sr;
        if (outLvl > 1e-3 && !hard) { hd.jump(pos, sharp); continue; }
        hd.hardReset(pos);
    }
}
void TapeVoice::clear() {
    for (auto& hd : heads) {
        std::fill(hd.buf.begin(), hd.buf.end(), 0.f); std::fill(hd.ov.begin(), hd.ov.end(), 0.f); hd.lastBin = -1;
        std::fill(hd.fE.begin(), hd.fE.end(), 0.f); std::fill(hd.fB.begin(), hd.fB.end(), 0.f); hd.lastFB = -1;
        hd.hiWater = 0; hd.tailLo = 1 << 30;
    }
    ovDirty = true;
}
void TapeVoice::loaded(int len, int tail) {
    len = std::max(0, std::min(len, (int)maxLoop));
    for (auto& hd : heads) {
        hd.hiWater = len; hd.tailLo = tail > 0 ? (int)hd.buf.size() - tail : 1 << 30;
        for (int b = 0; b < BINS; b++) recomputeBin(hd, b);
        for (int blk = 0; blk <= len >> 8 && blk < (int)hd.fE.size(); blk++) computeFeat(hd, blk);
        hd.lastBin = -1; hd.lastFB = -1;
    }
    ovDirty = true;
}

// ───────── internals ─────────
void TapeVoice::recomputeBin(Head& hd, int bin) {
    if (bin < 0 || bin >= BINS) return;
    const int s = (int)(bin * binSize), e = std::min((int)(s + binSize), size);
    float mx = 0; const float* b = hd.buf.data();
    for (int i = s; i < e; i++) { const float a = b[i] < 0 ? -b[i] : b[i]; if (a > mx) mx = a; }
    hd.ov[bin] = mx;
}

double TapeVoice::readSample(const Head& hd, double phase) const {
    const float* b = hd.buf.data(); const int m = hd.mask; const double q = quality;
    const long long i = flo(phase); const double f = phase - (double)i;
    const double drop = b[i & m];
    const double lin = drop + (b[(i + 1) & m] - drop) * f;
    if (q >= 0.5) {
        const double t = (q - 0.5) / 0.4;
        if (t <= 1) return lin + (drop - lin) * t;
        return drop + (drop - lin) * ((q - 0.9) / 0.1) * 2;
    }
    const double ar = hd.rate < 0 ? -hd.rate : hd.rate;
    const double tracked = ar > 1 ? 0.92 / ar : 0.92;
    double fc;
    if (q < 0.25) fc = 0.92 + (tracked - 0.92) * (1 - q / 0.25);
    else fc = 0.92;
    const int half = (int)std::ceil(N_ZC / fc);
    double acc = 0, ws = 0;
    for (int j = -half + 1; j <= half; j++) {
        const double w = kern((j - f) * fc);
        acc += w * b[(i + j) & m]; ws += w;
    }
    const double sinc = ws > 1e-6 ? acc / ws : 0;
    if (q <= 0.25) return sinc;
    return sinc + (lin - sinc) * ((q - 0.25) / 0.25);
}

void TapeVoice::writeSpan(Head& hd, Sub& s, double preF, double recF) {
    const double newW = s.phase + hd.wOffset();
    const double prev = s.wPrev; s.wPrev = newW;
    const double d = newW - prev;
    if (d == 0 || (recF <= 0 && preF >= 1)) return;
    const double* h = hd.hist; float* b = hd.buf.data(); const int m = hd.mask;
    long long k, kEnd; int step;
    if (d > 0) { k = flo(prev) + 1; kEnd = flo(newW); step = 1; }
    else { k = (long long)std::ceil(prev) - 1; kEnd = (long long)std::ceil(newW); step = -1; }
    if ((kEnd - k) * step < 0) return;
    if ((kEnd - k) * step > 64) k = kEnd - 64 * step;
    for (; step > 0 ? k <= kEnd : k >= kEnd; k += step) {
        const double t = ((double)k - prev) / d;
        const double y = softclip(hermite(t, h[0], h[1], h[2], h[3]));
        const int idx = (int)(k & m);
        const float v = (float)softclip(b[idx] * preF + y * recF);
        b[idx] = v;
        if (idx < maxLoop) {
            if (idx >= hd.hiWater) hd.hiWater = idx + 1;
            const int bin = (int)(idx / binSize);
            if (bin != hd.lastBin) { recomputeBin(hd, hd.lastBin); hd.lastBin = bin; ovDirty = true; }
            const int fb = idx >> 8;
            if (fb != hd.lastFB) { computeFeat(hd, hd.lastFB); hd.lastFB = fb; }
            const float a = v < 0 ? -v : v; if (a > hd.ov[bin]) { hd.ov[bin] = a; ovDirty = true; }
        } else if (idx < hd.tailLo) hd.tailLo = idx;
    }
}

void TapeVoice::computeFeat(Head& hd, int blk) {
    if (blk < 0) return;
    const float* b = hd.buf.data(); const int s = blk << 8, m = hd.mask;
    double xx = 0, dd = 0, prev = b[(s - 1) & m];
    for (int i = s; i < s + 256; i++) { const double x = b[i & m]; xx += x * x; const double d = x - prev; dd += d * d; prev = x; }
    hd.fE[blk] = (float)std::sqrt(xx / 256);
    hd.fB[blk] = (float)(xx > 1e-9 ? std::min(1.0, std::sqrt(dd / xx) / 2) : 0);
}

void TapeVoice::spawnShard(Grain& g) {
    const Head& hd = heads[0]; const double lo = loopStart, len = loopEnd - loopStart;
    const double bl = gHasSieve ? gSieveLo : 0, bh = gHasSieve ? gSieveHi : 1;
    for (int tries = 0; tries < 32; tries++) {
        const double p = lo + rnd() * len; const int blk = ((int)p) >> 8;
        if (hd.fE[blk] < 0.01) continue;
        const double br = hd.fB[blk];
        if (br < bl || br > bh) continue;
        g.pos = p;
        g.len = std::max(48.0, gSize * sr * (0.8 + rnd() * 0.4));
        g.fade = std::min(g.len / 2, 0.0015 * sr);
        g.rate = gRates[(size_t)(rnd() * gRates.size())];
        const double ang = (0.5 + (rnd() - 0.5) * 0.9) * PI * 0.5;
        g.pl = std::cos(ang); g.pr = std::sin(ang); g.age = 0; g.on = true;
        return;
    }
}

void TapeVoice::spawnGrain() {
    Grain* gp = nullptr; for (auto& x : grains) if (!x.on) { gp = &x; break; }
    if (!gp) return;
    Grain& g = *gp;
    if (gShards) { spawnShard(g); return; }
    g.fade = 0;
    const Head& hd = heads[0];
    const double center = gFreeze ? gCenter : hd.subs[hd.act].phase;
    g.pos = wrapIntoLoop(center + (rnd() - 0.5) * gSpray * sr);
    g.len = std::max(64.0, gSize * sr * (0.7 + rnd() * 0.6));
    const double r1 = gRates[(size_t)(rnd() * gRates.size())];
    const double rv = rnd() < gRev ? -1 : 1;
    const double dt = gDet ? std::pow(2.0, (rnd() * 2 - 1) * gDet / 1200) : 1;
    g.rate = r1 * rv * dt;
    double u = rnd() - 0.5;
    if (gWidth > 0.9) u = (u > 0 ? 1 : u < 0 ? -1 : 0) * std::pow(std::fabs(2 * u), 0.35) / 2;
    const double ang = (0.5 + u * gWidth) * PI * 0.5;
    g.pl = std::cos(ang); g.pr = std::sin(ang); g.age = 0; g.on = true;
#ifdef DBG
    static int nn=0; if(nn++<3) printf("{on:1,pos:%.10g,rate:%.10g,len:%.10g,age:0,pl:%.10g,pr:%.10g,fade:%g}\n",g.pos,g.rate,g.len,g.pl,g.pr,g.fade);
#endif
}

void TapeVoice::resAnalyse(double p, std::vector<float>* mag, std::vector<float>* ph) {
    float* re = rRe.data(); float* im = rIm.data(); const float* bL = heads[0].buf.data(); const float* bR = heads[1].buf.data();
    const int m = heads[0].mask; const auto& HANN = F4().hann;
    const long long st = flo(p) - SNH;
    for (int i = 0; i < SN; i++) { const float w = HANN[i]; const int j = (int)((st + i) & m); re[i] = bL[j] * w; im[i] = bR[j] * w; }
    F4().run(re, im, false);
    for (int k = 0; k <= SNH; k++) {
        const int n = (SN - k) & (SN - 1);
        const double lr = 0.5 * (re[k] + re[n]), li = 0.5 * (im[k] - im[n]);
        const double rr = 0.5 * (im[k] + im[n]), ri = -0.5 * (re[k] - re[n]);
        mag[0][k] = (float)std::hypot(lr, li); ph[0][k] = (float)std::atan2(li, lr);
        mag[1][k] = (float)std::hypot(rr, ri); ph[1][k] = (float)std::atan2(ri, rr);
    }
}
void TapeVoice::resFrameA(double p) {
    resAnalyse(p, rTmpM, rTmpP);
    for (int c = 0; c < 2; c++) { rM0[c] = rTmpM[c]; rP0[c] = rTmpP[c]; }
    rPosA = p;
}
void TapeVoice::resFrameB(bool blend) {
    resAnalyse(rPosA + SH, rTmpM, rTmpP);
    const double d = blend ? 1 - std::exp(-((double)SH / sr) * rDrift * 3) : 1;
    for (int c = 0; c < 2; c++) for (int k = 0; k <= SNH; k++) {
        const double ex = 2 * PI * k * SH / SN;
        const double adv = ex + wrapPi(rTmpP[c][k] - rP0[c][k] - ex);
        if (!blend) { rMag[c][k] = rM0[c][k]; rPh[c][k] = rTmpP[c][k]; rAdv[c][k] = (float)adv; }
        else { rMag[c][k] += (float)((rM0[c][k] - rMag[c][k]) * d); rAdv[c][k] += (float)(wrapPi(adv - rAdv[c][k]) * d); }
    }
}
void TapeVoice::resSynth(int base) {
    float* re = rRe.data(); float* im = rIm.data(); const double jit = rJit * 0.9, dk = rDark;
    std::fill(rRe.begin(), rRe.end(), 0.f); std::fill(rIm.begin(), rIm.end(), 0.f);
    const double dkf = dk > 0 ? ((double)SH / sr) * dk * 4 : 0;
    for (int k = 1; k < SNH; k++) {
        const int n = SN - k;
        double lr = 0, li = 0, rr = 0, ri = 0;
        for (int c = 0; c < 2; c++) {
            const double ph = rPh[c][k] = (float)wrapPi(rPh[c][k] + rAdv[c][k] + (rnd() - 0.5) * jit);
            if (dkf) rMag[c][k] *= (float)std::exp(-dkf * ((double)k / SNH));
            const double a = rMag[c][k];
            if (c == 0) { lr = a * std::cos(ph); li = a * std::sin(ph); } else { rr = a * std::cos(ph); ri = a * std::sin(ph); }
        }
        re[k] = (float)(lr - ri); im[k] = (float)(li + rr);
        re[n] = (float)(lr + ri); im[n] = (float)(-li + rr);
    }
    F4().run(re, im, true);
    float* oL = rOut[0].data(); float* oR = rOut[1].data(); const int M2 = SN * 2 - 1; const double g = 1 / 1.5;
    const auto& HANN = F4().hann;
    for (int i = 0; i < SN; i++) { const double w = HANN[i] * g; const int j = (base + i) & M2; oL[j] += (float)(re[i] * w); oR[j] += (float)(im[i] * w); }
}
void TapeVoice::resWork() {
    const int st = rStage;
    if (st == 1) { if (rDrift > 0) { const Head& hd = heads[0]; resFrameA(hd.subs[hd.act].phase); rStage = 2; } else rStage = 3; }
    else if (st == 2) { resFrameB(true); rStage = 3; }
    else if (st == 3) { resSynth(rBase); rStage = 0; }
}

void TapeVoice::ghostIn() {
    float* re = hRe.data(); float* im = hIm.data(); const float* iL = hIn[0].data(); const float* iR = hIn[1].data();
    const int M2 = GN * 2 - 1; const auto& w = F2().hann;
    const int st = hInEnd - GN;
    for (int i = 0; i < GN; i++) { const int j = (st + i) & M2; re[i] = iL[j] * w[i]; im[i] = iR[j] * w[i]; }
    F2().run(re, im, false);
    for (int k = 0; k <= GNH; k++) {
        const int n = (GN - k) & (GN - 1);
        hXi[0][k] = 0.5f * (re[k] + re[n]); hXi[1][k] = 0.5f * (im[k] - im[n]);
        hXi[2][k] = 0.5f * (im[k] + im[n]); hXi[3][k] = -0.5f * (re[k] - re[n]);
    }
}
void TapeVoice::ghostOut(int base) {
    float* re = hRe.data(); float* im = hIm.data(); const Head& hd = heads[0];
    const float* bL = hd.buf.data(); const float* bR = heads[1].buf.data(); const int m = hd.mask; const auto& w = F2().hann; const double a = hAmt;
    const long long st = flo(hd.subs[hd.act].phase) - GNH;
    for (int i = 0; i < GN; i++) { const int j = (int)((st + i) & m); re[i] = bL[j] * w[i]; im[i] = bR[j] * w[i]; }
    F2().run(re, im, false);
    double eIn = 0, eOut = 0;
    for (int k = 1; k < GNH; k++) {
        const int n = GN - k;
        const double tLr = 0.5 * (re[k] + re[n]), tLi = 0.5 * (im[k] - im[n]), tRr = 0.5 * (im[k] + im[n]), tRi = -0.5 * (re[k] - re[n]);
        const double mTL = std::hypot(tLr, tLi), mTR = std::hypot(tRr, tRi);
        const double mIL = std::hypot(hXi[0][k], hXi[1][k]) + 1e-12, mIR = std::hypot(hXi[2][k], hXi[3][k]) + 1e-12;
        const double gL = std::pow(mTL / mIL, a), gR = std::pow(mTR / mIR, a);
        const double lr = hXi[0][k] * gL, li = hXi[1][k] * gL, rr = hXi[2][k] * gR, ri = hXi[3][k] * gR;
        eIn += mIL * mIL + mIR * mIR; eOut += (lr * lr + li * li) + (rr * rr + ri * ri);
        re[k] = (float)(lr - ri); im[k] = (float)(li + rr); re[n] = (float)(lr + ri); im[n] = (float)(-li + rr);
    }
    re[0] = im[0] = re[GNH] = im[GNH] = 0;
    const double g = eOut > 1e-12 ? std::min(4.0, std::sqrt(eIn / eOut)) / 1.5 : 0;
    F2().run(re, im, true);
    float* oL = hOut[0].data(); float* oR = hOut[1].data(); const int M2 = GN * 2 - 1;
    for (int i = 0; i < GN; i++) { const double ww = w[i] * g; const int j = (base + i) & M2; oL[j] += (float)(re[i] * ww); oR[j] += (float)(im[i] * ww); }
}

void TapeVoice::stutEnvStep() {
    SEnv& e = sEnv; const double K = 3, eK = std::exp(K) - 1;
    double p = e.n / e.N;
    if (p >= 1 && !e.held) p = std::min(p, std::max(1.0, e.hasPStop ? e.pStop : 1.0));
    if (e.held) { e.pStop = p; e.hasPStop = true; }
    double f;
    if (p <= 1) f = e.up ? (std::exp(K * p) - 1) / eK : std::log(1 + eK * p) / K;
    else f = 1 + (p - 1) * (e.up ? K * (eK + 1) / eK : eK / (K * (eK + 1)));
    const double len = e.L0 * std::pow(e.ratio, f);
    sLen = (int)std::round(std::max(0.002 * sr, std::min(0.3 * sr, len)));
    if (p >= 1 && !e.held) sHasEnv = false;
}

void TapeVoice::thrStart(bool hasPos, double pos) {
    const int PR = (int)std::round(THR_PRE * sr), FADE = (int)std::round(0.002 * sr);
    for (auto& hd : heads) {
        const double r = hd.rate != 0 ? hd.rate : 1;
        const double now = hasPos ? pos * sr + PR * r : hd.subs[hd.act].phase;
        const double P0 = now - PR * r;
        float* b = hd.buf.data(); const int m = hd.mask; const float* rg = hd.ring.data(); const int end = ringW + 1;
        const int n = (int)std::fabs(std::round(PR * r)), dir = r > 0 ? 1 : -1;
        for (int j = 0; j < n; j++) {
            const long long tp = (long long)std::round(P0) + (long long)j * dir; const double u = ((double)tp - P0) / r;
            const long long ui = flo(u); const double uf = u - (double)ui;
            const double x0 = rg[(end - PR + ui) & 4095], x1 = rg[(end - PR + ui + 1) & 4095];
            const double y = (x0 + (x1 - x0) * uf) * recLevel;
            const double w = std::min(1.0, u / FADE);
            const int idx = (int)(tp & m); const double pre = preLevel;
            b[idx] = (float)softclip(b[idx] * (1 - w + w * pre) + y * w);
            if (idx < maxLoop) { if (idx >= hd.hiWater) hd.hiWater = idx + 1; const int bin = (int)(idx / binSize); const float av = std::fabs(b[idx]); if (av > hd.ov[bin]) hd.ov[bin] = av; }
            else if (idx < hd.tailLo) hd.tailLo = idx;
        }
        const int nb = (m + 1) >> 8;
        for (long long blk = ((long long)std::min(P0, now) >> 8) - 1; blk <= ((long long)std::max(P0, now) >> 8) + 1; blk++) computeFeat(hd, (int)(blk & (nb - 1)));
        hd.hardReset(now);
    }
    ovDirty = true;
    playing = true; rec = true; recRamp = 1;
}

double TapeVoice::readPS(const Head& hd, double ph) const {
    const double W = hd.psWin * sr, d = std::fmod(hd.psD, W), d2 = std::fmod(d + W * 0.5, W);
    const double w1 = std::sin(PI * d / W), w2 = std::sin(PI * d2 / W);
    return readHerm(hd.buf, ph + d - W * 0.5) * w1 * w1 + readHerm(hd.buf, ph + d2 - W * 0.5) * w2 * w2;
}
void TapeVoice::psStep(Head& hd, double gc) {
    hd.ps += (hd.psT - hd.ps) * gc;
    const double W = hd.psWin * sr;
    hd.psD += hd.rate * (hd.ps - 1); hd.psD -= std::floor(hd.psD / W) * W;
    const double wet = (hd.psT != 1 || std::fabs(hd.ps - 1) > 0.003) ? 1 : 0;
    hd.psMix += (wet - hd.psMix) * 0.0015;
    if (!wet && hd.psMix < 1e-3) { hd.psMix = 0; hd.ps = 1; }
}

void TapeVoice::pickStut() {
    sLen = std::max(96, (int)std::round(sSize * sr * (1 + (rnd() * 2 - 1) * sJit)));
    sPos = sExact ? sAnchor : wrapIntoLoop(sAnchor + (rnd() - 0.5) * 0.2 * sr); sAge = 0;
}
void TapeVoice::pickMicro(Head& hd) {
    const double len = loopEnd - loopStart;
    const double base = microSize ? microSize * (0.75 + rnd() * 0.5) : 0.05 + rnd() * 0.2;
    const double sz = std::min(len, std::max(0.02, base) * sr);
    double st = microStart + (rnd() * 0.06 - 0.03) * sr;
    st = std::max(loopStart, std::min(st, loopEnd - sz));
    hd.mS = st; hd.mE = st + sz;
}

// ───────── audio ─────────
void TapeVoice::process(const float* iL, const float* iR, float* oL, float* oR, int n) {
    if (rOn) {
        resWork();
        rCount += n;
        if (rCount >= SH) { rCount -= SH; rBase = rRead + SH; rStage = 1; }
        if (rMixT == 0 && rMix < 0.003) { rOn = false; rMix = 0; std::fill(rOut[0].begin(), rOut[0].end(), 0.f); std::fill(rOut[1].begin(), rOut[1].end(), 0.f); }
    }
    if (hOn) {
        if (hStage == 1) { ghostIn(); hStage = 2; }
        else if (hStage == 2) { ghostOut(hBase); hStage = 0; }
        hCount += n;
        if (hCount >= GH) { hCount -= GH; hInEnd = hW; hBase = hRead + GH; hStage = 1; }
        if (hMixT == 0 && hMix < 0.003) { hOn = false; hMix = 0; std::fill(hOut[0].begin(), hOut[0].end(), 0.f); std::fill(hOut[1].begin(), hOut[1].end(), 0.f); }
    }
    if (microOn) { microCount += n; if (microCount >= 0.04 * sr) { microCount = 0; for (auto& hd : heads) pickMicro(hd); } }
    const double rateCoef = rateSlew <= 0 ? 1 : 1 - std::exp(-6.9 / (rateSlew * sr));   // as softcut rate_slew_time: within −60 dB of the new speed after rateSlew s
    const double panCoef = 1 - std::exp(-1 / (0.25 * sr * 0.25));
    const double lvlCoef = 1 - std::exp(-1 / (0.01 * sr));
    const double gCoef = 1 - std::exp(-1 / (0.25 * sr));
    const double rCoef = 1 - std::exp(-1 / (0.4 * sr));
    const double hCoef = 1 - std::exp(-1 / (0.3 * sr));
    const double gNorm = gShards ? 0.75 : 1 / std::sqrt(std::max(1.0, gDensity * gSize));
    const std::vector<float>& bL = heads[0].buf; const std::vector<float>& bR = heads[1].buf;
    double loopLenS = (loopEnd - loopStart) / sr;                      // a crossfade never longer than half the loop: fades longer than a short
    if (microOn) for (const auto& hd : heads) loopLenS = std::min(loopLenS, (hd.mE - hd.mS) / sr);   // loop would pile up at every wrap (+4 dB, peaks ×3)
    const double fadeT = std::min(fadeTime, 0.5 * loopLenS);
    const double fadeInc = fadeT <= 0 ? 1 : 1 / (fadeT * sr);
    const double fastInc = std::max(fadeInc, 1 / (0.003 * sr));
    const double dcDecay = std::exp(-1 / (0.002 * sr / 4.6));        // declick: gone (−40 dB) in 2 ms      // 3 ms fade-in (loop wraps; every jump in CLOCK)
    const double recCoef = 1 - std::exp(-1 / (0.0015 * sr));          // punch in/out over ≈1.5 ms (was the 10 ms level smoothing)
    const double psGC = psGlide <= 0 ? 1 : 1 - std::exp(-1 / (psGlide * sr * 0.25));
    const double detRel = std::exp(-1 / (0.05 * sr));
    const double envAtkC = 1 - std::exp(-1 / (envAtk * sr * 0.25));
    const double envRelC = 1 - std::exp(-1 / (envRel * sr * 0.25));
    const double postG = std::tan(PI * std::min(postHz, sr * 0.45) / sr);
    double preGs[2];
    for (int h = 0; h < 2; h++) {
        const double ar = std::min(1.0, std::fabs(heads[h].rate));
        const double fc = std::max(40.0, 18000 * ar);
        preGs[h] = std::tan(PI * std::min(fc, sr * 0.45) / sr);
    }

    for (int i = 0; i < n; i++) {
        const double inS[2] = { iL ? iL[i] : 0.0, iR ? iR[i] : (iL ? iL[i] : 0.0) };
        const double ia = std::max(std::fabs(inS[0]), std::fabs(inS[1]));
        if (ia > inPk) inPk = ia;
        det = ia > det ? ia : det * detRel;
        if (!gate && det > envThr) gate = true;
        else if (gate && det < envThr * 0.7) gate = false;
        if (thrArmed && det > thrThr) {
            thrArmed = false;
            thrStart(thrHasPos, thrPos);
            if (onThrHit) onThrHit(THR_PRE);
        }
        env += ((gate ? 1 : 0) - env) * (gate ? envAtkC : envRelC);
        vca += ((envOn ? env : 1) - vca) * lvlCoef;

        const double lvlTarget = playing ? volume : 0;
        outLvl += (lvlTarget - outLvl) * lvlCoef;
        const bool moving = playing || outLvl > 1e-4;
        const double recTarget = (rec && playing) ? 1 : 0;
        recRamp += (recTarget - recRamp) * recCoef;
        const bool recOn = recRamp > 1e-4;
        const double preEff = 1 - (1 - preLevel) * recRamp;
        const double recEff = recLevel * recRamp;

        double sumL = 0, sumR = 0;
        ringW++;
        for (int h = 0; h < 2; h++) {
            Head& hd = heads[h];
            const double x = svfLP(hd.pre, inS[h], preGs[h], 2);
            hd.hist[0] = hd.hist[1]; hd.hist[1] = hd.hist[2]; hd.hist[2] = hd.hist[3]; hd.hist[3] = (float)x;
            hd.ring[ringW & 4095] = (float)x;

            if (!moving) continue;
            hd.rate += (hd.target - hd.rate) * rateCoef;
            hd.pan += (hd.panT - hd.pan) * panCoef;

            double y = hd.dc; hd.dc *= dcDecay;                    // declick tail of a reused slot
            for (int si = 0; si < NSUB; si++) {
                Sub& s = hd.subs[si];
                if (s.state == 0) continue;
                const double g = std::sin(s.fade * PI * 0.5);
                s.last = g * (hd.psMix > 0 ? (hd.psMix < 1 ? readSample(hd, s.phase) * (1 - hd.psMix) : 0) + readPS(hd, s.phase) * hd.psMix : readSample(hd, s.phase));
                y += s.last;
                if (recOn) writeSpan(hd, s, preEff + (1 - preEff) * (1 - s.fade), recEff * s.fade);
                else s.wPrev = s.phase + hd.rate + hd.wOffset();
                s.phase += hd.rate;
                if (s.state == 1) { s.fade += s.fast ? fastInc : fadeInc; if (s.fade >= 1) { s.fade = 1; s.state = 2; s.wrapF = false; } }
                else if (s.state == 3) { s.fade -= fadeInc; if (s.fade <= 0) { s.fade = 0; s.state = 0; } }
            }
            if (hd.psT != 1 || hd.psMix > 0) psStep(hd, psGC);
            Sub& a = hd.subs[hd.act];
            if (a.state != 0 && a.state != 3) {
                // Loop wrap, crossfaded BEFORE the seam (symmetric equal-power, as softcut): the old pass fades out over the last
                // F of the loop while the new pass starts F before the loop start, so it is at full level exactly at the loop start
                // (the first transient intact) and nothing doubles up after the seam.
                const double lS = microOn ? hd.mS : loopStart, lE = microOn ? hd.mE : loopEnd;
                const double F = std::min(fadeT * sr * std::fabs(hd.rate), 0.5 * (lE - lS));
                if (a.phase < lS - sr || a.phase > lE + sr) hd.jump(wrapIntoLoop(a.phase, lS, lE));            // far outside (loop moved)
                else if (hd.rate >= 0 && a.phase >= lE - F) { hd.jump(lS - (lE - a.phase)); hd.subs[hd.act].wrapF = true; }
                else if (hd.rate < 0 && a.phase < lS + F) { hd.jump(lE + (a.phase - lS)); hd.subs[hd.act].wrapF = true; }
            }
            y = svfLP(hd.post, y, postG, 1.414);
            const double ang = (hd.pan + 1) * PI * 0.25;
            sumL += y * std::cos(ang); sumR += y * std::sin(ang);
        }
        if (gMixT > 0 || gMix > 1e-4) {
            gMix += (gMixT - gMix) * gCoef;
            if (gMixT > 0 && moving && --gNext <= 0) { spawnGrain(); gNext = sr / gDensity * (0.4 + rnd() * 1.2); }
            double gl = 0, gr = 0;
            for (auto& g : grains) {
                if (!g.on) continue;
                const double w = g.fade ? std::min({ 1.0, g.age / g.fade, (g.len - g.age) / g.fade }) : 0.5 - 0.5 * std::cos(2 * PI * g.age / g.len);
                gl += readHerm(bL, g.pos) * w * g.pl; gr += readHerm(bR, g.pos) * w * g.pr;
                g.pos += g.rate; if (++g.age >= g.len) g.on = false;
            }
            sumL = sumL * (1 - gMix) + gl * gNorm * 2.4 * gMix;
            sumR = sumR * (1 - gMix) + gr * gNorm * 2.4 * gMix;
        }
        if (sOn) {
            if (sKill) { sE *= 0.997; if (sE < 1e-3) { sOn = false; sE = 0; } }
            else { const double t = std::min(1.0, sEI++ / sEN), tgt = sEA + (sEB - sEA) * t; sE += (tgt - sE) * 0.01; }
            const int a = sAge, L = sLen, ed = std::min(48, L >> 2);
            const double w = std::min({ 1.0, (double)(a + 1) / ed, (double)(L - a) / ed });
            const double ph = sPos + a;
            const double sl = readHerm(bL, ph) * w, sr2 = readHerm(bR, ph) * w;
            if (sHasEnv) sEnv.n++;
            if (++sAge >= L) { sAge = 0; if (sHasEnv) stutEnvStep(); if ((sHopN += L) >= sHop * sr) { sHopN = 0; pickStut(); } }
            sumL = sumL * (1 - sE) + sl * 1.2 * sE;
            sumR = sumR * (1 - sE) + sr2 * 1.2 * sE;
        }
        if (rOn) {
            rMix += (rMixT - rMix) * rCoef;
            const int j = rRead & (SN * 2 - 1);
            const double rl = rOut[0][j], rr = rOut[1][j]; rOut[0][j] = 0; rOut[1][j] = 0; rRead++;
            sumL = sumL * (1 - rMix) + rl * 1.4 * rMix;
            sumR = sumR * (1 - rMix) + rr * 1.4 * rMix;
        }
        if (hOn) {
            hMix += (hMixT - hMix) * hCoef;
            const int M2 = GN * 2 - 1, wj = hW & M2; hIn[0][wj] = (float)inS[0]; hIn[1][wj] = (float)inS[1]; hW++;
            const int j = hRead & M2;
            const double hl = hOut[0][j], hr = hOut[1][j]; hOut[0][j] = 0; hOut[1][j] = 0; hRead++;
            sumL = sumL * (1 - hMix) + hl * hMix;
            sumR = sumR * (1 - hMix) + hr * hMix;
        }
        sumL = softclip(sumL * outLvl * vca); sumR = softclip(sumR * outLvl * vca);
        oL[i] = (float)sumL; if (oR != oL) oR[i] = (float)sumR;
        const double oa = std::max(std::fabs(sumL), std::fabs(sumR));
        if (oa > outPk) outPk = oa;
    }

    statusCount += n;
    if (statusCount >= sr / 30) {
        statusCount = 0;
        if (sOn && sE > 0.5) { status.phase[0] = status.phase[1] = (sPos + sAge) / sr; }
        else for (int h = 0; h < 2; h++) status.phase[h] = heads[h].subs[heads[h].act].phase / sr;
        for (int h = 0; h < 2; h++) status.rate[h] = heads[h].rate;
        status.inPk = inPk; status.outPk = outPk;
        status.loop[0] = loopStart / sr; status.loop[1] = loopEnd / sr;
        status.env = envOn ? env : -1; status.gate = gate;
        status.recRamp = recRamp;
        { const int b0 = (int)(loopStart / binSize), b1 = std::min(BINS - 1, (int)(loopEnd / binSize)); float mx = 0;
          for (int b = b0; b <= b1; b++) mx = std::max(mx, heads[0].ov[(size_t)b]); status.tapePk = mx; }
        inPk = 0; outPk = 0;
        if (ovDirty && ++ovCount >= 2) { ovCount = 0; ovDirty = false; status.ovReady = true; status.ovVersion++; }
    }
}

} // namespace bxl
