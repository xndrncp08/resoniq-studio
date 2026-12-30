// The top of the machine: two reels, and between them the whole song as one
// thin length of tape. The tape winds from the left reel to the right one as
// the song goes by. A press on the song goes there; the frame is what the lanes
// show, and is dragged to show something else.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Desk.h"

namespace t3k::ui::track {

// A reel on its spindle. The metal's sheen stays where the light is, the
// openings turn.
class Reel : public juce::Component {
public:
  Reel() { setInterceptsMouseClicks(false, false); }
  // How much tape is on it, 0 to 1, and how far it has turned.
  void set(float wound, float angle);
  void paint(juce::Graphics&) override;

private:
  juce::Image metal_;  // the sheen, for a size
  float wound_ = 0.0f, angle_ = 0.0f;
};

class Bridge : public juce::Component, private Desk::Listener {
public:
  static constexpr int kHeight = 88;

  explicit Bridge(Desk&);
  ~Bridge() override;

  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;

private:
  void sessionShown() override;
  void timelineMoved() override;
  void waveformsRead() override { repaint(song()); }
  void transportMoved() override;
  juce::Rectangle<int> song() const;  // the length of tape between the reels
  double length() const;              // of what it shows, in samples
  float x(double position) const;
  void turnReels();

  Desk& desk_;
  Reel left_, right_;
  Timeline whole_;  // all of the song across the strip
  bool dragsView_ = false;
  double grabbed_ = 0.0;
  int headX_ = 0;
};

}  // namespace t3k::ui::track
