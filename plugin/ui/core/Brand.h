// Studio's own mark, and TONE3000's where the interface speaks of that
// service (sign-in).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace t3k::ui {

struct Brand {
  // The 36x12 mark (assets/t3k-mark.svg).
  static const juce::Drawable& mark();

  // Studio's mark (design/studio/mark.svg), in one colour. `apart` slides its
  // two plates away from each other along their seam: 0 shut, 1 a half apart.
  static void drawStudioMark(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour colour, float apart = 0.0f);
  static void drawMark(juce::Graphics& g, juce::Rectangle<float> box);
};

}  // namespace t3k::ui
