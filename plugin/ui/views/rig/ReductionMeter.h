// How far a compressor or a limiter turns the level down, read as on the
// hardware: the light runs back from 0 at the right.
#pragma once

#include <algorithm>
#include <cmath>

#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "services/MeterStore.h"

namespace t3k::ui {

class ReductionMeter : public juce::Component, private MeterStore::Listener {
public:
  static constexpr int kHeight = 40;
  static bool fits(const char* pedal) { return juce::String(pedal) == "compressor" || juce::String(pedal) == "limiter"; }

  ReductionMeter(MeterStore& meters, std::string blockId) : meters_(meters), blockId_(std::move(blockId)) {
    setHelpText(help::text(help::Key::reduction));
    setAccessible(false);  // it changes many times a second
    meters_.addListener(this);
    db_ = meters_.reduction(blockId_);
  }
  ~ReductionMeter() override { meters_.removeListener(this); }

  // A bypassed pedal turns nothing down; the engine keeps its last reading.
  void setOn(bool on) {
    if (std::exchange(on_, on) != on) repaint();
  }

  void paint(juce::Graphics& g) override {
    const float db = on_ ? db_ : 0.0f;
    auto area = getLocalBounds();
    auto figures = area.removeFromBottom(14);
    const auto well = area.toFloat();
    paint::well(g, well);
    paint::text(g, "REDUCTION", area.reduced(10, 0), Fonts::panel(8.0f), theme::kGray);
    paint::text(g, db > 0 ? juce::String::fromUTF8("\xe2\x88\x92") + juce::String(db, 1) : juce::String("0"), area.reduced(10, 0), Fonts::mono(11.0f),
                db > 0 ? theme::kWhite : theme::kGray, juce::Justification::centredRight);

    const auto rail = ladder();
    const int bars = juce::roundToInt(rail.getWidth() / kPitch);
    const float lit = position(db) * static_cast<float>(bars);
    for (int i = 0; i < bars; ++i) {
      const auto bar = juce::Rectangle<float>(rail.getRight() - (static_cast<float>(i) + 1.0f) * kPitch, rail.getY(), kPitch - 2.0f, rail.getHeight());
      g.setColour(static_cast<float>(i) + 0.5f < lit ? theme::kAmber : theme::kWhite.withAlpha(0.09f));
      g.fillRect(bar);
    }
    for (const int mark : {0, 3, 6, 12, 20}) {
      const float x = rail.getRight() - position(static_cast<float>(mark)) * rail.getWidth();
      paint::text(g, juce::String(mark), figures.withX(juce::roundToInt(x) - 12).withWidth(24), Fonts::mono(9.0f), theme::kGray,
                  juce::Justification::centred);
    }
  }

private:
  static constexpr float kPitch = 5.0f, kMost = 20.0f;
  // The first few dB matter most, so they get the most room.
  static float position(float db) { return std::sqrt(std::clamp(db / kMost, 0.0f, 1.0f)); }
  juce::Rectangle<float> ladder() const {
    return getLocalBounds().withTrimmedBottom(14).withTrimmedLeft(84).withTrimmedRight(50).toFloat().withSizeKeepingCentre(
        std::max(0.0f, static_cast<float>(getWidth() - 134)), 8.0f);
  }
  void reductionChanged(const std::string& blockId) override {
    if (blockId != blockId_) return;
    db_ = meters_.reduction(blockId_);
    if (on_) repaint();
  }

  MeterStore& meters_;
  const std::string blockId_;
  float db_ = 0;
  bool on_ = true;
};

}  // namespace t3k::ui
