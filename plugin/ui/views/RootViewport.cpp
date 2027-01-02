#include "RootViewport.h"

#include "core/Theme.h"
#include "core/Workspace.h"

namespace t3k::ui {

RootViewport::RootViewport(Zoom& zoom, juce::Component& root) : DragScroller(Axis::both), zoom_(zoom), root_(root) {
  setScrollBarsShown(true, true);
  setScrollOnDragMode(ScrollOnDragMode::nonHover);
  setScrollBarThickness(10);
  for (auto* bar : {&getVerticalScrollBar(), &getHorizontalScrollBar()})
    bar->setColour(juce::ScrollBar::thumbColourId, theme::kTitanium.withAlpha(0.45f));
  sheet_.setInterceptsMouseClicks(false, true);
  sheet_.addAndMakeVisible(root_);
  setViewedComponent(&sheet_, false);
  zoom_.addListener(this);
}

RootViewport::~RootViewport() {
  zoom_.removeListener(this);
  setViewedComponent(nullptr, false);
}

void RootViewport::resized() {
  zoom_.setWindow(getWidth(), getHeight());
  layOut();
}

// The middle of the view stays where it was.
void RootViewport::zoomChanged() {
  const auto was = getViewArea().getCentre().toDouble();
  const double w = juce::jmax(1, sheet_.getWidth()), h = juce::jmax(1, sheet_.getHeight());
  layOut();
  setViewPosition(juce::roundToInt(was.x / w * sheet_.getWidth()) - getViewWidth() / 2,
                  juce::roundToInt(was.y / h * sheet_.getHeight()) - getViewHeight() / 2);
  if (auto* focused = juce::Component::getCurrentlyFocusedComponent()) reveal(*focused, 2);
}

void RootViewport::layOut() {
  if (getWidth() <= 0 || getHeight() <= 0) return;
  const double zoom = zoom_.factor();
  const auto needs = [zoom](int least) { return static_cast<int>(std::ceil(least * zoom)); };
  // One direction's scroll bar takes room from the other.
  const int bar = getScrollBarThickness();
  int w = getWidth(), h = getHeight();
  const bool across = w < needs(workspace::kMinWidth);
  if (across) h -= bar;
  const bool down = h < needs(workspace::kMinHeight);
  if (down) w -= bar;
  if (down && !across && w < needs(workspace::kMinWidth)) h -= bar;
  w = juce::jmax(w, needs(workspace::kMinWidth));
  h = juce::jmax(h, needs(workspace::kMinHeight));

  root_.setTransform(juce::AffineTransform::scale(static_cast<float>(zoom)));
  root_.setBounds(0, 0, static_cast<int>(std::ceil(w / zoom)), static_cast<int>(std::ceil(h / zoom)));
  sheet_.setSize(w, h);
  juce::Viewport::resized();
  if (auto* focused = juce::Component::getCurrentlyFocusedComponent()) reveal(*focused, 2);
}

}  // namespace t3k::ui
