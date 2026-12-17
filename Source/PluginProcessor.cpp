#include "PluginProcessor.h"
#ifndef BXL_NO_EDITOR
#include "PluginEditor.h"
#endif

BarometerProcessor::BarometerProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
    juce::PropertiesFile::Options o; o.applicationName = "Barometer XL"; o.filenameSuffix = ".settings"; o.folderName = "Days93"; o.osxLibrarySubFolder = "Application Support";
    settings = std::make_unique<juce::PropertiesFile>(o);
    grid = std::make_unique<GridLink>();
    grid->onKey = [this](int x, int y, bool down) { push({ down ? 1 : 0, C_GRID_KEY, (double)x, (double)y }); };
    grid->getLeds = [this](uint8_t* L) { const juce::SpinLock::ScopedLockType lk(uiLock); std::memcpy(L, ui.leds, 128); };
    startTimer(2000); timerCallback();
    // host parameters, 11 per lane ("L1 Filter" …); ranges as the sliders in the UI
    struct HP { const char* id; const char* name; int pid; float lo, hi, def; };
    static const HP hp[NHP] = {
        { "level", "Level", bxl::PR_VOLUME, 0, 1, 0.8f }, { "reclevel", "Rec Level", bxl::PR_RECLEVEL, 0, 1, 1 }, { "overdub", "Overdub", bxl::PR_PRE, 0, 1, 1 },
        { "filter", "Filter", bxl::PR_FILTER, 0, 1, 1 }, { "pan", "Pan", -1, -1, 1, 0 }, { "quality", "Quality", bxl::PR_QUALITY, 0, 1, 0 },
        { "rateslew", "Rate Slew", bxl::PR_RATESLEW, 0, 2, 0.1f }, { "fade", "Fade", bxl::PR_FADE, 0, 1, 0.05f },
        { "envthr", "Env Thr", bxl::PR_ENVTHR, -60, 0, -40 }, { "envatk", "Env Atk", bxl::PR_ENVATK, 0, 1, 0.303f }, { "envrel", "Env Rel", bxl::PR_ENVREL, 0, 1, 0.667f } };
    auto sec = [](double s) { return s < 1 ? juce::String(s * 1000, 0) + " ms" : juce::String(s, 2) + " s"; };
    for (int v = 0; v < bxl::NV; v++) for (int i = 0; i < NHP; i++) {
        const auto& d = hp[i];
        std::function<juce::String(float, int)> txt;
        switch (i) {
            case 3: txt = [](float x, int) { const double hz = 20 * std::pow(1000.0, (double)x); return hz < 1000 ? juce::String(hz, 0) + " Hz" : juce::String(hz / 1000, 1) + " kHz"; }; break;
            case 4: txt = [](float x, int) { const int p = juce::roundToInt(std::abs(x) * 100); return p == 0 ? juce::String("C") : (x < 0 ? "L" : "R") + juce::String(p); }; break;
            case 6: case 7: txt = [](float x, int) { return juce::String(x, 2) + " s"; }; break;
            case 8: txt = [](float x, int) { return juce::String(x, 1) + " dB"; }; break;
            case 9: txt = [sec](float x, int) { return sec(0.001 * std::pow(2000.0, (double)x)); }; break;
            case 10: txt = [sec](float x, int) { return sec(0.01 * std::pow(1000.0, (double)x)); }; break;
            default: txt = [](float x, int) { return juce::String(x, 2); }; break;
        }
        auto* p = new juce::AudioParameterFloat(juce::ParameterID{ "l" + juce::String(v + 1) + "_" + d.id, 1 }, "L" + juce::String(v + 1) + " " + d.name,
                                                juce::NormalisableRange<float>(d.lo, d.hi, 0.0f), d.def, juce::AudioParameterFloatAttributes().withStringFromValueFunction(txt));
        addParameter(p); hostP[(size_t)v][(size_t)i] = p; lastHost[(size_t)v][(size_t)i] = std::numeric_limits<float>::quiet_NaN();
    }
    // extras (appended: the ids above stay as they are in sets already saved)
    for (int v = 0; v < bxl::NV; v++) {
        const juce::String L = "L" + juce::String(v + 1) + " ", id = "l" + juce::String(v + 1) + "_";
        auto loopTxt = [this, v](bool move) { return [this, v, move](float x, int) {
            const auto u = peekUi(); const double len = u.v[v].tapeLen;
            if (len <= 0.05) return juce::String(x * 100, 0) + " %";
            if (move) { const double o = (x - 0.5) * 2 * len; return std::abs(o) < 0.005 ? juce::String("0.00 s") : (o > 0 ? "+" : "-") + juce::String(std::abs(o), 2) + " s"; }
            return juce::String(x * len, 2) + " s"; }; };
        auto* po = new juce::AudioParameterInt(juce::ParameterID{ id + "oct", 1 }, L + "Oct", -2, 2, 0,
                        juce::AudioParameterIntAttributes().withStringFromValueFunction([](int x, int) { return x > 0 ? "+" + juce::String(x) : juce::String(x); }));
        auto* ps = new juce::AudioParameterFloat(juce::ParameterID{ id + "send", 1 }, L + "Delay Send", juce::NormalisableRange<float>(0, 1), 0,
                        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float x, int) { return juce::String(x, 2); }));
        auto* pls = new juce::AudioParameterFloat(juce::ParameterID{ id + "loopstart", 1 }, L + "Loop Start", juce::NormalisableRange<float>(0, 1), 0,
                        juce::AudioParameterFloatAttributes().withStringFromValueFunction(loopTxt(false)));
        auto* ple = new juce::AudioParameterFloat(juce::ParameterID{ id + "loopend", 1 }, L + "Loop End", juce::NormalisableRange<float>(0, 1), 1,
                        juce::AudioParameterFloatAttributes().withStringFromValueFunction(loopTxt(false)));
        auto* pmv = new juce::AudioParameterFloat(juce::ParameterID{ id + "loopmove", 1 }, L + "Loop Move", juce::NormalisableRange<float>(0, 1), 0.5f,
                        juce::AudioParameterFloatAttributes().withStringFromValueFunction(loopTxt(true)));
        juce::RangedAudioParameter* ps5[NX] = { po, ps, pls, ple, pmv };
        for (int x = 0; x < NX; x++) { addParameter(ps5[x]); hostX[(size_t)v][(size_t)x] = ps5[x]; lastX[(size_t)v][(size_t)x] = std::numeric_limits<float>::quiet_NaN(); echoX[(size_t)v][(size_t)x] = std::numeric_limits<float>::quiet_NaN(); }
    }
    hostFb = new juce::AudioParameterFloat(juce::ParameterID{ "delay_feedback", 1 }, "Delay Feedback", juce::NormalisableRange<float>(0, 1), 0.5f,
                        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float x, int) { return juce::String(x, 2); }));
    addParameter(hostFb); lastFb = std::numeric_limits<float>::quiet_NaN();
}
void BarometerProcessor::touch(juce::RangedAudioParameter* p, double& gestEnd, float norm) {
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (gestEnd <= 0) p->beginChangeGesture();
    gestEnd = now + 300;
    p->setValueNotifyingHost(norm);
}
void BarometerProcessor::setExtraFromUi(int v, int x, double value, bool echo) {
    if (v < 0 || v >= bxl::NV || x < 0 || x >= NX) return;
    auto* p = hostX[(size_t)v][(size_t)x];
    const float real = p->convertFrom0to1(p->convertTo0to1((float)value));
    if (echo) echoX[(size_t)v][(size_t)x] = real;
    touch(p, gestEndX[(size_t)v][(size_t)x], p->convertTo0to1((float)value));
}
void BarometerProcessor::uiSetLoop(int v, double s, double e) {
    if (v < 0 || v >= bxl::NV) return;
    const double L = peekUi().v[v].tapeLen;
    if (L > 0.05) {
        setExtraFromUi(v, X_LS, juce::jlimit(0.0, 1.0, s / L), true);
        setExtraFromUi(v, X_LE, juce::jlimit(0.0, 1.0, e / L), true);
        setExtraFromUi(v, X_MOVE, 0.5, true);                 // the drag sets the window itself: no shift
    }
    push({ v, C_SETLOOP, s, e });
}
void BarometerProcessor::setFbFromUi(double value) { echoFb = (float)value; touch(hostFb, gestEndFb, hostFb->convertTo0to1((float)value)); }
int BarometerProcessor::hostIndexOfParam(int pid) {
    static const int map[bxl::NUM_PARAMS] = { 0, 1, 2, 3, -1, -1, 5, 6, 7, 8, 9, 10 };   // panL / panR → the PAN fader (slot 4)
    return pid >= 0 && pid < bxl::NUM_PARAMS ? map[pid] : -1;
}
void BarometerProcessor::setFromUi(int v, int i, double value) {
    if (v < 0 || v >= bxl::NV || i < 0 || i >= NHP) return;
    auto* p = hostP[(size_t)v][(size_t)i];
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (gestEnd[(size_t)v][(size_t)i] <= 0) p->beginChangeGesture();
    gestEnd[(size_t)v][(size_t)i] = now + 300;                       // the touch ends 300 ms after the last move
    p->setValueNotifyingHost(p->convertTo0to1((float)value));
}
void BarometerProcessor::endUiGestures() {
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (int v = 0; v < bxl::NV; v++) for (int i = 0; i < NHP; i++) { auto& g = gestEnd[(size_t)v][(size_t)i]; if (g > 0 && now >= g) { g = 0; hostP[(size_t)v][(size_t)i]->endChangeGesture(); } }
    for (int v = 0; v < bxl::NV; v++) for (int x = 0; x < NX; x++) { auto& g = gestEndX[(size_t)v][(size_t)x]; if (g > 0 && now >= g) { g = 0; hostX[(size_t)v][(size_t)x]->endChangeGesture(); } }
    if (gestEndFb > 0 && now >= gestEndFb) { gestEndFb = 0; hostFb->endChangeGesture(); }
}
BarometerProcessor::~BarometerProcessor() { stopTimer(); grid.reset(); for (auto& m : midiIns) m->stop(); }
void BarometerProcessor::timerCallback() {
    endUiGestures();
    // MIDI fader mapping: restore once the engine exists, save when it changes (encoded as ch*128+cc, −1 = none)
    if (ctl) {
        const UiState u = peekUi(); const int now = u.dly.o.hasMap ? u.dly.o.mapCh * 128 + u.dly.o.mapCc : -1;
        if (savedMap == -2) { const int m = settings->getIntValue("otisMidi", -1); savedMap = m; if (m >= 0 && now < 0) push({ 0, C_OT_MAP, (double)m }); }
        else if (now != savedMap) { savedMap = now; settings->setValue("otisMidi", now); settings->saveIfNeeded(); }
    }
    for (const auto& d : juce::MidiInput::getAvailableDevices()) {
        if (!trigInSet && d.name.containsIgnoreCase("IAC")) setTrigInput(d.name);   // default for the sequencers: the IAC bus
        if (midiOpen.contains(d.identifier)) continue;
        if (auto in = juce::MidiInput::openDevice(d.identifier, this)) { in->start(); midiIns.push_back(std::move(in)); midiOpen.add(d.identifier); }
    }
}
void BarometerProcessor::handleIncomingMidiMessage(juce::MidiInput* src, const juce::MidiMessage& m) {
    std::array<int, 3> c;
    if (m.isController()) c = { 0xB0 | (m.getChannel() - 1), m.getControllerNumber(), m.getControllerValue() };
    else if (m.isNoteOnOrOff()) {                                // notes: only from the input chosen for the sequencers
        { const juce::SpinLock::ScopedLockType lk(trigInLock); if (trigIn.isNotEmpty() && (!src || src->getName() != trigIn)) return; }
        c = { (m.isNoteOn() ? 0x90 : 0x80) | (m.getChannel() - 1), m.getNoteNumber(), m.isNoteOn() ? 1 : 0 };
    } else return;
    int s1, n1, s2, n2; ccFifo.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0) ccs[(size_t)s1] = c; else if (n2 > 0) ccs[(size_t)s2] = c;
    ccFifo.finishedWrite(n1 + n2);
}

