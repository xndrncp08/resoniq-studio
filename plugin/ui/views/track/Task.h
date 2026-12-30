// One slow thing at a time, away from the message thread: an export, a file
// that is read in. Ends with the view that started it, which waits for it.
#pragma once

#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>

#include "studio/recording/Exporter.h"

namespace t3k::ui::track {

class Task : private juce::AsyncUpdater {
public:
  // Runs on a thread of its own and gives what to do then on the message
  // thread. Nothing of it may be left once `Progress` said stop.
  using Work = std::function<std::function<void()>(const resoniq::Progress&)>;

  ~Task() override;
  bool start(Work);  // false while another runs
  void cancel() { cancelled_ = true; }
  bool isRunning() const { return running_; }
  float progress() const { return progress_; }

private:
  void handleAsyncUpdate() override;

  std::atomic<bool> cancelled_{false};
  std::atomic<float> progress_{0.0f};
  bool running_ = false;
  std::function<void()> then_;
  std::unique_ptr<juce::Thread> thread_;
};

}  // namespace t3k::ui::track
