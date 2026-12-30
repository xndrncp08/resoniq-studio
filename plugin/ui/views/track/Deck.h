// The tracks: their modules at the left, and the lanes their tape lies on.
// Lanes and clips move sideways with the timeline, the whole of it up and down
// by a scroller.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

#include "ClipView.h"
#include "Desk.h"
#include "TrackHead.h"
#include "widgets/ContextMenu.h"
#include "widgets/DragScroller.h"

namespace t3k::ui::track {

class Deck : public juce::Component, public ClipHost, private Desk::Listener, private UiClock::Listener {
public:
  explicit Deck(Desk&);
  ~Deck() override;

  DragScroller& scroller() { return scroller_; }
  // Where the lanes begin, over which the timeline is drawn.
  int lanesX() const { return lanesX_; }
  void setHeadWidth(int width);

  // What the keys and the menus do with the selected clips.
  bool clipKey(const juce::KeyPress&) override;
  bool split();
  bool duplicate();
  bool remove();
  bool nudge(int steps);
  bool trimToHead(bool start);
  bool fadeToHead(bool in);
  bool turn(double db);
  bool crossfade();
  void loopSelection();
  void takeUpRig(const juce::String& clipId);  // to the live rig

  void openClipMenu(juce::Component& from, juce::Point<int> at) override;
  void openRoom(const juce::String& clipId) override {
    if (onRoom) onRoom(clipId);
  }
  juce::String trackAt(int y) const override;
  void openTrackMenu(TrackHead&, juce::Point<int> at);
  void openAddMenu();
  juce::String addTrack(resoniq::TrackKind);

  std::function<void(const juce::String& clipId)> onRoom;
  std::function<void(const juce::String& trackId)> onImport;

  void paint(juce::Graphics&) override;
  void paintOverChildren(juce::Graphics&) override;
  void resized() override;

private:
  class Sheet;
  class Lanes;
  class Growing;
  struct Row {
    juce::String trackId;
    int y = 0, height = 0;
    int laneHeight = 0, takesHeight = 0;
    int bottom() const { return y + height + laneHeight + takesHeight; }
  };

  void sessionShown() override;
  void timelineMoved() override;
  void waveformsRead() override;
  void transportMoved() override;
  void tick() override;

  void layOut();       // rows, heads and what lies on them
  void placeClips();
  void syncRecording();
  bool headInside(const resoniq::Clip&) const;
  void open(std::vector<ContextMenu::Item> items, juce::Component& from, juce::Point<int> at);

  Desk& desk_;
  int headWidth_ = TrackHead::kWide, lanesX_ = 0;
  std::vector<Row> rows_;
  DragScroller scroller_{DragScroller::Axis::vertical};
  std::unique_ptr<Sheet> sheet_;
  std::unique_ptr<Lanes> lanes_;
  std::vector<std::unique_ptr<TrackHead>> heads_;
  std::vector<std::unique_ptr<ClipView>> clips_;
  std::vector<std::unique_ptr<Growing>> growing_;
  std::unique_ptr<TinyKey> add_;
  std::unique_ptr<ContextMenu> menu_;
  std::map<juce::String, float> levels_;  // of the meters, as they fall
  bool wasRecording_ = false;
};

}  // namespace t3k::ui::track
