// The reamp room: rigs stood side by side, all playing the same take. A click
// on one hears it in the song, as loud as the others. Nothing of it is in the
// session until it is kept.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

#include "Desk.h"
#include "Keys.h"
#include "Reamps.h"
#include "services/UiClock.h"
#include "widgets/DragScroller.h"

namespace t3k::ui::track {

class Room : public juce::Component, private Desk::Listener, private UiClock::Listener {
public:
  static constexpr int kBest = 352, kHeading = 34;

  Room(Desk&, const juce::String& clipId);
  ~Room() override;

  // False if the clip has gone, and the room with it.
  bool isStanding() const { return clip() != nullptr; }
  const juce::String& clipId() const { return clipId_; }

  // 0 is the take as it is. Hearing the one that is playing stops it.
  void hear(int id);
  bool keep(int id);
  void drop(int id);
  void addLive();
  void addSnapshot(int index);
  void addPreset(const juce::String& presetId, const juce::String& name);
  const Reamps& reamps() const { return reamps_; }
  int heard() const { return heard_; }

  std::function<void()> onClose;

  void paint(juce::Graphics&) override;
  void resized() override;

private:
  class Stand;
  class Shelf;

  const resoniq::Clip* clip() const;
  void add(const juce::var& rig, const juce::String& name, const juce::String& error);
  void sync();
  void play();       // hands the player what is to be heard
  double common() const;  // the loudness all are heard at
  void sessionShown() override;
  void waveformsRead() override;
  void transportMoved() override;
  void tick() override;

  Desk& desk_;
  const juce::String clipId_, takeId_;
  int heard_ = 0;
  std::shared_ptr<const resoniq::SessionData> handed_;  // the session that was last played in here, changed
  Reamps reamps_;
  TinyKey close_;
  DragScroller scroller_{DragScroller::Axis::horizontal};
  juce::Component floor_;
  std::vector<std::unique_ptr<Stand>> stands_;
  std::unique_ptr<Shelf> shelf_;
};

}  // namespace t3k::ui::track
