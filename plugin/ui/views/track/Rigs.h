// What can be read off a rig that was kept with a take: its name and the gear
// on its bench. The rig itself is opaque to the session.
#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace t3k::ui::track {

juce::String rigName(const juce::var& rig);  // of its preset, or empty

struct Gear {
  juce::String name, type;   // "fx", "nam", "ir"
  juce::String fx;           // a pedal's kind, which is also its picture's name
  juce::String gear;         // a tone's kind of gear: "amp", "pedal", "cab"...
  bool on = true;
};
std::vector<Gear> gearOf(const juce::var& rig);  // in the order of the signal

}  // namespace t3k::ui::track
