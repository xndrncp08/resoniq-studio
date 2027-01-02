// The window's content: the root laid out in whatever room the window has at
// the current zoom, and drawn through that zoom. A window with less room than
// the interface needs scrolls instead of clipping. The plugin editor and the
// testbed both stand on this.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "services/Zoom.h"
#include "widgets/DragScroller.h"

namespace t3k::ui {

class RootViewport : public DragScroller, private Zoom::Listener {
public:
  RootViewport(Zoom& zoom, juce::Component& root);
  ~RootViewport() override;

  void resized() override;
  void lookAndFeelChanged() override {}

private:
  void zoomChanged() override;
  void layOut();

  Zoom& zoom_;
  juce::Component& root_;
  juce::Component sheet_;  // the root's size on screen
};

}  // namespace t3k::ui
