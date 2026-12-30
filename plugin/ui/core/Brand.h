// Studio's own mark, and the TONE3000 service's artwork where the interface
// speaks of that service (sign-in, its formats, its verified creators).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace t3k::ui {

struct Brand {
  // The 36x12 mark (assets/t3k-mark.svg).
  static const juce::Drawable& mark();
  // The A2-architecture badge (FormatBadge.tsx A2Mark): a white→#434343
  // gradient rounded square with a cut-out "A2", 24-unit viewBox.
  static const juce::Drawable& a2Mark();
  // The verified-creator badge: three stacked red/yellow/blue check strokes,
  // 17.5x20 viewBox. Drawn beside verified creators' names in the browser.
  static const juce::Drawable& verifiedBadge();

  // Studio's mark (design/studio/mark.svg), in one colour. `apart` slides its
  // two plates away from each other along their seam: 0 shut, 1 a half apart.
  static void drawStudioMark(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour colour, float apart = 0.0f);
  static void drawMark(juce::Graphics& g, juce::Rectangle<float> box);
  static void drawA2Mark(juce::Graphics& g, juce::Rectangle<float> box);
  static void drawVerifiedBadge(juce::Graphics& g, juce::Rectangle<float> box);
};

}  // namespace t3k::ui
