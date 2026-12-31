#pragma once

#include <cstddef>

namespace juce { class AudioProcessor; }

// The JUCE wrapper owns a Studio processor. Forward its restore result to CLAP.
bool loadStudioClapState(juce::AudioProcessor&, const void*, std::size_t);
