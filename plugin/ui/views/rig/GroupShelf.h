// The library's groups: each saved run of blocks on a ledge of its own, with
// its name on the lip. A click patches it into the slot that asked, or the
// first free one; dragged, it is carried onto the bench as one. The name and
// the bin come out under the pointer. A deleted one leaves its place empty,
// with a key to have it back.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

#include "services/Services.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/DragScroller.h"

namespace t3k::ui {

class GroupShelf : public a11y::AccessibleGroup, private Groups::Listener, private juce::AsyncUpdater {
public:
  explicit GroupShelf(Services& services);
  ~GroupShelf() override;

  std::function<void(const Groups::Group&)> onPick;
  // In the hand: every move until it is let go.
  std::function<void(const Groups::Group&, const juce::MouseEvent&)> onCarry;
  std::function<void(const Groups::Group&)> onLetGo;

  DragScroller& scroller() { return scroller_; }

  void paintOverChildren(juce::Graphics& g) override;
  void resized() override;

private:
  class Place;
  class Wall;

  void groupsChanged() override { triggerAsyncUpdate(); }  // may come from a place's own click
  void handleAsyncUpdate() override;

  Services& services_;
  std::unique_ptr<Wall> wall_;
  DragScroller scroller_{DragScroller::Axis::vertical};
};

}  // namespace t3k::ui
