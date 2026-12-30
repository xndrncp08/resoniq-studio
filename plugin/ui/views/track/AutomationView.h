// A lane under its track in which its level or its place in the image is drawn
// along the song: a click adds a point, points are dragged, a double-click
// takes one away.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Desk.h"
#include "Keys.h"

namespace t3k::ui::track {

class AutomationView : public juce::Component {
public:
  static constexpr int kHeight = 74;

  AutomationView(Desk&, const juce::String& trackId);
  const juce::String& trackId() const { return trackId_; }
  void sync(int lanesX);

  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  bool keyPressed(const juce::KeyPress&) override;
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
  const resoniq::Track* track() const;
  juce::String target() const { return desk_.lane(trackId_); }
  bool isPan() const { return target() == resoniq::AutomationLane::kPan; }
  std::vector<resoniq::AutomationPoint> points() const;
  float y(float value) const;
  float valueAt(float y) const;
  juce::String text(float value) const;
  int pointAt(juce::Point<float>) const;
  juce::Rectangle<float> graph() const;

  Desk& desk_;
  const juce::String trackId_;
  TinyKey level_, pan_, close_;
  int lanesX_ = 0, over_ = -1, chosen_ = -1, held_ = -1, cancels_ = 0;
  resoniq::AutomationPoint from_, now_;
};

}  // namespace t3k::ui::track
