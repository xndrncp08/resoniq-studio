// What the parts of the Track view share: the session as it is on screen, the
// timeline, the waveforms, and what is selected.
//
// A drag shows its result without touching the session: preview() applies the
// change to a copy, and commit() makes it as one step to undo.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>

#include "Timeline.h"
#include "Waveforms.h"
#include "services/Services.h"

namespace t3k::ui::track {

class Desk : private Studio::Listener {
public:
  using Edit = std::function<bool(resoniq::SessionData&)>;

  struct Listener {
    virtual ~Listener() = default;
    virtual void sessionShown() {}     // the data, the selection or what is unfolded
    virtual void timelineMoved() {}    // zoomed or scrolled
    virtual void waveformsRead() {}
    virtual void transportMoved() {}   // at most once a frame
  };

  explicit Desk(Services&);
  ~Desk() override;

  Services& services;
  Studio& studio;
  Timeline timeline;
  Waveforms waveforms;

  // The session with the change being dragged, or null with none open.
  const resoniq::SessionData* data() const { return draft_ != nullptr ? draft_.get() : data_.get(); }
  juce::File audioFolder() const;
  std::shared_ptr<const Waveforms::Shape> shape(const resoniq::AudioRef&, bool growing = false);

  void preview(Edit);
  bool commit(const juce::String& name);
  void cancel();
  bool isDragging() const { return draft_ != nullptr; }
  int cancels() const { return cancels_; }  // how often one was given up
  bool edit(const juce::String& name, const Edit& change, const juce::String& gesture = {}) { return studio.edit(name, change, gesture); }

  const juce::StringArray& selection() const { return selection_; }
  bool isSelected(const juce::String& clipId) const { return selection_.contains(clipId); }
  void select(const juce::StringArray& clipIds);
  // The one clip that what acts on a clip acts on: the last selected.
  juce::String current() const { return selection_.isEmpty() ? juce::String() : selection_[selection_.size() - 1]; }

  // The clip whose takes are laid out under it; empty for none.
  const juce::String& unfolded() const { return unfolded_; }
  void unfold(const juce::String& clipId);
  // The lane of a track that is drawn; empty for none.
  juce::String lane(const juce::String& trackId) const;
  void showLane(const juce::String& trackId, const juce::String& target);

  // Zooming and scrolling go through here, so that everyone hears of it.
  void moveTimeline(const std::function<void(Timeline&)>& change);
  // The grid, or near it the play head or the edge of a clip that is not moving.
  std::int64_t snap(std::int64_t position, bool free, const juce::StringArray& moving = {}) const;

  void addListener(Listener* l) { listeners_.add(l); }
  void removeListener(Listener* l) { listeners_.remove(l); }

private:
  void studioChanged() override;
  void playHeadMoved() override;
  void adopt();
  void shown() {
    listeners_.call([](Listener& l) { l.sessionShown(); });
  }

  std::shared_ptr<const resoniq::SessionData> data_;
  std::unique_ptr<resoniq::SessionData> draft_;
  Edit change_;
  int cancels_ = 0;
  juce::File folder_;
  juce::StringArray selection_;
  juce::String unfolded_;
  std::map<juce::String, juce::String> lanes_;
  juce::ListenerList<Listener> listeners_;
};

}  // namespace t3k::ui::track
