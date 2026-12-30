#include "Reamps.h"

namespace t3k::ui::track {

namespace {
constexpr int kAtOnce = 2;  // each is a whole engine
}

Reamps::Reamps(Studio& studio, const juce::String& clipId)
    : studio_(studio),
      clipId_(clipId),
      folder_(studio.workstation().session()->audioFolder()),
      pool_(juce::ThreadPoolOptions{}.withThreadName("Reamp").withNumberOfThreads(kAtOnce).withDesiredThreadPriority(juce::Thread::Priority::low)) {}

Reamps::~Reamps() {
  for (const auto& r : all_) {
    r->cancelled = true;
    if (r->renderer != nullptr) r->renderer->cancel();
  }
  pool_.removeAllJobs(true, -1);
  cancelPendingUpdate();
  for (const auto& r : all_)
    if (r->finished) discard(*r);
}

int Reamps::add(resoniq::NamedRig rig) {
  auto run = std::make_shared<Run>();
  run->id = ++last_;
  run->rig = std::move(rig);
  shown_.push_back(run);
  all_.push_back(std::move(run));
  go();
  return last_;
}

Reamps::Run* Reamps::run(int id) const {
  for (const auto& r : shown_)
    if (r->id == id) return r.get();
  return nullptr;
}

void Reamps::drop(int id) {
  const auto it = std::find_if(shown_.begin(), shown_.end(), [&](const auto& r) { return r->id == id; });
  if (it == shown_.end()) return;
  const auto run = *it;
  shown_.erase(it);
  run->dropped = true;
  run->cancelled = true;
  if (run->renderer != nullptr) run->renderer->cancel();
  if (run->done) discard(*run);
  if (run->done || !run->started) std::erase(all_, run);
}

void Reamps::discard(const Run& run) const {
  if (!run.kept && run.result.result.wasOk() && run.result.take.wet.file.isNotEmpty()) folder_.getChildFile(run.result.take.wet.file).deleteFile();
}

void Reamps::go() {
  const auto data = studio_.data();
  if (data == nullptr || studio_.isRecording()) return;
  auto busy = std::count_if(all_.begin(), all_.end(), [](const auto& r) { return r->started && !r->done; });
  for (const auto& run : shown_) {
    if (busy >= kAtOnce) return;
    if (run->started) continue;
    ++busy;
    run->started = true;
    run->renderer = studio_.backend().makeRigRenderer();
    pool_.addJob([this, run, data, renderer = run->renderer] {
      auto result = resoniq::reampClip(*data, folder_, clipId_, run->rig, *renderer, [&](double part) {
        run->progress = static_cast<float>(part);
        return !run->cancelled;
      });
      if (result.result.wasOk()) {
        std::vector<resoniq::Reamped> one{std::move(result)};
        run->heard = resoniq::matchLoudness(*data, folder_, clipId_, one);
        result = std::move(one.front());
      }
      run->result = std::move(result);
      run->finished = true;
      triggerAsyncUpdate();
    });
  }
}

void Reamps::handleAsyncUpdate() {
  bool any = false;
  for (const auto& run : std::vector(all_)) {
    if (!run->finished || run->done) continue;
    run->done = any = true;
    run->renderer.reset();
    if (!run->dropped) continue;
    discard(*run);
    std::erase(all_, run);
  }
  go();
  if (any && onDone) onDone();
}

}  // namespace t3k::ui::track
