#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

class BarometerEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BarometerEditor(BarometerProcessor&);
    ~BarometerEditor() override;
    void resized() override;
    void paint(juce::Graphics&) override;
private:
    void timerCallback() override;
    BarometerProcessor& proc; int cellsTick = 0; uint32_t ovSent[bxl::NV] = { ~0u, ~0u, ~0u, ~0u }; int ovTick = 0;
#if BXL_WEB_UI
    std::unique_ptr<juce::WebBrowserComponent> web;
    std::optional<juce::WebBrowserComponent::Resource> getResource(const juce::String& url);
#endif
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BarometerEditor)
};
