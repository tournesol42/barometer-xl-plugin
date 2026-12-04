// Barometer XL — the plugin's saved state (inside the Ableton set). Versioned. Tapes are not saved.
#pragma once
#include <juce_core/juce_core.h>
#include "ctl/Controller.h"

namespace bxlstate {
constexpr int kVersion = 5;
juce::var capture(const bxl::Controller& c, bool monOn, double monLvl);
// apply on the audio thread (the controller and engine are not touched from elsewhere)
void apply(bxl::Controller& c, const juce::var& st, bool& monOn, double& monLvl);
}
