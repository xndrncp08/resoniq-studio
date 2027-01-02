// Which of an interface's inputs is the guitar. Nearly always the first. A
// BOSS GX-1 over its own driver sends its processed sound on 1 and 2 and the
// dry guitar on 3 and 4 (measured, see BUILD_STATE.md), and names none of them.
#pragma once

#include <juce_core/juce_core.h>

namespace t3k::guitar_input {

// By the whole name: a GX-10 or GX-100 has other channels. JUCE adds " (2)" to a second one.
inline bool isGx1(const juce::String& device, int inputs) {
  return inputs == 4 && device.upToFirstOccurrenceOf(" ", false, false) == "GX-1";
}

inline int channel(const juce::String& device, int inputs) {
  return isGx1(device, inputs) ? 2 : 0;
}

inline juce::String name(const juce::String& device, int inputs, int index,
                         const juce::String& given) {
  static const char* const gx1[]{"Effects L", "Effects R", "Dry L", "Dry R"};
  const bool known = isGx1(device, inputs) && juce::isPositiveAndBelow(index, 4);
  return known ? juce::String(gx1[index]) : given;
}

}  // namespace t3k::guitar_input
