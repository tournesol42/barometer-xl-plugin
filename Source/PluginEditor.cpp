// Barometer XL — editor: the HTML interface in a WebView. UI → engine through native events ("cmd"),
// engine → UI as a "status" event at 30 Hz.
#include "PluginEditor.h"
#include "BinaryData.h"

BarometerEditor::BarometerEditor(BarometerProcessor& p) : AudioProcessorEditor(&p), proc(p) {
#if BXL_WEB_UI
    auto opts = juce::WebBrowserComponent::Options{}
        .withBackend(juce::WebBrowserComponent::Options::Backend::webview2)
        .withWinWebView2Options(juce::WebBrowserComponent::Options::WinWebView2{}.withUserDataFolder(juce::File::getSpecialLocation(juce::File::tempDirectory)))
        .withNativeIntegrationEnabled()
        .withResourceProvider([this](const juce::String& url) { return getResource(url); })
        .withEventListener("cmd", [this](juce::var v) {
            Cmd c; c.voice = (int)v.getProperty("v", 0); c.type = (int)v.getProperty("t", 0);
            c.a = (double)v.getProperty("a", 0.0); c.b = (double)v.getProperty("b", 0.0);
            if (c.type == C_PARAM) { const int i = BarometerProcessor::hostIndexOfParam((int)c.a); if (i >= 0) { proc.setFromUi(c.voice, i, c.b); return; } }   // via the host parameter (automation sees it)
            if (c.type == C_PAN) { proc.setFromUi(c.voice, 4, c.a); return; }
            if (c.type == C_OCT) { proc.setExtraFromUi(c.voice, BarometerProcessor::X_OCT, c.a, false); return; }
            if (c.type == C_SEND) { proc.setExtraFromUi(c.voice, BarometerProcessor::X_SEND, c.a, false); return; }
            if (c.type == C_DLY_FB && c.voice == 0) proc.setFbFromUi(c.a);                 // the command still sets L/R exactly
            if (c.type == C_SETLOOP && c.voice >= 0 && c.voice < bxl::NV) {                  // brackets dragged: the loop parameters follow
                const auto u = proc.peekUi(); const double L = u.v[c.voice].tapeLen, len = c.b - c.a;
                if (L > 0.05) {
                    proc.setExtraFromUi(c.voice, BarometerProcessor::X_LS, juce::jlimit(0.0, 1.0, c.a / L), true);
                    proc.setExtraFromUi(c.voice, BarometerProcessor::X_LE, juce::jlimit(0.0, 1.0, c.b / L), true);
                    if (L - len > 1e-6) proc.setExtraFromUi(c.voice, BarometerProcessor::X_MOVE, juce::jlimit(0.0, 1.0, c.a / (L - len)), true);
                }
            }
            proc.push(c);
        })
        .withEventListener("trigIn", [this](juce::var v) { proc.setTrigInput(v.getProperty("name", "").toString()); })
        .withEventListener("size", [this](juce::var v) {             // the page's content height: the window fits it (LANES on/off, delay panel)
            const int h = juce::jlimit(300, 1800, (int)v.getProperty("h", 900));
            proc.editorH = h; if (std::abs(getHeight() - h) > 1) setSize(getWidth(), h);
        });
    web = std::make_unique<juce::WebBrowserComponent>(opts);
    addAndMakeVisible(*web);
    web->goToURL(juce::WebBrowserComponent::getResourceProviderRoot());
#endif
    setResizable(true, true);
    setResizeLimits(900, 300, 2600, 1800);
    setSize(1320, proc.editorH > 0 ? proc.editorH : 900 - 162 * (4 - proc.lanesOn()));   // opens at the last fitted height
    startTimerHz(30);
}
BarometerEditor::~BarometerEditor() { stopTimer(); }

#if BXL_WEB_UI
std::optional<juce::WebBrowserComponent::Resource> BarometerEditor::getResource(const juce::String& url) {
    const auto path = url == "/" ? juce::String("index.html") : url.fromLastOccurrenceOf("/", false, false);
    if (path == "index.html") {
        std::vector<std::byte> data((size_t)BinaryData::index_htmlSize);
        std::memcpy(data.data(), BinaryData::index_html, data.size());
        return juce::WebBrowserComponent::Resource{ std::move(data), "text/html; charset=utf-8" };
    }
    return std::nullopt;
}
#endif

