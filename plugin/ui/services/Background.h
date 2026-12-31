// One piece of work at a time off the message thread. The work returns what is
// to be done with its result, and that runs on the message thread, unless
// something newer was started, it was cancelled, or this is gone by then.
// Destroying it waits for the work, which looks at `Job::stop` often.
#pragma once

#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>

#include "core/AsyncScope.h"

namespace t3k::ui {

class Background {
public:
  struct Job {
    std::atomic<bool> stop{false};
    std::atomic<float> progress{0.0f};
    juce::CriticalSection cancelLock;
    std::function<void()> interrupt;  // only while a worker is waiting on a load
  };
  using Finish = std::function<void()>;
  using Work = std::function<Finish(Job&)>;

  explicit Background(juce::Thread::Priority priority = juce::Thread::Priority::normal)
      : pool_(juce::ThreadPoolOptions{}.withNumberOfThreads(1).withDesiredThreadPriority(priority)) {}
  ~Background() {
    cancel();
    pool_.removeAllJobs(true, -1);
  }

  void run(Work work) {
    cancel();
    job_ = std::make_shared<Job>();
    pool_.addJob([work = std::move(work), job = job_, reply = scope_.wrap([this](const Finish& finish) {
                    job_ = nullptr;
                    if (finish) finish();
                  })]() mutable {
      Finish finish;
      if (!job->stop) finish = work(*job);
      work = nullptr;  // what it held goes here, not on the message thread
      if (!job->stop) juce::MessageManager::callAsync([reply, finish] { reply(finish); });
    });
  }
  void cancel() {
    if (job_ != nullptr) {
      job_->stop = true;
      const juce::ScopedLock lock(job_->cancelLock);
      if (job_->interrupt) job_->interrupt();
    }
    job_ = nullptr;
    scope_.reset();
  }
  bool busy() const { return job_ != nullptr; }
  float progress() const { return job_ != nullptr ? job_->progress.load() : 0.0f; }

private:
  juce::ThreadPool pool_;
  std::shared_ptr<Job> job_;
  AsyncScope scope_;
};

}  // namespace t3k::ui
