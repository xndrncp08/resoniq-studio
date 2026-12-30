// One take of an unfolded clip, under its track. What is heard of it is lit. A
// click plays all of it, a drag only the stretch dragged over.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Desk.h"
#include "widgets/Accessible.h"

namespace t3k::ui::track {

class TakeLane : public juce::Component, public a11y::ContextMenuTarget {
public:
  static constexpr int kHeight = 40;

  TakeLane(Desk&, const juce::String& clipId, const juce::String& takeId);

  const juce::String& clipId() const { return clipId_; }
  const juce::String& takeId() const { return takeId_; }
  void sync(int lanesX);
  void chooseAll();
  // The same as a drag over the loop. False if the loop is not over the clip.
  bool chooseInLoop();
  bool loopIsOver() const;

  std::function<void(TakeLane&, juce::Point<int>)> onMenu;

  void paint(juce::Graphics&) override;
  void mouseEnter(const juce::MouseEvent&) override { repaint(); }
  void mouseExit(const juce::MouseEvent&) override { repaint(); }
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  bool keyPressed(const juce::KeyPress&) override;
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  void keyboardContextMenu() override;
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
  // Where the pieces of the clip begin and end, on the timeline.
  std::pair<std::int64_t, std::int64_t> reach() const;
  const resoniq::Take* take() const;
  bool isHeard() const;

  Desk& desk_;
  const juce::String clipId_, takeId_;
  int lanesX_ = 0, cancels_ = 0;
  bool pressed_ = false, dragged_ = false;
  std::int64_t pressAt_ = 0;
};

}  // namespace t3k::ui::track
