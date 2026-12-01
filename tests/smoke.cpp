// Headless smoke test: record 1 s of a tone into voice 1, play it back, send it to the delay, check the levels.
#include "../Source/PluginProcessor.h"
#include <cstdio>
struct FakeHead : juce::AudioPlayHead { double ppq = 0; juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm(120); p.setPpqPosition(ppq); p.setIsPlaying(true); return p; } };
int main() {
  juce::ScopedJuceInitialiser_GUI init;
  BarometerProcessor p; FakeHead head; p.setPlayHead(&head);
  const double sr = 48000; const int B = 256; p.setPlayConfigDetails(2, 2, sr, B); p.prepareToPlay(sr, B);
  juce::AudioBuffer<float> buf(2, B); juce::MidiBuffer midi; long long t = 0;
  auto run = [&](double secs, bool tone) { float pk = 0; for (int b = 0; b < secs * sr / B; b++) {
      for (int i = 0; i < B; i++) { const float v = tone ? 0.4f * (float)std::sin(2 * 3.14159265 * 440 * (double)(t + i) / sr) : 0.f; buf.setSample(0, i, v); buf.setSample(1, i, v); }
      t += B; head.ppq = (double)t / sr * 2; p.processBlock(buf, midi); pk = std::max(pk, buf.getMagnitude(0, B)); } return pk; };
  p.push({ 0, C_LOOP, 0, 1 }); p.push({ 0, C_PLAY, 1 }); p.push({ 0, C_REC, 1 });
  const float a = run(1.0, true);
  p.push({ 0, C_REC, 0 });
  const float b = run(1.0, false);
  p.push({ 0, C_SEND, 1 }); p.push({ 0, C_PLAY, 0 });
  const float c = run(0.3, false);   // fades out; delay keeps echoing
  const float d = run(0.6, false);
  std::printf("rec+play %.3f | playback (input silent) %.3f | after stop %.3f | delay tail %.3f | bpm %.1f\n", a, b, c, d, p.hostBpm.load());
  const bool ok = b > 0.1f && d > 0.01f; std::printf(ok ? "SMOKE OK\n" : "SMOKE FAIL\n"); return ok ? 0 : 1;
}
