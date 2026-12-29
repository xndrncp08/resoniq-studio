// The library's pedals: every effect Studio has, standing on ledges like the
// ones on the bench, by what it does. A click patches one into the slot that
// asked for it, or the first free one; dragged, it is carried onto the bench
// and lands where it is let go. Needs no account and no network.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

#include "../../../include/FxEngine.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/DragScroller.h"

namespace t3k::ui {

class PedalShelf : public a11y::AccessibleGroup {
public:
  PedalShelf();
  ~PedalShelf() override;

  std::function<void(const FxSpec&)> onPick;
  // In the hand: every move until it is let go.
  std::function<void(const FxSpec&, const juce::MouseEvent&)> onCarry;
  std::function<void(const FxSpec&)> onLetGo;

  DragScroller& scroller() { return scroller_; }

  void paintOverChildren(juce::Graphics& g) override;
  void resized() override;

private:
  class Pedal;
  class Wall;

  std::unique_ptr<Wall> wall_;
  DragScroller scroller_{DragScroller::Axis::vertical};
};

}  // namespace t3k::ui
