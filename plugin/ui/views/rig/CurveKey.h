// A key that shows the curve a control takes from one end to the other, and
// steps to the next: even, logarithmic, or with soft ends.
#pragma once

#include <cmath>

#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/Clickable.h"

namespace t3k::ui {

class CurveKey : public Clickable {
public:
  CurveKey() {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTitle("Curve");
    setHelpText(help::text(help::Key::macroCurve));
    onClick = [this] {
      shape_ = (shape_ + 1) % 3;
      set(kIds[shape_]);
      help::announce(kNames[shape_]);
      if (onCurve) onCurve(kIds[shape_]);
    };
  }

  // The engine's name for the curve ("linear", "log" or "s").
  std::function<void(const juce::String&)> onCurve;
  void set(const juce::String& curve) {
    shape_ = curve == kIds[1] ? 1 : curve == kIds[2] ? 2 : 0;
    setDescription(kNames[shape_]);
    repaint();
  }

  void paintButton(juce::Graphics& g, bool over, bool down) override {
    paint::key(g, getLocalBounds().toFloat(), {over, down, false}, 4.0f);
    const auto area = getLocalBounds().toFloat().reduced(8.0f, 5.5f);
    juce::Path line;
    for (int i = 0; i <= 16; ++i) {
      const float n = static_cast<float>(i) / 16.0f;
      const float y = shape_ == 0 ? n : shape_ == 1 ? (std::pow(20.0f, n) - 1.0f) / 19.0f : n * n * (3.0f - 2.0f * n);
      const juce::Point<float> p(area.getX() + n * area.getWidth(), area.getBottom() - y * area.getHeight());
      if (i == 0) line.startNewSubPath(p);
      else line.lineTo(p);
    }
    g.setColour(over ? theme::kWhite : theme::kTitanium);
    g.strokePath(line, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (hasKeyboardFocus(false)) paint::border(g, getLocalBounds().toFloat(), 4.0f, theme::kWhite);
  }

private:
  static constexpr const char* kIds[] = {"linear", "log", "s"};
  static constexpr const char* kNames[] = {"Even", "Logarithmic", "Soft ends"};
  int shape_ = 0;
};

}  // namespace t3k::ui
