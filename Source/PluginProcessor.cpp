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
        bxl::TapeVoice* raw[NVX];
        for (int v = 0; v < NVX; v++) { voices[v] = std::make_unique<bxl::TapeVoice>(sr, 0x9E3779B97F4A7C15ull + (uint64_t)v * 7919); raw[v] = voices[v].get(); }
        ctl = std::make_unique<bxl::Controller>(sr);
        ctl->attach(raw);
        for (int v = 0; v < NVX; v++) voices[v]->onThrHit = [this, v](double pre) { ctl->onThrHit(v, pre); };
        delay = std::make_unique<bxl::DelayEngine>(sr);
        delay->engine(true);
        const double len[2] = { 0.375, 0.5 }, rate[2] = { 1, 1 };
        delay->otis(len, rate, 0.1);
        lastTick = INT32_MIN;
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
    const int v = juce::jlimit(0, NVX - 1, c.voice); auto& C = *ctl;
    switch (c.type) {
        case C_ACTION: { bxl::Action a; a.k = (char)(int)c.a; a.up = c.b != 0; C.userAction(v, a); break; }
        case C_RATEKEY: { bxl::Action a; a.k = 0; a.r = (int)c.a; C.userAction(v, a); break; }
        case C_PLAY_TOGGLE: C.togglePlay(v); break;
        case C_REC_DOWN: C.recDown(v); break;
        case C_REC_UP: C.recUp(v); break;
        case C_CLR_DOWN: C.clearDown(v); break;
        case C_CLR_UP: C.clearUp(v); break;
        case C_ENV: C.toggleEnv(v); break;
        case C_GREC: C.toggleGestRec(v); break;
        case C_GPLAY: C.toggleGestPlay(v); break;
        case C_DIV: C.cycleDiv(v, (int)c.a); break;
        case C_PARAM: C.setParam(v, (int)c.a, c.b); break;
        case C_SETLOOP: C.setLoop(v, c.a, c.b); break;
        case C_QUANT: C.setQuant(c.a != 0); break;
        case C_SEND: sends[v] = c.a; break;
        case C_MON: monOn = c.a != 0; monLvl = c.b; break;
        case C_DLY_TIME: { const double s[2] = { c.a, c.b }; delay->time(s, 0); const double l[2] = { c.a, c.b }; delay->otis(l, nullptr, -1); break; }
        case C_DLY_FB: delay->fb(c.a, c.b); break;
        case C_DLY_ENGINE: delay->engine(c.a != 0); break;
        case C_DLY_OTIS_RATE: { const double r[2] = { c.a, c.a }; delay->otis(nullptr, r, -1); break; }
        case C_MODE: { const auto m = (bxl::Mode)juce::jlimit(0, 2, (int)c.a); C.setMode(m); delay->engine(m != bxl::MODE_CLOCK); break; }
        case C_PG: C.pgKey((int)c.a, c.b != 0); break;
        case C_ARM: C.toggleArm(v); break;
        case C_PRESSURE: C.setPressure(v, (int)c.a); break;
        case C_CK_KEY: C.clockKey(v, (char)(int)c.a, c.b != 0); break;
        case C_CK_NOTE: C.ckNote(v, (int)c.a); break;
        default: break;
    }
}

void BarometerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    if (n > vbuf.getNumSamples()) { inBuf.setSize(2, n, false, false, true); vbuf.setSize(2, n, false, false, true); sendBuf.setSize(2, n, false, false, true); dlyOut.setSize(2, n, false, false, true); }
    auto& C = *ctl;
    C.update((double)sampleClock / sr * 1000);
    { int s1, n1, s2, n2; fifo.prepareToRead(fifo.getNumReady(), s1, n1, s2, n2);
      for (int i = 0; i < n1; i++) apply(cmds[(size_t)(s1 + i)]);
      for (int i = 0; i < n2; i++) apply(cmds[(size_t)(s2 + i)]);
      fifo.finishedRead(n1 + n2); }

    // host transport → controller clock (24 PPQN ticks, at their exact sample)
    bool playing = false; double bpm = 0, ppq = 0; bool hasPpq = false;
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) {
        if (auto b = pos->getBpm()) bpm = *b;
        if (auto q = pos->getPpqPosition()) { ppq = *q; hasPpq = true; }
        playing = pos->getIsPlaying();
    }
    C.hostState(playing && hasPpq, bpm);
    const double tickF = ppq * bxl::PPQN, ticksPerSample = (bpm > 0 ? bpm : 120) / 60.0 * bxl::PPQN / sr;
    int nextTick = (int)std::ceil(tickF - 1e-7);
    if (playing && hasPpq && nextTick <= lastTick && nextTick > lastTick - 2) nextTick = lastTick + 1;   // never fire a tick twice
    auto tickOffset = [&](int k) { return (int)std::floor((k - tickF) / ticksPerSample + 1e-7); };

    const float* inL = buffer.getReadPointer(0);
    const float* inR = getTotalNumInputChannels() > 1 ? buffer.getReadPointer(1) : inL;
    float ip = 0; for (int i = 0; i < n; i++) ip = std::max({ ip, std::abs(inL[i]), std::abs(inR[i]) });
    inBuf.copyFrom(0, 0, inL, n); inBuf.copyFrom(1, 0, inR, n);
    sendBuf.clear(0, n); buffer.clear();

    int pos = 0;
    while (pos < n) {
        if (playing && hasPpq) while (tickOffset(nextTick) <= pos) { C.update((double)(sampleClock + pos) / sr * 1000); C.tickPos = tickF + pos * ticksPerSample; C.clockTick(nextTick); lastTick = nextTick; nextTick++; }
        int chunk = std::min(n - pos, 128);
        if (playing && hasPpq) { const int to = tickOffset(nextTick); if (to > pos) chunk = std::min(chunk, to - pos); }
        C.update((double)(sampleClock + pos) / sr * 1000);
        C.tickPos = tickF + pos * ticksPerSample;   // exact song position (ticks) at this chunk: CLOCK mode's timeline
        for (int v = 0; v < NVX; v++) {
            voices[v]->process(inBuf.getReadPointer(0, pos), inBuf.getReadPointer(1, pos), vbuf.getWritePointer(0, pos), vbuf.getWritePointer(1, pos), chunk);
            for (int c = 0; c < 2; c++) {
                buffer.addFrom(c, pos, vbuf, c, pos, chunk);
                if (sends[v] > 0) sendBuf.addFrom(c, pos, vbuf, c, pos, chunk, (float)sends[v]);
            }
            voiceOut[v] = std::max(voiceOut[v], (double)vbuf.getMagnitude(0, pos, chunk));
        }
        pos += chunk;
    }
    sampleClock += n;
    if (!(playing && hasPpq)) lastTick = INT32_MIN;

    delay->process(sendBuf.getReadPointer(0), sendBuf.getReadPointer(1), dlyOut.getWritePointer(0), dlyOut.getWritePointer(1), n);
    for (int c = 0; c < 2; c++) buffer.addFrom(c, 0, dlyOut, c, 0, n);
    // MONITOR: the live input straight to the output (as in the browser version), level-smoothed
    const float mt = monOn ? (float)monLvl : 0.f;
    if (mt > 0 || monG > 1e-4f) { buffer.addFromWithRamp(0, 0, inBuf.getReadPointer(0), n, monG, mt); buffer.addFromWithRamp(1, 0, inBuf.getReadPointer(1), n, monG, mt); }
    monG = mt;
    inPk = std::max(inPk, ip);
    outPk = std::max(outPk, std::max(buffer.getMagnitude(0, 0, n), buffer.getMagnitude(1, 0, n)));
    publish(bpm, ppq);
}

