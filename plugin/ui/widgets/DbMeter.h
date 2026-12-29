// Main input/output meter (port of DbMeter.tsx): a dB label rail beside one
// dot column, or two (L/R) sharing the scale in stereo. The meter keeps a
// fixed mono-width footprint; in stereo the labels+dots row widens by one
// column and overflows the footprint symmetrically, so the dot pair's centre
// lands where the mono column's was (over the gain knob) and the label gap
// stays constant. That overflow is 5.5px, so the whole meter is painted in
// float coordinates instead of positioned as child components.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

#include "DotMeter.h"
#include "services/MeterStore.h"

namespace t3k::ui {

class DbMeter : public juce::Component, private MeterStore::Listener {
public:
  enum class Labels { left, right };

  static constexpr float kDotSize = 3, kDotGap = 2;
  static constexpr int kLadder = 19;  // one column, or two with a gap between
  static constexpr float kColumnGap = 3;
  static constexpr float kLabelGap = 6;
  static constexpr float kLabelWidth = 16;
  static constexpr int kWidth = kLadder + static_cast<int>(kLabelGap + kLabelWidth);

  // `height` is the requested column extent; the meter rounds down to whole
  // dots and sizes itself to the actual column height.
  DbMeter(MeterStore& meters, bool input, int height, Labels labels);
  ~DbMeter() override;

  void setStereo(bool stereo);
  bool stereo() const { return columns_.size() == 2; }
  // Local centre of column `i`'s clip LED (testbed drives hover it).
  juce::Point<int> clipDotCentre(int column) const;

  void paint(juce::Graphics& g) override;
  void mouseMove(const juce::MouseEvent& e) override;
  void mouseExit(const juce::MouseEvent& e) override;
  void mouseDown(const juce::MouseEvent& e) override;
  // Keyboard / screen reader, only while a column's clip is latched (see
  // clipA11y): Enter, Space or the press action clears every lit column.
  bool keyPressed(const juce::KeyPress& key) override;
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
  bool anyClipped() const;
  void clearClips();
  void syncLatch();
  void meterChanged(const juce::String& id) override;
  // The dots' box for column `i` in local float coordinates.
  juce::Rectangle<float> columnBox(int i) const;
  // Index of the column whose lit clip LED is under `p`, or -1.
  int clipColumnAt(juce::Point<int> p) const;
  void refreshAffordance(juce::Point<int> p);

  MeterStore& meters_;
  bool input_;
  Labels labels_;
  DotRail rail_;
  std::vector<juce::String> columns_;  // meter ids, left to right
  bool latched_ = false;
};

}  // namespace t3k::ui
