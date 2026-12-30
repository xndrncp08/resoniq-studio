// A track's module at the left: its name, whether it records, plays or is
// heard alone, its level with the signal behind it, and its place in the image.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Keys.h"
#include "Desk.h"
#include "widgets/SecondaryPress.h"

namespace t3k::ui::track {

class TrackHead : public juce::Component, public SecondaryPressTarget {
public:
  static constexpr int kWide = 192, kNarrow = 140, kLeast = 84;

  TrackHead(Desk&, const juce::String& trackId);

  const juce::String& id() const { return id_; }
  void sync(const resoniq::Track&);
  void setMeter(float db) { level_.setMeter(db); }
  void rename();  // opens the name for typing

  std::function<void(juce::Component& from, juce::Point<int> at)> onMenu;

  void paint(juce::Graphics&) override;
  void resized() override;
  bool hitTest(int x, int y) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void secondaryPress(const juce::MouseEvent& e) override;
  void keyboardContextMenu() override;
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
  juce::Rectangle<int> nameBox() const;
  void set(const char* name, const std::function<void(resoniq::Track&)>& change, const juce::String& gesture = {});

  Desk& desk_;
  const juce::String id_;
  juce::String name_, value_;
  resoniq::TrackKind kind_ = resoniq::TrackKind::guitar;
  bool levelLane_ = false, panLane_ = false;
  TinyKey arm_, mute_, solo_;
  Slide level_, pan_;
  std::unique_ptr<juce::TextEditor> editor_;
};

}  // namespace t3k::ui::track
