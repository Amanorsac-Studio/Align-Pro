// Hand-written SessionAnalysis reproducing the mockup's example values, for UI development
// ("Load demo analysis" behind the settings gear) and for the ALIGNPRO_SCREENSHOT self-check.
#pragma once
#include <alignpro/Engine.h>

namespace alignpro_plugin {

alignpro::SessionAnalysis makeDemoAnalysis(double sampleRate = 48000.0);

} // namespace alignpro_plugin
