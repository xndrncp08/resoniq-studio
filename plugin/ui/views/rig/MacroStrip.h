// The macros, in a strip along the foot of the bench: eight knobs that each
// move up to eight controls at once, and Tone Morph beside them. Out of the
// way until it is asked for (Panels::Id::macros).
//
// A macro's number is its key: press it, then move the control the macro
// should take (MacroLearn). Its name opens its deck, where everything it holds
// has a range and a curve (MacroDeck). The knob is the host's parameter.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

#include "MorphBay.h"
#include "services/Services.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/DragScroller.h"

namespace t3k::ui {

class MacroStrip : public juce::Component, private ChainStore::Listener, private MacroLearn::Listener {
public:
  static constexpr int kHeight = 96;

  explicit MacroStrip(Services& services);
  ~MacroStrip() override;

  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::groupHandler(*this); }
  void paint(juce::Graphics& g) override;
  void resized() override;

private:
  class Cell;

  void chainChanged(const ChainState& state) override;
  void macroLearnChanged() override;
  void macroLearned(int index, bool held) override;

  Services& services_;
  juce::Component board_;
  std::array<std::unique_ptr<Cell>, kNumMacros> cells_;
  bool asking_ = false;  // the toast up is its own
  MorphBay morph_;
  DragScroller scroller_{DragScroller::Axis::horizontal};  // before what it shows goes
};

}  // namespace t3k::ui
