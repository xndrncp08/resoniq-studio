// A clip on its track: moved by its body, trimmed at its ends, faded by its
// upper corners, turned up or down by the figure on its title. All of it has a
// key or a row in the menu too.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Keys.h"
#include "Desk.h"
#include "widgets/Accessible.h"

namespace t3k::ui::track {

// What the clips ask of the lanes they lie on.
class ClipHost {
public:
  virtual ~ClipHost() = default;
  virtual void openClipMenu(juce::Component& from, juce::Point<int> at) = 0;
  virtual void openRoom(const juce::String& clipId) = 0;
  // The track at that height of the lanes, if it can hold clips.
  virtual juce::String trackAt(int y) const = 0;
  virtual bool clipKey(const juce::KeyPress&) = 0;
};

class ClipView : public juce::Component, public a11y::ContextMenuTarget {
public:
  ClipView(Desk&, ClipHost&, const juce::String& clipId);

  const juce::String& id() const { return id_; }
  // The clip as it is now, or null when it has gone.
  const resoniq::Clip* clip() const;
  // The keys on its title, after the data or the size has changed.
  void sync(bool muted);

  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseEnter(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  bool keyPressed(const juce::KeyPress& key) override { return host_.clipKey(key); }
  void focusGained(FocusChangeType) override;
  void focusLost(FocusChangeType) override { repaint(); }
  void keyboardContextMenu() override;
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
  enum class Zone { body, start, end, fadeIn, fadeOut, gain };
  Zone zoneAt(juce::Point<float>) const;
  juce::Rectangle<float> box() const;  // from the clip's start to its end
  float fadeX(const resoniq::Clip&, bool in) const;
  juce::Rectangle<float> gainBox() const;
  bool hot() const;
  void setZone(Zone);

  Desk& desk_;
  ClipHost& host_;
  const juce::String id_;
  TinyKey takes_, reamp_;
  bool muted_ = false, over_ = false;

  Zone zone_ = Zone::body;
  bool pressed_ = false, dragged_ = false, onlyThis_ = false;
  std::int64_t pressAt_ = 0;
  int pressY_ = 0;
  resoniq::Clip from_;  // as it was when the drag began
  int cancels_ = 0;     // Desk::cancels() then: Escape ends the drag
};

}  // namespace t3k::ui::track
