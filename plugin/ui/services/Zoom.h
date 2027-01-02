// How large the interface is drawn: the user's own choice, 75% to 200%, apart
// from the size of the window. Fit to Window lets the window choose instead,
// so that the whole workspace stays in view. Remembered for the next start.
#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "UiPrefs.h"
#include "core/Workspace.h"

namespace t3k::ui {

class Zoom {
public:
  struct Listener {
    virtual ~Listener() = default;
    virtual void zoomChanged() = 0;
  };
  static constexpr double kLeast = 0.75, kMost = 2.0;
  static constexpr std::array<double, 10> kSteps{0.75, 0.8, 0.9, 1.0, 1.1, 1.25, 1.5, 1.6, 1.75, 2.0};

  explicit Zoom(UiPrefs& prefs) : prefs_(prefs) {
    fits_ = prefs.getBool(kFit, false);
    chosen_ = factor_ = limited(prefs.get(kLevel, "1").getDoubleValue());
  }

  double factor() const { return factor_; }
  bool fitsWindow() const { return fits_; }
  juce::String label() const { return juce::String(juce::roundToInt(factor_ * 100)) + "%"; }

  void set(double factor) {
    const bool wasFitted = fits_;
    fits_ = false;
    chosen_ = limited(factor);
    save();
    apply(chosen_, wasFitted);
  }
  void actualSize() { set(1.0); }
  // To the next step up or down from what is on screen, whatever set it.
  void step(int direction) {
    constexpr double kClose = 0.005;
    if (direction > 0) {
      const auto up = std::find_if(kSteps.begin(), kSteps.end(), [&](double s) { return s > factor_ + kClose; });
      set(up == kSteps.end() ? kMost : *up);
    } else {
      const auto down = std::find_if(kSteps.rbegin(), kSteps.rend(), [&](double s) { return s < factor_ - kClose; });
      set(down == kSteps.rend() ? kLeast : *down);
    }
  }
  void fitWindow() {
    const bool wasFitted = fits_;
    fits_ = true;
    save();
    apply(fitted(), !wasFitted);
  }

  // The shell, whenever the window changes size.
  void setWindow(int width, int height) {
    width_ = width;
    height_ = height;
    if (fits_) apply(fitted());
  }

  void addListener(Listener* l) { listeners_.add(l); }
  void removeListener(Listener* l) { listeners_.remove(l); }

private:
  static constexpr const char* kLevel = "studio.zoom";
  static constexpr const char* kFit = "studio.zoomFits";

  static double limited(double f) { return std::isfinite(f) ? juce::jlimit(kLeast, kMost, f) : 1.0; }
  // Whole percents, so dragging an edge does not redraw everything at every pixel.
  double fitted() const {
    if (width_ <= 0 || height_ <= 0) return chosen_;
    const double f = std::min(width_ / static_cast<double>(workspace::kFitWidth),
                              height_ / static_cast<double>(workspace::kFitHeight));
    return limited(std::floor(f * 100) / 100);
  }
  void apply(double factor, bool modeChanged = false) {
    if (!modeChanged && juce::approximatelyEqual(factor, factor_)) return;
    factor_ = factor;
    listeners_.call([](Listener& l) { l.zoomChanged(); });
  }
  void save() {
    prefs_.set(kLevel, juce::String(chosen_));
    prefs_.setBool(kFit, fits_);
  }

  UiPrefs& prefs_;
  double chosen_ = 1.0, factor_ = 1.0;
  bool fits_ = false;
  int width_ = 0, height_ = 0;
  juce::ListenerList<Listener> listeners_;
};

}  // namespace t3k::ui