void BarometerProcessor::publish(double bpm, double ppq) {
    const juce::SpinLock::ScopedTryLockType lk(uiLock);
    if (!lk.isLocked()) return;                       // the UI is reading: skip this block, next one updates
    const auto& C = *ctl;
    for (int v = 0; v < NVX; v++) {
        const auto& vo = C.vc[v]; auto& u = ui.v[v]; const auto& st = voices[v]->status;
        u.playing = vo.playing; u.rec = vo.rec; u.envOn = vo.envOn; u.thrArmed = vo.thrArmed; u.micro = vo.micro; u.stut = vo.stut;
        u.gRec = vo.gs.rec; u.gPlay = vo.gs.play; u.gQuant = vo.gs.quant; u.gN = vo.gs.nev; u.gLenT = vo.gs.lenT; u.gLen = vo.gs.len;
        u.recArm = vo.recArm; u.div = vo.div; u.bpos = vo.bpos; u.hr[0] = vo.hr[0]; u.hr[1] = vo.hr[1];
        u.loopS = vo.loopS; u.loopE = vo.loopE; u.phase = st.phase[0]; u.tapePk = st.tapePk; u.env = st.env;
        u.out = std::max(u.out, voiceOut[v]); voiceOut[v] = 0;
        for (int p = 0; p < bxl::NUM_PARAMS; p++) u.params[p] = vo.params[p];
        for (int k = 0; k < bxl::NUM_COMMANDS; k++) u.flash[k] = vo.flash[k];
        u.armed = vo.armed; u.pressure = vo.pressure; u.seqActive = vo.seq.active; u.seqCell = vo.seq.cell;
        u.seqStep = vo.seq.active && vo.seq.i >= 0 && vo.seq.i < vo.seq.n ? (int)vo.seq.steps[vo.seq.i].type : -1;
        const auto& c = vo.ck; u.ckNv = c.nv; u.ckHalf = c.half; u.ckGlide = c.glide; u.ckQi = c.qi; u.ckPair = c.pair; u.ckDot = c.dot; u.ckTri = c.tri;
        u.ckPitch = c.pitchOn; u.ckShuffle = c.shuffle; u.ckRoll = c.roll; u.ckFreeze = c.freezeOn; u.ckCombo = c.combo; u.ckPv[0] = c.pv[0]; u.ckPv[1] = c.pv[1];
        for (int k = 0; k < bxl::NUM_CK; k++) { u.ckFlash[k] = c.flash[k]; u.ckHeld[k] = c.held[(int)bxl::CLOCK_KEYS[k]]; }
    }
    ui.mode = C.mode;
    for (int c = 0; c < 64; c++) { ui.pgLvl[c] = (float)C.cellLevel(c); ui.pgFlash[c] = (float)C.cellFlash(c); ui.pgLatched[c] = C.pg[c].latched; }
    ui.quant = C.quant; ui.hostPlaying = C.hostPlaying; ui.monOn = monOn; ui.bpm = bpm; ui.ppq = ppq; ui.tick = C.tick;
    ui.inPk = std::max(ui.inPk, inPk); ui.outPk = std::max(ui.outPk, outPk); inPk = outPk = 0;
}
UiState BarometerProcessor::readUi() {
    const juce::SpinLock::ScopedLockType lk(uiLock);
    UiState s = ui;
    ui.inPk = ui.outPk = 0; for (auto& v : ui.v) v.out = 0;   // peaks since the last read
    return s;
}

juce::String BarometerProcessor::cellsJson() {
    if (!ctl) return "[]";
    juce::Array<juce::var> cells;
    for (int c = 0; c < 64; c++) {
        juce::Array<juce::var> vars;
        for (int k = 0; k < 3; k++) { juce::StringArray st; const auto& cv = ctl->cells[c][k]; for (int i = 0; i < cv.n; i++) st.add(bxl::STEP_NAMES[cv.t[i]]); vars.add(st.joinIntoString(" → ")); }
        cells.add(vars);
    }
    return juce::JSON::toString(cells, true);
}

// State: versioned from the start, so sets saved with this build still open after updates
void BarometerProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree s("BarometerXL"); s.setProperty("version", kStateVersion, nullptr);
    for (int v = 0; v < NVX; v++) { juce::ValueTree t("voice"); t.setProperty("send", sends[v], nullptr); s.appendChild(t, nullptr); }
    juce::MemoryOutputStream os(dest, false); s.writeToStream(os);
}
void BarometerProcessor::setStateInformation(const void* data, int size) {
    auto s = juce::ValueTree::readFromData(data, (size_t)size);
    if (!s.isValid()) return;
    for (int v = 0; v < NVX && v < s.getNumChildren(); v++) push({ v, C_SEND, (double)s.getChild(v).getProperty("send", 0.0) });
}

#ifndef BXL_NO_EDITOR
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BarometerProcessor(); }
#else
juce::AudioProcessorEditor* BarometerProcessor::createEditor() { return nullptr; }
#endif
