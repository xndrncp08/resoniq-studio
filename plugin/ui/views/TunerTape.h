// The tuner's scale: a tape of cents that runs under a fixed index, as the
// note under the string moves. The note's own mark stands on the index when it
// is in tune; until then the stretch between them is lit. The tuner and Stage
// both read it.
#pragma once

#include <juce_graphics/juce_graphics.h>

#include <cmath>

#include "core/Pitch.h"
#include "services/TunerFeed.h"

namespace t3k::ui::tuner {

inline bool inTune(const TunerFeed::State& reading) { return reading.hasSignal && std::abs(reading.cents) <= pitch::kInTuneCents; }
// The colour of a reading: at rest, off, in tune.
juce::Colour colourOf(const TunerFeed::State& reading);
// Where a mark `cents` from the note is across a tape `width` wide.
inline float tapeX(float width, float cents, float reading) { return width * (0.5f + (cents - reading) / 90.0f); }
void drawTape(juce::Graphics& g, juce::Rectangle<float> area, const TunerFeed::State& reading);

}  // namespace t3k::ui::tuner
