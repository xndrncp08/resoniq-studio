#include "Task.h"

namespace t3k::ui::track {

namespace {
struct Worker : juce::Thread {
  explicit Worker(std::function<void()> work) : juce::Thread("Track task"), work_(std::move(work)) {}
  void run() override { work_(); }
  std::function<void()> work_;
};
}  // namespace

Task::~Task() {
  cancelled_ = true;
  if (thread_ != nullptr) thread_->waitForThreadToExit(-1);
  cancelPendingUpdate();
}

bool Task::start(Work work) {
  if (running_) return false;
  running_ = true;
  cancelled_ = false;
  progress_ = 0.0f;
  thread_ = std::make_unique<Worker>([this, work = std::move(work)] {
    then_ = work([this](double part) {
      progress_ = static_cast<float>(part);
      return !cancelled_;
    });
    triggerAsyncUpdate();
  });
  thread_->startThread(juce::Thread::Priority::low);
  return true;
}

void Task::handleAsyncUpdate() {
  thread_->waitForThreadToExit(-1);
  running_ = false;
  // It may start the next one.
  if (const auto then = std::exchange(then_, nullptr)) then();
}

}  // namespace t3k::ui::track