bool BarometerProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto out = l.getMainOutputChannelSet(), in = l.getMainInputChannelSet();
    if (out != juce::AudioChannelSet::stereo()) return false;
    return in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void BarometerProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    // the engine is rebuilt only when the sample rate changes (the tapes survive transport / buffer-size changes)
    if (!delay || sampleRate != sr) {
        if (delay) {                                             // rebuilt at a new rate: carry the tapes (resampled) and the control state over
            for (int v = 0; v < NVX; v++) {
                if (pendingTapes[(size_t)v] || !voices[v]) continue;
                auto& vo = *voices[v]; const int len = vo.written(), tl = vo.tailLen(); if (len <= 0) continue;
                auto pt = std::make_unique<PendingTape>(); pt->sr = sr;
                pt->audio.setSize(2, len);
                for (int h = 0; h < 2; h++) pt->audio.copyFrom(h, 0, vo.tape(h).data(), len);
                if (tl > 0 && tl < (int)(2 * sr)) { pt->tail.setSize(2, tl); for (int h = 0; h < 2; h++) pt->tail.copyFrom(h, 0, vo.tape(h).data() + vo.tape(h).size() - (size_t)tl, tl); }
                pendingTapes[(size_t)v] = std::move(pt);
            }
            if (!hasPendingLoad) { const auto st = bxlstate::capture(*ctl, monOn, monLvl); { const juce::SpinLock::ScopedLockType lk(loadLock); pendingLoad = st; } hasPendingLoad = true; }
        }
        sr = sampleRate;
        bxl::TapeVoice* raw[NVX];
        for (int v = 0; v < NVX; v++) { voices[v] = std::make_unique<bxl::TapeVoice>(sr, 0x9E3779B97F4A7C15ull + (uint64_t)v * 7919); raw[v] = voices[v].get(); }
        ctl = std::make_unique<bxl::Controller>(sr);
        delay = std::make_unique<bxl::DelayEngine>(sr);
        ctl->attach(raw, delay.get());
        for (int v = 0; v < NVX; v++) voices[v]->onThrHit = [this, v](double pre) { ctl->onThrHit(v, pre); };
        lastTick = INT32_MIN;
    }
    applyPendingTapes();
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
        case C_SETLOOP: C.userSetLoop(v, c.a, c.b); break;
        case C_SETLOOP_SNAP: C.userSetLoop(v, c.a, c.b); break;   // (CLOCK drags now always snap to the lane's Q grid)
        case C_LANE_ON: C.laneOn(v, c.a > 0.5); break;
        case C_OCT: C.setOct(v, (int)std::lround(c.a)); break;
        case C_EX: C.toggleEx(v, c.a > 0.5, (int)std::lround(c.b)); break;
        case C_PAN: C.setPan(v, c.a); break;
        case C_QUANT: C.setQuant(c.a != 0); break;
        case C_SEND: C.dlySetSend(v, c.a); break;
        case C_MON: monOn = c.a != 0; monLvl = c.b; break;
        case C_DLY_FB: C.dlySetFb(juce::jlimit(0, 1, c.voice), c.a); break;
        case C_MODE: C.setMode((bxl::Mode)juce::jlimit(0, 2, (int)c.a)); break;
        case C_PG: C.pgKey((int)c.a, c.b != 0); break;
        case C_ARM: C.toggleArm(v); break;
        case C_PRESSURE: C.setPressure(v, (int)c.a); break;
        case C_CK_KEY: C.clockKey(v, (char)(int)c.a, c.b != 0); break;
        case C_CK_NOTE: C.ckNote(v, (int)c.a); break;
        case C_DLY_DIV: C.dlySetDiv(juce::jlimit(0, 1, c.voice), (int)c.a); break;
        case C_DLY_LINK: C.dlyToggleLink(); break;
        case C_DLY_FBJ: C.dlyFbJump(juce::jlimit(0, 1, c.voice), c.a != 0); break;
        case C_DLY_FLT: C.dlySetFilter(c.a); break;
        case C_DLY_CLR: C.dlyClear(c.a != 0, c.b != 0); break;
        case C_DLY_GLIDE: C.dlySetGlide(c.a != 0); break;
        case C_DLY_FREE: C.dlySetFree(c.a != 0); break;
        case C_DLY_FT: C.dlySetFreeTime(juce::jlimit(0, 1, c.voice), c.a); break;
        case C_SNAP_DOWN: C.dlySnapDown((int)c.a); break;
        case C_SNAP_UP: C.dlySnapUp((int)c.a); break;
        case C_DLY_GREC: C.dlyGCycle(); break;
        case C_DLY_GPLAY: C.dlyGPlay(); break;
        case C_OT_SPEED: C.otSetSpeed(c.a); break;
        case C_OT_SEMI: C.otSetSemi(c.a); break;
        case C_OT_NOTE: C.otToggleNote((int)c.a); break;
        case C_OT_FLIP: C.otFlip(); break;
        case C_OT_MUL: C.otMul(c.a); break;
        case C_OT_LOCK: C.otSetLock(c.a != 0); break;
        case C_OT_SLEW: C.otSetSlew(c.a); break;
        case C_OT_LEARN: C.otLearn(0); break;
        case C_CLR_NOW: C.clearTape(v); break;
        case C_TAPE_LOADED: C.vc[v].tapeEmpty = false; break;
        case C_TRIG: C.trigSet(juce::jlimit(0, 4, c.voice), (int)c.a, (int)c.b); break;
        case C_DLY_GREC_RAW: C.dlyGRec(); break;
        case C_GRID_KEY: C.gridKey((int)c.a, (int)c.b, c.voice != 0); break;
        case C_OT_MAP: { const int m = (int)c.a; C.dly.o.hasMap = m >= 0; C.dly.o.mapCh = m / 128; C.dly.o.mapCc = m % 128; break; }
        default: break;
    }
}

void BarometerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    if (n > vbuf.getNumSamples()) { inBuf.setSize(2, n, false, false, true); vbuf.setSize(2, n, false, false, true); sendBuf.setSize(2, n, false, false, true); dlyOut.setSize(2, n, false, false, true); }
    auto& C = *ctl;
    C.update((double)sampleClock / sr * 1000);
    if (hasPendingLoad) {                                        // restore a saved state (from the set)
        const juce::SpinLock::ScopedTryLockType lk(loadLock);
        if (lk.isLocked()) { hasPendingLoad = false; bxlstate::apply(C, pendingLoad, monOn, monLvl); monG = monOn ? (float)monLvl : 0.f;
            for (int v = 0; v < NVX; v++) for (int i = 0; i < NHP; i++) lastHost[(size_t)v][(size_t)i] = hostP[(size_t)v][(size_t)i]->get();
            for (int v = 0; v < NVX; v++) for (int x = 0; x < NX; x++) { auto* p = hostX[(size_t)v][(size_t)x]; lastX[(size_t)v][(size_t)x] = p->convertFrom0to1(p->getValue()); }
            lastFb = hostFb->get(); }   // the set's exact values win; the host parameters only show them
    }
    { int s1, n1, s2, n2; fifo.prepareToRead(fifo.getNumReady(), s1, n1, s2, n2);
      for (int i = 0; i < n1; i++) apply(cmds[(size_t)(s1 + i)]);
      for (int i = 0; i < n2; i++) apply(cmds[(size_t)(s2 + i)]);
      fifo.finishedRead(n1 + n2); }
    // host parameters (automation, or a UI slider via setFromUi) → the lanes; only on change, so the engine's own modulations stay
    for (int v = 0; v < NVX; v++) for (int i = 0; i < NHP; i++) {
        const float x = hostP[(size_t)v][(size_t)i]->get(); float& last = lastHost[(size_t)v][(size_t)i];
        if (x == last) continue;
        last = x;
        if (i == 4) C.setPan(v, x);
        else { static const int pid[NHP] = { bxl::PR_VOLUME, bxl::PR_RECLEVEL, bxl::PR_PRE, bxl::PR_FILTER, -1, bxl::PR_QUALITY, bxl::PR_RATESLEW, bxl::PR_FADE, bxl::PR_ENVTHR, bxl::PR_ENVATK, bxl::PR_ENVREL };
               C.setParam(v, pid[i], x); }
    }
    for (int v = 0; v < NVX; v++) for (int x = 0; x < NX; x++) {
        auto* p = hostX[(size_t)v][(size_t)x];
        const float val = p->convertFrom0to1(p->getValue()); float& last = lastX[(size_t)v][(size_t)x];
        if (val == last) continue;
        last = val;
        auto& ech = echoX[(size_t)v][(size_t)x]; const float e = ech.load();
        if (std::abs(val - e) < 1e-6f) { ech = std::numeric_limits<float>::quiet_NaN(); continue; }   // the UI's own move, already applied
        auto& vo = C.vc[v];
        const double L = C.loopArea(v), len = vo.loopE - vo.loopS;
        switch (x) {
            case X_OCT: C.setOct(v, juce::roundToInt(val)); break;
            case X_SEND: C.dlySetSend(v, val); break;
            case X_LS: case X_LE: case X_MOVE: {
                // Start / End set the window, Move shifts it (centre = no shift, ±1 loop area). Computed from all three, so
                // modulating them together can never collapse the loop; at the tape's edges the window stops (length kept).
                if (L <= 0.05) break;
                auto pv = [&](int k) { auto* q = hostX[(size_t)v][(size_t)k]; return (double)q->convertFrom0to1(q->getValue()); };
                double S = pv(X_LS) * L, E = pv(X_LE) * L;
                if (E < S) std::swap(S, E);
                if (E - S < 0.05) E = std::min(L, S + 0.05), S = E - 0.05;
                const double off = (pv(X_MOVE) - 0.5) * 2 * L, wl = E - S;
                double ns = std::max(0.0, std::min(L - wl, S + off));
                const double ne = ns + wl;
                if (C.mode == bxl::MODE_CLOCK) C.ckLoop(vo, ns, ne); else C.setLoop(v, ns, ne, true);   // keepHome: the base of the % stays put
                (void)len; break; }
        }
    }
    { const float fb = hostFb->get();
      if (fb != lastFb) { lastFb = fb; const float e = echoFb.load(); if (std::abs(fb - e) < 1e-6f) echoFb = -1; else { C.dlySetFb(0, fb); if (!C.dly.link) C.dlySetFb(1, fb); } } }
    // MIDI CC: from the host (MIDI routed to the plugin) and from any MIDI input on the computer
    for (const auto m : midi) { const auto mm = m.getMessage(); if (mm.isController()) C.midiCC(0xB0 | (mm.getChannel() - 1), mm.getControllerNumber(), mm.getControllerValue()); }
    { int s1, n1, s2, n2; ccFifo.prepareToRead(ccFifo.getNumReady(), s1, n1, s2, n2);
      auto one = [&C](const std::array<int, 3>& c) { if ((c[0] & 0xF0) == 0xB0) C.midiCC(c[0], c[1], c[2]); else C.midiNote(c[0] & 15, (c[0] & 0xF0) == 0x90); };
      for (int i = 0; i < n1; i++) one(ccs[(size_t)(s1 + i)]);
      for (int i = 0; i < n2; i++) one(ccs[(size_t)(s2 + i)]);
      ccFifo.finishedRead(n1 + n2); }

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
            if (!C.vc[v].on) {                                    // lane off: not processed (after 100 ms, so its stop fades out)
                if (offSmp[v] > (int)(0.1 * sr)) { sendG[v] = 0; continue; }
                offSmp[v] += chunk;
            } else offSmp[v] = 0;
            voices[v]->process(inBuf.getReadPointer(0, pos), inBuf.getReadPointer(1, pos), vbuf.getWritePointer(0, pos), vbuf.getWritePointer(1, pos), chunk);
            const float st = (float)C.dly.sends[v], g0 = sendG[v], g1 = g0 + (st - g0) * std::min(1.f, chunk / (0.03f * (float)sr));   // ≈30 ms smoothing
            for (int c = 0; c < 2; c++) {
                buffer.addFrom(c, pos, vbuf, c, pos, chunk);
                if (g0 > 1e-5f || g1 > 1e-5f) sendBuf.addFromWithRamp(c, pos, vbuf.getReadPointer(c, pos), chunk, g0, g1);
            }
            sendG[v] = g1;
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
    if (saveReq) { savedState = bxlstate::capture(C, monOn, monLvl); saveReq = false; saveReady = true; }
    blocksSeen++;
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
        u.seqI = vo.seq.i; u.seqN = vo.seq.n; u.seqPending = vo.seq.pending;
        u.home[0] = vo.home[0]; u.home[1] = vo.home[1]; u.loopBars = vo.loopBars; u.homeBars = vo.homeBars;
        for (int h = 0; h < 2; h++) { u.phase2[h] = st.phase[h]; u.rate2[h] = st.rate[h]; u.engLoop[h] = st.loop[h]; }
        { int n = 0; for (int i = 0; i < vo.nq && n < 15; i++) if (vo.queue[(size_t)i].k) u.queued[n++] = vo.queue[(size_t)i].k; u.queued[n] = 0; }
        { int n = 0; for (int i = 0; i < vo.ck.nq && n < 15; i++) u.ckQueued[n++] = vo.ck.q[(size_t)i].first; u.ckQueued[n] = 0; }
        u.ovVersion = st.ovVersion;
        const auto& c = vo.ck; u.ckNv = c.nv; u.ckHalf = c.half; u.ckGlide = c.glide; u.ckQi = c.qi; u.ckPair = c.pair; u.ckDot = c.dot; u.ckTri = c.tri;
        u.ckPitch = c.pitchOn; u.ckShuffle = c.shuffle; u.ckRoll = c.roll; u.ckFreeze = c.freezeOn; u.ckCombo = c.combo; u.ckPv[0] = c.pv[0]; u.ckPv[1] = c.pv[1];
        for (int k = 0; k < bxl::NUM_CK; k++) { u.ckFlash[k] = c.flash[k]; u.ckHeld[k] = c.held[(int)bxl::CLOCK_KEYS[k]]; }
        u.trig = vo.trig; u.on = vo.on; u.beat = C.beatSec(v); u.oct = vo.oct; u.exTape = vo.exTape; u.exClock = vo.exClock; u.panPos = vo.panPos; u.gDub = vo.gs.dub; u.qgrid = C.ckGridSec(vo); u.tapeLen = C.loopArea(v);   // (the loop area: what the host loop parameters are % of)
    }
    ui.dtrig = C.dtrig;
    ui.mode = C.mode; ui.dly = C.dly; C.gridLEDs(ui.leds); ui.dlyPage = C.dlyPage; ui.gridOn = grid && grid->connected;
    for (int c = 0; c < 64; c++) { ui.pgLvl[c] = (float)C.cellLevel(c); ui.pgFlash[c] = (float)C.cellFlash(c); ui.pgLatched[c] = C.pg[c].latched; }
    ui.quant = C.quant; ui.hostPlaying = C.hostPlaying; ui.monOn = monOn; ui.bpm = bpm; ui.ppq = ppq; ui.tick = C.tick;
    ui.inPk = std::max(ui.inPk, inPk); ui.outPk = std::max(ui.outPk, outPk); inPk = outPk = 0;
}
UiState BarometerProcessor::peekUi() { const juce::SpinLock::ScopedLockType lk(uiLock); return ui; }
UiState BarometerProcessor::readUi() {
    const juce::SpinLock::ScopedLockType lk(uiLock);
    UiState s = ui;
    ui.inPk = ui.outPk = 0; for (auto& v : ui.v) v.out = 0;   // peaks since the last read
    return s;
}

