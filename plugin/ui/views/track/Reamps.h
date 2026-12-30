// One clip played through other rigs, away from the audio device: at most two
// at a time, on threads of their own, none of them while something is being
// recorded. What comes out are files in the session's Audio folder. The ones
// that are not kept are deleted again.
#pragma once

#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "services/Studio.h"
#include "studio/recording/Reamp.h"

namespace t3k::ui::track {

class Reamps : private juce::AsyncUpdater {
public:
  struct Run {
    int id = 0;
    resoniq::NamedRig rig;
    std::atomic<float> progress{0.0f};
    bool kept = false;
    // Only once isDone().
    resoniq::Reamped result;
    std::optional<double> heard;  // how loud the take is that it was compared with
    bool isDone() const { return done; }
    bool isGood() const { return done && result.result.wasOk(); }

  private:
    friend class Reamps;
    bool started = false, done = false, dropped = false;  // message thread
    std::atomic<bool> cancelled{false}, finished{false};
    std::shared_ptr<resoniq::RigRenderer> renderer;
  };

  Reamps(Studio&, const juce::String& clipId);
  ~Reamps() override;

  int add(resoniq::NamedRig);
  void drop(int id);  // stops it, or throws its result away
  const std::vector<std::shared_ptr<Run>>& runs() const { return shown_; }
  Run* run(int id) const;
  void go();  // starts what waits, if it may

  std::function<void()> onDone;  // one of them has ended

private:
  void handleAsyncUpdate() override;
  void discard(const Run&) const;

  Studio& studio_;
  const juce::String clipId_;
  const juce::File folder_;
  std::vector<std::shared_ptr<Run>> shown_, all_;  // all_: also those that are still stopping
  int last_ = 0;
  juce::ThreadPool pool_;
};

}  // namespace t3k::ui::track
