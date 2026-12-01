// C++ runner for the same scenario
#include "../Source/dsp/TapeVoice.h"
#include <fstream>
#include <sstream>
#include <string>
#include <cstdio>
using namespace bxl;
int main() {
  const double sr = 48000; const int B = 128; TapeVoice p(sr, 0x9E3779B97F4A7C15ull);
  std::ifstream f("scenario.txt"); std::string line; std::vector<std::vector<std::string>> sc;
  while (std::getline(f, line)) { if (line.empty() || line[0] == '#') continue; std::istringstream ss(line); std::vector<std::string> v; std::string w; while (ss >> w) v.push_back(w); sc.push_back(v); }
  auto num = [](const std::string& s) { return std::stod(s); };
  auto cmd = [&](const std::vector<std::string>& c) {
    std::vector<double> a; for (size_t i = 2; i < c.size(); i++) { try { a.push_back(std::stod(c[i])); } catch (...) { a.push_back(0); } }
    const std::string& k = c[1];
    if (k == "loop") p.loop(a[0], a[1]);
    else if (k == "p") { static const char* names[] = { "volume","recLevel","pre","filter","rateSlew","fade","quality","panL","panR","playing","rec","envOn","envThr","envAtk","envRel" };
      for (int i = 0; i < 15; i++) if (c[2] == names[i]) p.param((TapeVoice::P)i, num(c[3])); }
    else if (k == "rate") p.setRate(-1, a[0], a[1]);
    else if (k == "jump") p.jump(-1, a[0], a[1]);
    else if (k == "pitch") p.pitch(a[0], a[1], a[2]);
    else if (k == "stut") { StutCmd m; m.on = a[0] != 0; if (m.on) { m.exact = a[1] != 0; m.resume = a[2] != 0; m.size = a[3]; m.hop = a[4]; m.jit = a[5]; m.dur = a[6]; m.shape = (int)a[7]; } p.stut(m); }
    else if (k == "grain") { GrainCmd m; m.on = a[0] != 0; if (m.on) { m.density = a[1]; m.size = a[2]; m.spray = a[3]; m.rev = a[4]; m.width = a[5]; m.detune = a[6]; m.rates = { 1, 2 }; m.shards = a[7] != 0; if (m.shards) { m.hasSieve = true; m.sieveLo = 0.1; m.sieveHi = 0.9; } } p.grain(m); }
    else if (k == "res") { if (a[0]) p.res(true, 1, a[1], a[2], a[3]); else p.res(false); }
    else if (k == "ghost") { if (a[0]) p.ghost(true, 1, a[1]); else p.ghost(false); }
    else if (k == "micro") p.micro(a[0] != 0, true, 0.5, 0);
    else if (k == "stutenv") p.stutEnv(false, (int)a[0], a[1], a[2]);
    else if (k == "stutenv_rel") p.stutEnv(true);
  };
  double end = 0; for (auto& c : sc) if (c[1] == "end") end = num(c[0]);
  const int N = (int)std::lround(end * sr / B); std::vector<float> out((size_t)N * B * 2); size_t ci = 0; long long t = 0;
  std::vector<float> iL(B), iR(B), oL(B), oR(B);
  for (int b = 0; b < N; b++) {
    while (ci < sc.size() && sc[ci][1] != "end" && std::lround(num(sc[ci][0]) * sr / B) <= b) cmd(sc[ci++]);
    for (int k = 0; k < B; k++) { const double tt = (double)(t + k) / sr;
      const double v = 0.3 * std::sin(2 * PI * 220 * tt) + 0.2 * std::sin(2 * PI * 1330 * tt + std::sin(tt * 3)) * (0.5 + 0.5 * std::sin(tt * 1.7)) + (std::fmod(tt, 1.3) < 0.02 ? 0.6 : 0);
      iL[k] = (float)v; iR[k] = (float)(v * 0.8); }
    t += B;
    p.process(iL.data(), iR.data(), oL.data(), oR.data(), B);
    for (int k = 0; k < B; k++) { out[((size_t)b * B + k) * 2] = oL[k]; out[((size_t)b * B + k) * 2 + 1] = oR[k]; }
  }
  std::ofstream o("out_cpp.f32", std::ios::binary); o.write((const char*)out.data(), out.size() * 4); printf("cpp done %d\n", N * B);
}
