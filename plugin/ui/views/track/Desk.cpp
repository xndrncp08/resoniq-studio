#include "Desk.h"

#include "Edits.h"

namespace t3k::ui::track {

namespace {
constexpr double kNear = 7.0;  // points from an edge that a drag jumps to
}

Desk::Desk(Services& s) : services(s), studio(s.studio) {
  waveforms.onRead = [this] { listeners_.call([](Listener& l) { l.waveformsRead(); }); };
  studio.addListener(this);
  adopt();
}

Desk::~Desk() { studio.removeListener(this); }

juce::File Desk::audioFolder() const {
  auto* session = studio.available() ? studio.workstation().session() : nullptr;
  return session != nullptr ? session->audioFolder() : juce::File();
}

std::shared_ptr<const Waveforms::Shape> Desk::shape(const resoniq::AudioRef& ref, bool growing) {
  return ref.file.isEmpty() ? nullptr : waveforms.get(audioFolder().getChildFile(ref.file), growing);
}

void Desk::adopt() {
  data_ = studio.data();
  const auto folder = audioFolder();
  if (folder != folder_) {
    folder_ = folder;
    selection_.clear();
    unfolded_.clear();
    lanes_.clear();
    draft_.reset();
    change_ = nullptr;
    waveforms.keepOnly({});
    if (data_ != nullptr) {
      timeline.setTempo(data_->tempo, data_->sampleRate);
      timeline.setEnd(data_->end());
      timeline.showAll();
    }
  }
  if (data_ == nullptr) return;
  timeline.setTempo(data_->tempo, data_->sampleRate);
  timeline.setEnd(data_->end());
  // Read ahead of being drawn, the takes that are not heard too.
  for (const auto& t : data_->tracks)
    for (const auto& c : t.clips)
      for (const auto& take : c.takes) {
        shape(take.di);
        shape(take.wet);
      }
  for (int i = selection_.size(); --i >= 0;)
    if (resoniq::findClip(*data_, selection_[i]).second == nullptr) selection_.remove(i);
  if (unfolded_.isNotEmpty() && resoniq::findClip(*data_, unfolded_).second == nullptr) unfolded_.clear();
}

void Desk::studioChanged() {
  // An undo in the middle of a drag, say: what was dragged may be gone.
  if (draft_ != nullptr && studio.data() != data_) cancel();
  adopt();
  shown();
}

void Desk::playHeadMoved() {
  listeners_.call([](Listener& l) { l.transportMoved(); });
}

void Desk::preview(Edit change) {
  if (data_ == nullptr) return;
  auto draft = std::make_unique<resoniq::SessionData>(*data_);
  if (!change(*draft)) return;  // stays at the last that could be done
  draft_ = std::move(draft);
  change_ = std::move(change);
  shown();
}

bool Desk::commit(const juce::String& name) {
  if (draft_ == nullptr) return false;
  const auto change = std::move(change_);
  change_ = nullptr;
  draft_.reset();
  const bool done = studio.edit(name, change);
  if (!done) shown();  // back to how it was
  return done;
}

void Desk::cancel() {
  if (draft_ == nullptr) return;
  ++cancels_;
  draft_.reset();
  change_ = nullptr;
  shown();
}

void Desk::select(const juce::StringArray& clipIds) {
  if (selection_ == clipIds) return;
  selection_ = clipIds;
  shown();
}

void Desk::unfold(const juce::String& clipId) {
  if (unfolded_ == clipId) return;
  unfolded_ = clipId;
  shown();
}

juce::String Desk::lane(const juce::String& trackId) const {
  const auto it = lanes_.find(trackId);
  return it != lanes_.end() ? it->second : juce::String();
}

void Desk::showLane(const juce::String& trackId, const juce::String& target) {
  lanes_[trackId] = target;
  shown();
}

void Desk::moveTimeline(const std::function<void(Timeline&)>& change) {
  change(timeline);
  listeners_.call([](Listener& l) { l.timelineMoved(); });
}

std::int64_t Desk::snap(std::int64_t position, bool free, const juce::StringArray& moving) const {
  position = std::max<std::int64_t>(0, position);
  if (free) return position;
  auto best = timeline.snapped(position);
  const auto near = static_cast<std::int64_t>(kNear * timeline.samplesPerPoint());
  auto closest = std::min(near, std::abs(best - position) + 1);
  const auto offer = [&](std::int64_t edge) {
    if (const auto away = std::abs(edge - position); away < closest) {
      closest = away;
      best = edge;
    }
  };
  if (!studio.isPlaying()) offer(studio.position());
  if (data_ != nullptr)
    for (const auto& t : data_->tracks)
      for (const auto& c : t.clips)
        if (!moving.contains(c.id)) {
          offer(c.position);
          offer(c.end());
        }
  return best;
}

}  // namespace t3k::ui::track
