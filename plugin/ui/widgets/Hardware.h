// Blocks as the equipment they stand for (core/Equipment.h): which render a
// block uses, and that render with its controls, lamp and switches at the
// block's own settings. A capture stands as a piece of the same family as the
// gear it was made from; Studio never draws the real product.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

#include "Clickable.h"
#include "EnergyGlow.h"
#include "Knob.h"
#include "core/KnobScale.h"
#include "model/ChainState.h"

namespace t3k::ui::hardware {

juce::String shotFor(const ChainItem& item);
// A pedal at its default settings, before it is a block of the chain.
ChainItem itemFor(const FxSpec& spec);

// A pedal control's travel (0..1) and its value, both ways.
float travel(const FxParamSpec& spec, float value);
float valueAt(const FxParamSpec& spec, float travel);
KnobScale scaleFor(const FxParamSpec& spec);

// Where the block stands in `area`: on its lower edge, and where the cable
// meets its two sides, at `cableY` if it is as tall as that.
struct Place {
  juce::Rectangle<float> box;
  juce::Point<float> in, out;
  bool jacks = false;  // the ports are a pedal's jacks, which show a plug
};
Place placeIn(const ChainItem& item, juce::Rectangle<float> area, float cableY);

// A lit jewel lamp and the light it throws around it; `cm` is the scale.
void drawLamp(juce::Graphics& g, juce::Point<float> centre, float cm);

// The block in `box`, a box of its own shape.
void draw(juce::Graphics& g, const ChainItem& item, juce::Rectangle<float> box, bool on);

}  // namespace t3k::ui::hardware

namespace t3k::ui {

// A block standing on the bench, in a pool of light its own signal warms.
class HardwareImage : public juce::Component {
public:
  HardwareImage() { setInterceptsMouseClicks(false, false); }
  void setBlock(const ChainItem& item);
  void setOn(bool on);
  void setGlow(const Glow& glow);
  void setCableY(float y) { cableY_ = y; }
  void paint(juce::Graphics& g) override;

private:
  ChainItem item_;
  float cableY_ = 0;
  bool on_ = true;
  Glow glow_;
};

// A pedal to play: its knobs, switches and footswitch on the enclosure, and
// the settings read out under it.
class PedalPanel : public juce::Component {
public:
  explicit PedalPanel(const FxSpec& spec);
  ~PedalPanel() override;

  // The pedal at its full size and its settings, in a panel this wide.
  int heightFor(int width) const;

  void setValues(const FxValues& values);
  void setOn(bool on);
  // Which macros hold a parameter, and whether one is waiting to.
  void setMacroMarks(const std::function<juce::String(const char* param)>& numbers, bool wanted);

  std::function<void(const char* param, float value)> onChange;
  std::function<void()> onToggle;

  void paint(juce::Graphics& g) override;
  void resized() override;

private:
  class Switch;
  class Footswitch;

  const FxSpec& spec_;
  FxValues values_{};
  bool on_ = true;
  juce::Rectangle<float> pedal_;
  std::vector<std::unique_ptr<KnobScale>> scales_;  // the knobs keep pointers
  std::vector<std::unique_ptr<juce::Component>> controls_;  // by parameter
  std::unique_ptr<Footswitch> footswitch_;
};

}  // namespace t3k::ui