juce::String BarometerProcessor::overviewB64(int v, uint32_t& ver) {
    if (!voices[v]) return {};
    const uint32_t now = voices[v]->status.ovVersion;
    if (now == ver) return {};
    ver = now;
    std::vector<uint16_t> out(4096);
    for (int h = 0; h < 2; h++) {
        const auto& ov = voices[v]->overview(h);
        for (int i = 0; i < 2048; i++) { float m = 0; for (int k = 0; k < 4; k++) m = std::max(m, ov[(size_t)(i * 4 + k)]); out[(size_t)(h * 2048 + i)] = (uint16_t)juce::jlimit(0, 65535, (int)std::lround(m * 65535.0)); }
    }
    return juce::Base64::toBase64(out.data(), out.size() * 2);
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

// State: control state as JSON + each lane's tape (the written part, 24-bit FLAC, base64), in a versioned ValueTree
void BarometerProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::var st;
    if (ctl) {
        const int seen = blocksSeen.load();
        saveReady = false; saveReq = true;                       // the audio thread copies the control state between two blocks
        for (int i = 0; i < 60 && !saveReady; i++) { juce::Thread::sleep(5); if (i == 10 && blocksSeen.load() == seen) break; }   // audio not running → copy here
        if (saveReady) st = savedState;
        else { saveReq = false; st = bxlstate::capture(*ctl, monOn, monLvl); }
    }
    juce::ValueTree t("BarometerXL"); t.setProperty("version", kStateVersion, nullptr);
    if (!st.isVoid()) t.setProperty("json", juce::JSON::toString(st, true), nullptr);
    if (trigInSet) t.setProperty("trigIn", getTrigInput(), nullptr);
    // tapes: encoded here (message thread), never on the audio thread
    if (ctl) for (int v = 0; v < NVX; v++) {
        if (!voices[v]) continue;
        const int len = voices[v]->written(); if (len <= 0) continue;
        auto enc = [&](int start, int n) { juce::MemoryBlock mb; juce::FlacAudioFormat fmt;
            std::unique_ptr<juce::AudioFormatWriter> w(fmt.createWriterFor(new juce::MemoryOutputStream(mb, false), sr, 2, 24, {}, 0));
            if (!w) return juce::String();
            const float* ch[2] = { voices[v]->tape(0).data() + start, voices[v]->tape(1).data() + start };
            w->writeFromFloatArrays(ch, 2, n); w.reset(); return mb.toBase64Encoding(); };
        juce::ValueTree tp("tape"); tp.setProperty("lane", v, nullptr); tp.setProperty("sr", sr, nullptr); tp.setProperty("len", len, nullptr);
        tp.setProperty("flac", enc(0, len), nullptr);
        if (const int tl = voices[v]->tailLen(); tl > 0 && tl < (int)(2 * sr)) { tp.setProperty("tail", enc((int)voices[v]->tape(0).size() - tl, tl), nullptr); }
        t.appendChild(tp, nullptr);
    }
    juce::MemoryOutputStream os(dest, false); t.writeToStream(os);
}
void BarometerProcessor::setStateInformation(const void* data, int size) {
    const auto t = juce::ValueTree::readFromData(data, (size_t)size);
    if (!t.isValid()) return;
    if (t.hasProperty("json")) {
        const auto st = juce::JSON::parse(t["json"].toString());
        if (auto* lanes = st["lanes"].getArray())               // host parameters show the loaded sliders (automation starts from them)
            for (int v = 0; v < juce::jmin(bxl::NV, lanes->size()); v++) {
                const auto& x = (*lanes)[v]; auto* ps = x["params"].getArray(); if (!ps || ps->size() < bxl::NUM_PARAMS) continue;
                for (int pid = 0; pid < bxl::NUM_PARAMS; pid++) { const int i = hostIndexOfParam(pid); if (i >= 0) { auto* p = hostP[(size_t)v][(size_t)i]; p->setValueNotifyingHost(p->convertTo0to1((float)(double)(*ps)[pid])); } }
                double pan = 0.5 * ((double)(*ps)[bxl::PR_PANL] + (double)(*ps)[bxl::PR_PANR]);
                if (auto* pa = x["pan"].getArray(); pa && pa->size() == 2) pan = (*pa)[0];
                hostP[(size_t)v][4]->setValueNotifyingHost(hostP[(size_t)v][4]->convertTo0to1((float)pan));
                auto setX = [&](int k, double val) { auto* p = hostX[(size_t)v][(size_t)k]; p->setValueNotifyingHost(p->convertTo0to1((float)val)); };
                setX(X_OCT, (int)x.getProperty("oct", 0));
                if (auto* sends = st["delay"]["sends"].getArray(); sends && v < sends->size()) setX(X_SEND, (double)(*sends)[v]);
                double L = 0;                                       // the lane's recorded tape (from its saved FLAC)
                for (int ci = 0; ci < t.getNumChildren(); ci++) { const auto tp = t.getChild(ci); if (tp.hasType("tape") && (int)tp["lane"] == v && (double)tp["sr"] > 0) L = (double)tp["len"] / (double)tp["sr"]; }
                if (auto* hm = x["home"].getArray(); hm && hm->size() == 2) L = std::max(L, (double)(*hm)[1]);
                if (auto* lp = x["loop"].getArray(); lp && lp->size() == 2) L = std::max(L, (double)(*lp)[1]);
                if (auto* lp = x["loop"].getArray(); lp && lp->size() == 2 && L > 0.05) {
                    const double ls = (*lp)[0], le = (*lp)[1];
                    setX(X_LS, juce::jlimit(0.0, 1.0, ls / L)); setX(X_LE, juce::jlimit(0.0, 1.0, le / L)); setX(X_MOVE, 0.5);   // Move centred: no shift
                }
            }
        if (auto* fb = st["delay"]["fb"].getArray(); fb && fb->size() == 2) hostFb->setValueNotifyingHost(hostFb->convertTo0to1((float)(double)(*fb)[0]));
        { const juce::SpinLock::ScopedLockType lk(loadLock); pendingLoad = st; }
        hasPendingLoad = true;                                   // control state: applied at the start of the next audio block
    }
    if (t.hasProperty("trigIn")) setTrigInput(t["trigIn"].toString());
    for (int i = 0; i < t.getNumChildren(); i++) {               // tapes: decoded now (message thread)
        const auto tp = t.getChild(i); if (!tp.hasType("tape")) continue;
        const int v = tp["lane"]; if (v < 0 || v >= NVX) continue;
        auto dec = [](const juce::String& b64, juce::AudioBuffer<float>& out) {
            juce::MemoryBlock mb; if (b64.isEmpty() || !mb.fromBase64Encoding(b64)) return false;
            juce::FlacAudioFormat fmt;
            std::unique_ptr<juce::AudioFormatReader> r(fmt.createReaderFor(new juce::MemoryInputStream(mb, false), true));
            if (!r || r->lengthInSamples <= 0) return false;
            out.setSize(2, (int)r->lengthInSamples);
            r->read(&out, 0, (int)r->lengthInSamples, 0, true, r->numChannels > 1);
            if (r->numChannels == 1) out.copyFrom(1, 0, out, 0, 0, out.getNumSamples());
            return true; };
        auto pt = std::make_unique<PendingTape>(); pt->sr = (double)tp["sr"];
        if (!dec(tp["flac"].toString(), pt->audio)) continue;
        dec(tp["tail"].toString(), pt->tail);
        pendingTapes[(size_t)v] = std::move(pt);
    }
    if (delay) applyPendingTapes();                              // engine exists: fill the tapes now (else in prepareToPlay)
}
// Fill the tapes (lanes are stopped after a load). Resamples if the set was saved at another sample rate.
void BarometerProcessor::applyPendingTapes() {
    for (int v = 0; v < NVX; v++) {
        auto& pt = pendingTapes[(size_t)v]; if (!pt || !voices[v]) continue;
        auto& vo = *voices[v]; vo.clear();
        const double ratio = pt->sr > 0 ? pt->sr / sr : 1.0;
        const int cap = (int)std::min<size_t>(vo.tape(0).size(), (size_t)(64 * sr));
        auto conv = [&](const juce::AudioBuffer<float>& src, int h, float* dst, int n) {
            if (std::abs(ratio - 1.0) < 1e-9) std::memcpy(dst, src.getReadPointer(h), sizeof(float) * (size_t)n);
            else { juce::LagrangeInterpolator li; li.process(ratio, src.getReadPointer(h), dst, n); } };
        const int outLen = std::min(cap, (int)std::floor(pt->audio.getNumSamples() / ratio));
        const int tail = std::min((int)(2 * sr), (int)std::floor(pt->tail.getNumSamples() / ratio));
        for (int h = 0; h < 2; h++) {
            conv(pt->audio, h, vo.tape(h).data(), outLen);
            if (tail > 0) conv(pt->tail, h, vo.tape(h).data() + vo.tape(h).size() - (size_t)tail, tail);
        }
        vo.loaded(outLen, tail);
        pt.reset();
        push({ v, C_TAPE_LOADED });
    }
}

#ifndef BXL_NO_EDITOR
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BarometerProcessor(); }
#else
juce::AudioProcessorEditor* BarometerProcessor::createEditor() { return nullptr; }
#endif
