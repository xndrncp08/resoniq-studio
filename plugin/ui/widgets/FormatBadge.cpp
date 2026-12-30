#include "FormatBadge.h"

#include <cmath>

#include "core/Fonts.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

FormatBadge::FormatBadge() {
  setInterceptsMouseClicks(false, false);
  setAccessible(false);  // decorative: the card names its format
}

void FormatBadge::setFormat(const juce::String& label, bool a2) {
  label_ = a2 ? label + " A2" : label;
  const float text = Fonts::width(Fonts::mono(kFontPx, true), label_);
  setSize(label.isEmpty() ? 0 : static_cast<int>(std::ceil(text)) + 2 * kPadX, kHeight);
  setVisible(label.isNotEmpty());
  repaint();
}

void FormatBadge::paint(juce::Graphics& g) {
  const auto box = getLocalBounds().toFloat();
  paint::border(g, box, 2.5f, theme::kTitanium.withAlpha(0.45f));
  paint::capText(g, label_, box, Fonts::mono(kFontPx, true), kFontPx, theme::kTitanium);
}

}  // namespace t3k::ui