void BarometerEditor::timerCallback() {
    proc.endUiGestures();
#if BXL_WEB_UI
    const UiState u = proc.readUi();
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty("bpm", u.bpm); o->setProperty("ppq", u.ppq); o->setProperty("playing", u.hostPlaying); o->setProperty("quant", u.quant);
    o->setProperty("mode", u.mode); o->setProperty("grid", u.gridOn); o->setProperty("dlyPage", u.dlyPage);
    o->setProperty("tick", u.tick); o->setProperty("mon", u.monOn); o->setProperty("in", u.inPk); o->setProperty("out", u.outPk);
    juce::Array<juce::var> vs;
    for (const auto& v : u.v) {
        juce::DynamicObject::Ptr x = new juce::DynamicObject();
        x->setProperty("p", v.playing); x->setProperty("r", v.rec); x->setProperty("arm", v.recArm); x->setProperty("thr", v.thrArmed);
        x->setProperty("env", v.envOn); x->setProperty("envLvl", v.env); x->setProperty("micro", v.micro); x->setProperty("stut", v.stut);
        x->setProperty("grec", v.gRec); x->setProperty("gplay", v.gPlay); x->setProperty("gq", v.gQuant); x->setProperty("gn", v.gN);
        x->setProperty("glenT", v.gLenT); x->setProperty("glen", v.gLen); x->setProperty("div", v.div);
        x->setProperty("hl", v.hr[0]); x->setProperty("hrr", v.hr[1]); x->setProperty("ls", v.loopS); x->setProperty("le", v.loopE);
        x->setProperty("ph", v.phase); x->setProperty("tape", v.tapePk); x->setProperty("vo", v.out);
        juce::Array<juce::var> ps; for (double pv : v.params) ps.add(pv); x->setProperty("params", ps);
        juce::Array<juce::var> fl; for (auto f : v.flash) fl.add((int)f); x->setProperty("flash", fl);
        x->setProperty("armed", v.armed); x->setProperty("pressure", v.pressure); x->setProperty("seq", v.seqActive);
        { juce::DynamicObject::Ptr k = new juce::DynamicObject();
          k->setProperty("nv", v.ckNv); k->setProperty("half", v.ckHalf); k->setProperty("glide", v.ckGlide); k->setProperty("qi", v.ckQi);
          k->setProperty("dot", v.ckDot); k->setProperty("tri", v.ckTri); k->setProperty("pitch", v.ckPitch); k->setProperty("shuffle", v.ckShuffle);
          k->setProperty("roll", v.ckRoll); k->setProperty("freeze", v.ckFreeze); k->setProperty("combo", v.ckCombo); k->setProperty("pair", v.ckPair);
          k->setProperty("pvL", v.ckPv[0]); k->setProperty("pvR", v.ckPv[1]);
          juce::Array<juce::var> f2, h2; for (int i = 0; i < bxl::NUM_CK; i++) { f2.add((int)v.ckFlash[i]); h2.add(v.ckHeld[i]); }
          k->setProperty("flash", f2); k->setProperty("held", h2); x->setProperty("ck", juce::var(k.get())); }
        x->setProperty("home", juce::Array<juce::var>{ v.home[0], v.home[1] }); x->setProperty("loopBars", v.loopBars); x->setProperty("homeBars", v.homeBars);
        x->setProperty("phase", juce::Array<juce::var>{ v.phase2[0], v.phase2[1] }); x->setProperty("rate", juce::Array<juce::var>{ v.rate2[0], v.rate2[1] });
        x->setProperty("eloop", juce::Array<juce::var>{ v.engLoop[0], v.engLoop[1] });
        x->setProperty("queued", juce::String(v.queued)); x->setProperty("ckQueued", juce::String(v.ckQueued));
        x->setProperty("seqI", v.seqI); x->setProperty("seqN", v.seqN); x->setProperty("seqPending", v.seqPending);
        x->setProperty("seqStep", v.seqStep >= 0 ? juce::String(bxl::STEP_NAMES[v.seqStep]) : juce::String());
        x->setProperty("trig", juce::Array<juce::var>{ v.trig.on, v.trig.dir, v.trig.ch, v.trig.pos }); x->setProperty("oct", v.oct); x->setProperty("pan", v.panPos); x->setProperty("qgrid", v.qgrid); x->setProperty("dub", v.gDub); x->setProperty("exT", (int)v.exTape); x->setProperty("exC", (int)v.exClock);
        if (proc.audioRan()) { x->setProperty("on", v.on); x->setProperty("beat", v.beat); }   // before the first audio block the UI state is still empty
        vs.add(juce::var(x.get()));
    }
    o->setProperty("dtrig", juce::Array<juce::var>{ u.dtrig.on, u.dtrig.dir, u.dtrig.ch, u.dtrig.pos });
    if (ovTick % 30 == 0) {   // MIDI inputs for the sequencers' selector (≈1 s)
        juce::Array<juce::var> ins; for (const auto& n : proc.midiInputNames()) ins.add(n);
        o->setProperty("midiIns", ins); o->setProperty("trigIn", proc.getTrigInput());
    }
    o->setProperty("voices", vs);
    {   // delay bus
        const auto& d = u.dly; juce::DynamicObject::Ptr D = new juce::DynamicObject();
        auto arr2 = [](const auto* a) { juce::Array<juce::var> r; r.add(a[0]); r.add(a[1]); return r; };
        D->setProperty("div", arr2(d.div)); D->setProperty("fb", arr2(d.fb)); D->setProperty("link", d.link); D->setProperty("flt", d.flt);
        juce::Array<juce::var> se; for (double x : d.sends) se.add(x); D->setProperty("sends", se);
        D->setProperty("glide", d.glide); D->setProperty("cur", d.cur); D->setProperty("pend", juce::Array<juce::var>{ d.pend && d.pendHasDiv[0] ? d.pendDiv[0] : -1, d.pend && d.pendHasDiv[1] ? d.pendDiv[1] : -1 }); D->setProperty("free", d.free); D->setProperty("ft", arr2(d.ft));
        D->setProperty("fbHeld", juce::Array<juce::var>{ d.fbHeld[0], d.fbHeld[1] });
        juce::Array<juce::var> sn; for (const auto& x : d.snaps) sn.add(x.used); D->setProperty("snaps", sn);
        D->setProperty("pendSnap", d.pend && d.pendHasSnap ? d.pendSnap : -1);
        D->setProperty("snapHeld", d.snapHeld); D->setProperty("flashStore", d.flashStore);
        D->setProperty("grec", d.gs.rec); D->setProperty("gplay", d.gs.play); D->setProperty("gn", d.gs.nev);
        const auto& ot = d.o; juce::DynamicObject::Ptr O = new juce::DynamicObject();
        O->setProperty("sp", ot.sp[0]); O->setProperty("raw", ot.raw[0]); O->setProperty("flip", ot.flip[0]); O->setProperty("mul", ot.mul[0]); O->setProperty("lock", ot.lock);
        O->setProperty("slew", ot.slew); juce::Array<juce::var> nt; for (bool b : ot.notes) nt.add(b); O->setProperty("notes", nt);
        O->setProperty("learn", ot.learn >= 0); O->setProperty("map", ot.hasMap ? ot.mapCc : -1);
        D->setProperty("o", juce::var(O.get()));
        o->setProperty("dly", juce::var(D.get()));
    }
    juce::Array<juce::var> pl, pf; for (int c = 0; c < 64; c++) { pl.add(u.pgLatched[c] ? -1.0 : (double)u.pgLvl[c]); pf.add((double)u.pgFlash[c]); }
    o->setProperty("pg", pl); o->setProperty("pgf", pf);
    if (++ovTick % 60 == 0) for (auto& x : ovSent) x = ~0u;   // resend every 2 s: an update sent before the page was listening would otherwise be lost
    if (ovTick % 3 == 0) {     // waveform overviews, ≈10 Hz, only when a tape changed
        juce::Array<juce::var> ovs; bool any = false;
        for (int v = 0; v < bxl::NV; v++) { const auto b = proc.overviewB64(v, ovSent[v]); ovs.add(b); any |= b.isNotEmpty(); }
        if (any) o->setProperty("ov", ovs);
    }
    if (++cellsTick % 30 == 1) o->setProperty("cells", juce::JSON::parse(proc.cellsJson()));   // the playground's step names (tooltips)
    web->emitEventIfBrowserIsVisible("status", juce::var(o.get()));
#else
    repaint();
#endif
}
void BarometerEditor::resized() {
#if BXL_WEB_UI
    web->setBounds(getLocalBounds());
#endif
}
void BarometerEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour(0xffeeeeec));
#if !BXL_WEB_UI
    g.setColour(juce::Colours::black);
    g.drawText("Barometer XL (no web UI build)", getLocalBounds(), juce::Justification::centred);
#endif
}

juce::AudioProcessorEditor* BarometerProcessor::createEditor() { return new BarometerEditor(*this); }
