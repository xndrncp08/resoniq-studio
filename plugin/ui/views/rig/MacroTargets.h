// What a macro can hold, in words: the controls of the blocks on the bench and
// of the console, each on a travel of 0 to 1 with its own reading.
#pragma once

#include <juce_core/juce_core.h>

#include <vector>

#include "core/KnobScale.h"
#include "services/Services.h"

namespace t3k::ui::macro {

struct Target {
  std::string blockId;  // empty: the console
  juce::String id;      // the engine's name for it
  juce::String owner, name;
  bool isSwitch = false;
  juce::var raw;        // as the engine lists it
  // Its value in its own unit, which is what an assignment holds, and its
  // travel, which is what a slide moves.
  std::function<double(double)> toTravel, toValue;
  KnobScale scale;  // reads a travel
  juce::String reading(double value) const { return scale.format(toTravel(value)); }
};

// Asks the engine, so not from a repaint.
std::vector<Target> targets(Services& services);

// "Input", "EQ 3 gain", "Drive".
juce::String nameOf(const ChainState& state, const std::string& blockId, const juce::String& id);
// What a macro is called: its name, else the one control it holds, else its
// number.
juce::String label(const ChainState& state, int index);
// The numbers of the macros that hold a control: "", "3", "1+4".
juce::String marks(const ChainState& state, const std::string& blockId, const juce::String& id);
// Puts them on the console knobs inside `part` (BlockCard does a block's own).
void markKnobs(juce::Component& part, const ChainState& state, bool wanted);

}  // namespace t3k::ui::macro
