// The first thing a new player sees, and a menu command later: where the guitar
// comes in, where it is heard, and a rig between them, joined by one cable that
// lights up as far as the signal gets.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

#include "core/Tween.h"
#include "services/Services.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/Hardware.h"

namespace t3k::ui {

class SetupView : public juce::Component,
                  private ChainStore::Listener,
                  private PresetStore::Listener,
                  private AudioDeviceStore::Listener {
public:
  explicit SetupView(Services& services);
  ~SetupView() override;

  std::function<void()> onDone;
  std::function<void(int direction)> onStep;  // previous / next preset

  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::groupHandler(*this); }
  void paint(juce::Graphics& g) override;
  void resized() override;

private:
  class Plate;
  class Input;
  class Output;
  class Arrow;
  class Start;

  void chainChanged(const ChainState&) override;
  void presetsChanged(const std::vector<PresetInfo>&) override {
    chainChanged(services_.chain.state());
    offerRig();
  }
  void audioDeviceChanged() override { signalChanged(); }
  void signalChanged();
  // An empty bench gets a rig, so that the first string played is heard.
  void offerRig();
  juce::Rectangle<int> bench() const;
  bool low() const { return getHeight() < 560; }  // no room for the second line
  float scale() const;
  void placeGear();

  Services& services_;
  std::unique_ptr<Input> input_;
  std::unique_ptr<Output> output_;
  std::unique_ptr<Arrow> prev_, next_;
  std::unique_ptr<Start> start_, skip_;
  // The rig on its shelf, and where each piece takes the cable.
  std::vector<ChainItem> gear_;
  std::vector<std::unique_ptr<HardwareImage>> images_;
  std::vector<hardware::Place> places_;
  float cableY_ = 0, foot_ = 0;
  Tween land_;  // a new rig coming down on the shelf, 0 to 1
  Tween flow_;  // how far along the cable the light has come, 0 to 1
  float reach_ = 0;
  bool offered_ = false;
  juce::String rig_, place_;
};

}  // namespace t3k::ui
