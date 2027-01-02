// Stage: the whole window as a floor unit, readable from standing height.
// The preset's name, the tuner always listening, both levels on needles, and
// eight footswitches: the four snapshots, then the rig's first four pedals
// (other blocks fill what is left). The same switches a MIDI footswitch is
// mapped to; on screen they are for a click, a tap or the keys 1 to 8, with
// the left and right arrows (what a page-turner pedal sends) for presets.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

#include "services/Services.h"
#include "services/TunerFeed.h"
#include "widgets/AccessibleGroup.h"
#include "rig/MorphBay.h"
#include "widgets/NeedleMeter.h"
#include "widgets/ParamControls.h"

namespace t3k::ui {

class StageView : public juce::Component, private ChainStore::Listener, private PresetStore::Listener {
public:
  static constexpr int kSwitches = 8;

  explicit StageView(Services& services);
  ~StageView() override;

  std::function<void()> onExit;
  std::function<void(int direction)> onStep;  // previous / next preset

  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::groupHandler(*this); }
  void paint(juce::Graphics& g) override;
  void resized() override;
  bool keyPressed(const juce::KeyPress& key) override;

private:
  class Stomp;
  class Arrow;
  class Exit;

  void chainChanged(const ChainState& state) override;
  void presetsChanged(const std::vector<PresetInfo>&) override { chainChanged(services_.chain.state()); }
  void press(int index);
  juce::Rectangle<int> tunerArea() const;
  void syncMacros(const ChainState& state);

  Services& services_;
  TunerFeed tuner_;
  NeedleMeter input_, output_;
  std::unique_ptr<Exit> exit_;
  std::unique_ptr<Arrow> prev_, next_;
  std::array<std::unique_ptr<Stomp>, kSwitches> stomps_;
  std::array<std::string, kSwitches> blocks_;  // the block a switch bypasses
  juce::String preset_, place_;
  // Over the floor, where the window has the height: the macros in use, and
  // the slide between two snapshots.
  std::vector<std::unique_ptr<ParamKnob>> macros_;
  juce::StringArray macroNames_;
  MorphBay morph_;
};

}  // namespace t3k::ui
