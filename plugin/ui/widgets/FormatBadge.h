// A tone's format, lettered in a hairline frame: "IR", "NAM", or "NAM A2"
// for the ones Studio can load. Sizes itself from its label.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace t3k::ui {

class FormatBadge : public juce::Component {
public:
  static constexpr int kHeight = 15;

  FormatBadge();

  // Empty label hides the badge (and reports a zero width).
  void setFormat(const juce::String& label, bool a2);

  void paint(juce::Graphics& g) override;

private:
  static constexpr float kFontPx = 10;
  static constexpr int kPadX = 5;

  juce::String label_;
};

}  // namespace t3k::ui
