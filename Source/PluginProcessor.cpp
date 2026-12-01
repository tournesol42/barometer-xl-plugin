#include "PluginProcessor.h"
#ifndef BXL_NO_EDITOR
#include "PluginEditor.h"
#endif

BarometerProcessor::BarometerProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}

bool BarometerProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto out = l.getMainOutputChannelSet(), in = l.getMainInputChannelSet();
    if (out != juce::AudioChannelSet::stereo()) return false;
    return in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void BarometerProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    // the engine is rebuilt only when the sample rate changes (the tapes survive transport / buffer-size changes)
    if (!delay || sampleRate != sr) {
        sr = sampleRate;
        for (int v = 0; v < NV; v++) {
            voices[v] = std::make_unique<bxl::TapeVoice>(sr, 0x9E3779B97F4A7C15ull + (uint64_t)v * 7919);
            voices[v]->loop(0, 8);
            voices[v]->param(bxl::TapeVoice::P::pre, 0.7);
        }
        delay = std::make_unique<bxl::DelayEngine>(sr);
        delay->engine(true);
        const double len[2] = { 0.375, 0.5 }, rate[2] = { 1, 1 };
        delay->otis(len, rate, 0.1);
    }
    maxBlock = samplesPerBlock;
    inBuf.setSize(2, samplesPerBlock); vbuf.setSize(2, samplesPerBlock); sendBuf.setSize(2, samplesPerBlock); dlyOut.setSize(2, samplesPerBlock);
}

void BarometerProcessor::push(const Cmd& c) {
    int s1, n1, s2, n2; fifo.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0) cmds[(size_t)s1] = c; else if (n2 > 0) cmds[(size_t)s2] = c;
    fifo.finishedWrite(n1 + n2);
}

void BarometerProcessor::apply(const Cmd& c) {
    using P = bxl::TapeVoice::P;
    const int v = juce::jlimit(0, NV - 1, c.voice); auto& vo = *voices[v];
    switch (c.type) {
        case C_PLAY: playing[v] = c.a != 0; vo.param(P::playing, playing[v]); break;
        case C_REC: recording[v] = c.a != 0; vo.param(P::rec, recording[v]); break;
        case C_CLEAR: vo.clear(); break;
        case C_RATE: vo.setRate(-1, c.a, c.b); break;
        case C_SEND: sends[v] = c.a; break;
        case C_LOOP: vo.loop(c.a, c.b); vui[v].loopE = (float)c.b; break;
        case C_DLY_TIME: { const double s[2] = { c.a, c.b }; delay->time(s, 0); const double l[2] = { c.a, c.b }; delay->otis(l, nullptr, -1); break; }
        case C_DLY_FB: delay->fb(c.a, c.b); break;
        case C_DLY_ENGINE: delay->engine(c.a != 0); break;
        case C_MON: monOn = c.a != 0; monLvl = c.b; monitorOn = monOn; break;
        case C_DLY_OTIS_RATE: { const double r[2] = { c.a, c.a }; delay->otis(nullptr, r, -1); break; }
        default: break;
    }
}

void BarometerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    { int s1, n1, s2, n2; fifo.prepareToRead(fifo.getNumReady(), s1, n1, s2, n2);
      for (int i = 0; i < n1; i++) apply(cmds[(size_t)(s1 + i)]);
      for (int i = 0; i < n2; i++) apply(cmds[(size_t)(s2 + i)]);
      fifo.finishedRead(n1 + n2); }

    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) {
        if (auto b = pos->getBpm()) hostBpm = *b;
        if (auto q = pos->getPpqPosition()) hostPpq = *q;
        hostPlaying = pos->getIsPlaying();
    }
    if (n > vbuf.getNumSamples()) { inBuf.setSize(2, n, false, false, true); vbuf.setSize(2, n, false, false, true); sendBuf.setSize(2, n, false, false, true); dlyOut.setSize(2, n, false, false, true); }

    const float* inL = buffer.getReadPointer(0);
    const float* inR = getTotalNumInputChannels() > 1 ? buffer.getReadPointer(1) : inL;
    float ip = 0; for (int i = 0; i < n; i++) ip = std::max({ ip, std::abs(inL[i]), std::abs(inR[i]) });
    // copy the input: the voices write their output into the same buffer afterwards
    auto& in = inBuf; in.copyFrom(0, 0, inL, n); in.copyFrom(1, 0, inR, n);
    sendBuf.clear(0, n);
    buffer.clear();
    for (int v = 0; v < NV; v++) {
        voices[v]->process(in.getReadPointer(0), in.getReadPointer(1), vbuf.getWritePointer(0), vbuf.getWritePointer(1), n);
        for (int c = 0; c < 2; c++) {
            buffer.addFrom(c, 0, vbuf, c, 0, n);
            if (sends[v] > 0) sendBuf.addFrom(c, 0, vbuf, c, 0, n, (float)sends[v]);
        }
        vui[v].phase = (float)voices[v]->status.phase[0];
        vui[v].tape = (float)voices[v]->status.tapePk; vui[v].recRamp = (float)voices[v]->status.recRamp;
        vui[v].out = std::max(vui[v].out.load(), vbuf.getMagnitude(0, 0, n));
        vui[v].playing = playing[v]; vui[v].rec = recording[v];
    }
    delay->process(sendBuf.getReadPointer(0), sendBuf.getReadPointer(1), dlyOut.getWritePointer(0), dlyOut.getWritePointer(1), n);
    for (int c = 0; c < 2; c++) buffer.addFrom(c, 0, dlyOut, c, 0, n);
    // MONITOR: the live input straight to the output (as in the browser version), level-smoothed
    const float mt = monOn ? (float)monLvl : 0.f;
    if (mt > 0 || monG > 1e-4f) { buffer.addFromWithRamp(0, 0, in.getReadPointer(0), n, monG, mt); buffer.addFromWithRamp(1, 0, in.getReadPointer(1), n, monG, mt); }
    monG = mt;
    inPeak = std::max(inPeak.load(), ip);
    outPeak = std::max(outPeak.load(), std::max(buffer.getMagnitude(0, 0, n), buffer.getMagnitude(1, 0, n)));
}

// State: versioned from the start, so sets saved with this build still open after updates
void BarometerProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree s("BarometerXL"); s.setProperty("version", kStateVersion, nullptr);
    for (int v = 0; v < NV; v++) { juce::ValueTree t("voice"); t.setProperty("send", sends[v], nullptr); s.appendChild(t, nullptr); }
    juce::MemoryOutputStream os(dest, false); s.writeToStream(os);
}
void BarometerProcessor::setStateInformation(const void* data, int size) {
    auto s = juce::ValueTree::readFromData(data, (size_t)size);
    if (!s.isValid()) return;
    for (int v = 0; v < NV && v < s.getNumChildren(); v++) push({ v, C_SEND, (double)s.getChild(v).getProperty("send", 0.0) });
}

#ifndef BXL_NO_EDITOR
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BarometerProcessor(); }
#else
juce::AudioProcessorEditor* BarometerProcessor::createEditor() { return nullptr; }
#endif
