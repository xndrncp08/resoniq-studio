// A needle meter: the rendered instrument (design/equipment) with its needle
// drawn live from the pivot. Peak level of the main input or output on its
// own dBFS scale, falling back slower than it rises.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "services/MeterStore.h"

namespace t3k::ui {

class NeedleMeter : public juce::Component, private UiClock::Listener {
public:
  NeedleMeter(MeterStore& meters, UiClock& clock, juce::String meterId, const juce::String& name);
  ~NeedleMeter() override;

  // Where a level stands on the printed scale, 0 at its left end to 1.
  static float travel(float db);

  void paint(juce::Graphics& g) override;

private:
  void tick() override;

  MeterStore& meters_;
  UiClock& clock_;
  juce::String id_, name_;
  float travel_ = 0;
};

}  // namespace t3k::ui
