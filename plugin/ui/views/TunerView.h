// The chromatic tuner, over the bench: the note as large as the room allows
// over a tape of cents that slides under a fixed index (TunerTape.h), with
// which way to turn the peg, the error and the frequency under it.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

#include "services/Services.h"
#include "services/TunerFeed.h"
#include "widgets/IconButton.h"

namespace t3k::ui {

class TunerView : public juce::Component {
public:
  static constexpr int kCloseTop = 16, kCloseRight = 20, kCloseBox = 28, kCloseGlyph = 20;
  // Mute toggle sits just left of the ✕, same box.
  static constexpr int kMuteGap = 8;

  explicit TunerView(Services& services);
  ~TunerView() override;

  // The top-right ✕ (the header's tuner button also closes).
  std::function<void()> onClose;

  void paint(juce::Graphics& g) override;
  void resized() override;
  bool keyPressed(const juce::KeyPress& key) override;
  void focusGained(FocusChangeType) override;
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
  juce::String accessibleReading() const;

private:
  void feedChanged();
  void setMuted(bool muted);
  Backend& backend_;
  UiPrefs& prefs_;
  TunerFeed feed_;
  IconButton close_{Icon::X, kCloseBox, kCloseGlyph};
  // Silences the plugin output while the tuner is open. The backend clears the
  // mute when the tuner closes; the choice is saved and applied on each open.
  IconButton mute_{Icon::Volume2, kCloseBox, kCloseGlyph};
  bool muted_ = false;
  juce::Rectangle<int> note_, tape_, words_;
  // What the parts beside the tape show, so a change dirties only its own.
  juce::String shownNote_, shownWords_;
  bool announcedSignal_ = false;
};

}  // namespace t3k::ui
