// The transport at the left of the strip, in every view: back to the start, play,
// record, loop, where the play head is, the tempo, the metronome, and the
// practice tray.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

#include "services/Services.h"
#include "widgets/AccessibleGroup.h"

namespace t3k::ui {

class TransportBar : public a11y::AccessibleGroup, private Studio::Listener, private Panels::Listener {
public:
  static constexpr int kHeight = 26;

  explicit TransportBar(Services&);
  ~TransportBar() override;

  // Leaves out what matters least where there is little room.
  void fit(int width);
  void resized() override;

private:
  class Key;
  class Position;
  class TempoField;

  void studioChanged() override;
  void playHeadMoved() override;
  void panelsChanged() override { studioChanged(); }

  Services& services_;
  std::unique_ptr<Key> start_, play_, record_, loop_, click_, practice_;
  std::unique_ptr<Position> position_;
  std::unique_ptr<TempoField> tempo_;
};

}  // namespace t3k::ui
