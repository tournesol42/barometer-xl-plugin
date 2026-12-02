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
            proc.push(c);
        });
    web = std::make_unique<juce::WebBrowserComponent>(opts);
    addAndMakeVisible(*web);
    web->goToURL(juce::WebBrowserComponent::getResourceProviderRoot());
#endif
    setResizable(true, true);
    setResizeLimits(800, 500, 2400, 1600);
    setSize(1100, 640);
    startTimerHz(30);
}
BarometerEditor::~BarometerEditor() { stopTimer(); }

#if BXL_WEB_UI
std::optional<juce::WebBrowserComponent::Resource> BarometerEditor::getResource(const juce::String& url) {
    const auto path = url == "/" ? juce::String("index.html") : url.fromLastOccurrenceOf("/", false, false);
    if (path == "index.html") {
        std::vector<std::byte> data((size_t)BinaryData::index_htmlSize);
        std::memcpy(data.data(), BinaryData::index_html, data.size());
        return juce::WebBrowserComponent::Resource{ std::move(data), "text/html" };
    }
    return std::nullopt;
}
#endif

void BarometerEditor::timerCallback() {
#if BXL_WEB_UI
    const UiState u = proc.readUi();
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty("bpm", u.bpm); o->setProperty("ppq", u.ppq); o->setProperty("playing", u.hostPlaying); o->setProperty("quant", u.quant);
    o->setProperty("mode", u.mode);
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
        x->setProperty("seqStep", v.seqStep >= 0 ? juce::String(bxl::STEP_NAMES[v.seqStep]) : juce::String());
        vs.add(juce::var(x.get()));
    }
    o->setProperty("voices", vs);
    juce::Array<juce::var> pl, pf; for (int c = 0; c < 64; c++) { pl.add(u.pgLatched[c] ? -1.0 : (double)u.pgLvl[c]); pf.add((double)u.pgFlash[c]); }
    o->setProperty("pg", pl); o->setProperty("pgf", pf);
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
