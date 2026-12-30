// A needle meter: the rendered instrument (design/equipment) with its needle
// drawn live from the pivot. Peak level of the main input or output on its
// own dBFS scale, falling back slower than it rises.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "services/MeterStore.h"

namespace t3k::ui {

class NeedleMeter : public juce::Component, private UiClock::Listener {
public:
  NeedleMeter(MeterStore& meters, UiClock& clock, juce::String meterId, const juce::String& name)
      : NeedleMeter(clock, [&meters, id = std::move(meterId)] { return meters.level(id); }, name) {}
  // Any level in dB, asked for on each tick; not from the constructor.
  NeedleMeter(UiClock& clock, std::function<float()> level, const juce::String& name);
  ~NeedleMeter() override;

  // Where a level stands on the printed scale, 0 at its left end to 1.
  static float travel(float db);

  void paint(juce::Graphics& g) override;

private:
  void tick() override;

  UiClock& clock_;
  std::function<float()> level_;
  juce::String name_;
  float travel_ = travel(MeterStore::kFloorDb);
};

}  // namespace t3k::ui
