// The small keys and sliders of the Track view.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

#include "core/Help.h"
#include "core/Icons.h"
#include "core/Theme.h"
#include "widgets/Clickable.h"

namespace t3k::ui::track {

// A key with a word or an icon on it.
class TinyKey : public Clickable {
public:
  TinyKey(const juce::String& word, const juce::String& name, help::Key help);
  TinyKey(Icon icon, const juce::String& name, help::Key help);

  void setWord(const juce::String& word);
  // The light it has when it is on: amber, unless it says something else.
  void setLit(bool lit, juce::Colour light = theme::kAmber);
  // Drawn as a lamp instead: the arm key.
  void setLamp(bool lamp) { lamp_ = lamp; }
  int bestWidth() const;

  void paintButton(juce::Graphics&, bool over, bool down) override;

private:
  juce::String word_;
  std::optional<Icon> icon_;
  juce::Colour light_ = theme::kAmber;
  bool lamp_ = false;
};

// A slot with a cap that slides along it. The level's slot is lit from behind
// by the signal; its scale is the meter's.
class Slide : public juce::Component {
public:
  enum class Kind { level, pan };
  static constexpr double kLeast = -60.0, kMost = 12.0;

  Slide(Kind kind, const juce::String& name, help::Key help);

  void setValue(double value);
  double value() const { return value_; }
  void setMeter(float db);
  juce::String text() const;

  // `gesture` is the same all through a drag, and empty for a single step.
  std::function<void(double value, const juce::String& gesture)> onChange;

  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override { set(0.0, {}); }
  void mouseEnter(const juce::MouseEvent&) override { repaint(); }
  void mouseExit(const juce::MouseEvent&) override { repaint(); }
  bool keyPressed(const juce::KeyPress&) override;
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
  void set(double value, const juce::String& gesture);
  double toTravel(double value) const;
  double fromTravel(double travel) const;
  juce::Rectangle<float> slot() const;

  const Kind kind_;
  double value_ = 0.0, from_ = 0.0;
  float meter_ = -100.0f;
  juce::String gesture_;
};

}  // namespace t3k::ui::track
