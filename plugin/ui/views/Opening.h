// The app opening: the two plates of Studio's mark slide shut, then give way
// to the workspace, which is already there and working underneath.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

#include "core/Brand.h"
#include "core/Theme.h"
#include "core/Tween.h"

namespace t3k::ui {

class Opening : public juce::Component {
public:
  static constexpr int kMs = 900;

  Opening() {
    setInterceptsMouseClicks(false, false);
    setAccessible(false);
  }
  std::function<void()> onDone;

  void start() { progress_.animateTo(1.0f, kMs); }

  void paint(juce::Graphics& g) override {
    const float t = progress_.value();
    const auto part = [t](float from, float to) { return juce::jlimit(0.0f, 1.0f, (t - from) / (to - from)); };
    const float shut = 1.0f - std::pow(1.0f - part(0.0f, 0.5f), 3.0f), gone = part(0.62f, 1.0f);
    g.fillAll(theme::kBlack.withAlpha(1.0f - gone));
    const float size = 84.0f + 10.0f * gone;
    Brand::drawStudioMark(g, juce::Rectangle<float>(size, size).withCentre(getLocalBounds().toFloat().getCentre()),
                          theme::kTitanium.interpolatedWith(theme::kWhite, shut).withAlpha(juce::jmin(shut * 1.5f, 1.0f) * (1.0f - gone)), 1.0f - shut);
  }

private:
  Tween progress_{*this, [this](float t) {
                    repaint();
                    if (t >= 1.0f && onDone) onDone();
                  }};
};

}  // namespace t3k::ui
