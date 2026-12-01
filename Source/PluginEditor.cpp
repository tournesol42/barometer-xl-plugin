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
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty("bpm", proc.hostBpm.load()); o->setProperty("ppq", proc.hostPpq.load()); o->setProperty("playing", proc.hostPlaying.load());
    o->setProperty("in", proc.inPeak.exchange(0.f)); o->setProperty("out", proc.outPeak.exchange(0.f));
    juce::Array<juce::var> vs;
    for (auto& v : proc.vui) { juce::DynamicObject::Ptr x = new juce::DynamicObject(); x->setProperty("ph", v.phase.load()); x->setProperty("le", v.loopE.load());
        x->setProperty("p", v.playing.load()); x->setProperty("tape", v.tape.load()); x->setProperty("rr", v.recRamp.load()); x->setProperty("vo", v.out.exchange(0.f)); x->setProperty("r", v.rec.load()); vs.add(juce::var(x.get())); }
    o->setProperty("voices", vs);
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
    g.drawText("Barometer XL (no web UI build)  bpm " + juce::String(proc.hostBpm.load(), 1), getLocalBounds(), juce::Justification::centred);
#endif
}

juce::AudioProcessorEditor* BarometerProcessor::createEditor() { return new BarometerEditor(*this); }
