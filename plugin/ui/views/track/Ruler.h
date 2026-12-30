// The bars above the lanes. A press or a drag puts the play head there; the
// slot along its top holds the loop, which is drawn, moved and stretched.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Desk.h"

namespace t3k::ui::track {

class Ruler : public juce::Component, private Desk::Listener {
public:
  static constexpr int kHeight = 30, kLoop = 11;

  explicit Ruler(Desk&);
  ~Ruler() override;

  void paint(juce::Graphics&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
  void mouseMagnify(const juce::MouseEvent&, float factor) override;
  bool keyPressed(const juce::KeyPress&) override;
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
  enum class Zone { head, draw, body, start, end };
  Zone zoneAt(juce::Point<float>) const;
  void sessionShown() override { repaint(); }
  void timelineMoved() override { repaint(); }

  Desk& desk_;
  Zone zone_ = Zone::head;
  resoniq::TimeRange from_;
  std::int64_t pressAt_ = 0;
  juce::String gesture_;
};

// Where the song is, over the ruler and the lanes. Only its own narrow strip
// is drawn again as it moves.
class PlayHead : public juce::Component {
public:
  static constexpr int kGlow = 44, kRight = 8;  // each side of the line

  explicit PlayHead(Desk&);
  // `lanesX` is where the timeline begins in the parent.
  void place(int lanesX);
  void paint(juce::Graphics&) override;

private:
  Desk& desk_;
};

}  // namespace t3k::ui::track
