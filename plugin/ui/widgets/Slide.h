// A fader lying on its side: a cap on a track, for a level, a crossover or the
// place between two snapshots. It answers as a Knob does: drag (Shift for
// fine), Alt-click or double-click for its usual value, arrow keys, Home and
// End, Delete to reset. A press on the track brings the cap there.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

#include "core/Help.h"
#include "core/KnobScale.h"

namespace t3k::ui {

class Slide : public juce::Component {
public:
  struct Options {
    juce::String name;
    const KnobScale* scale = &scales::percent();
    std::optional<float> defaultValue;
    std::optional<help::Key> help;
    // Where the lit part of the track starts: its left end, or a value it is
    // about (0 dB, the middle).
    float from = 0.0f;
    int cap = 9;  // the cap's width
  };

  explicit Slide(Options options);

  float value() const { return value_; }
  bool dragging() const { return dragging_; }
  // From outside; ignored while it is held.
  void setValue(float normalised);
  void setName(const juce::String& name) { setTitle(name); }
  // A part that is off reads dimmer but still moves.
  void setDim(bool dim);

  std::function<void(float)> onChange;
  // Held, and let go of: the owner's one undo step.
  std::function<void(bool)> onDragStateChange;

  void paint(juce::Graphics& g) override;
  void mouseDown(const juce::MouseEvent& e) override;
  void mouseDrag(const juce::MouseEvent& e) override;
  void mouseUp(const juce::MouseEvent& e) override;
  void mouseDoubleClick(const juce::MouseEvent& e) override;
  void mouseEnter(const juce::MouseEvent&) override { repaint(); }
  void mouseExit(const juce::MouseEvent&) override { repaint(); }
  bool keyPressed(const juce::KeyPress& key) override;
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
  juce::Rectangle<float> track() const;
  void emit(float normalised);
  void nudgeTo(float normalised);  // one whole gesture
  bool reset();

  Options options_;
  float value_ = 0.0f, live_ = 0.0f, lastX_ = 0.0f;
  bool dragging_ = false, dim_ = false;
};

}  // namespace t3k::ui
