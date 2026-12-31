#include "Phrase.h"

#include "studio/recording/ClipLayer.h"
#include "studio/recording/IntegratedLoudness.h"
#include "studio/recording/Resampler.h"

namespace t3k::ui {

namespace {
constexpr float kNote = 0.0056f;         // -45 dBFS: louder than hum, quieter than a soft note
constexpr double kPreRoll = 0.1;         // of what came before that, for the pick's own noise
constexpr int kPeaksPerSecond = 20;
constexpr int kStep = 4096;
}  // namespace

std::vector<float> peaksOf(const juce::AudioBuffer<float>& audio, int count) {
  std::vector<float> peaks(static_cast<size_t>(std::max(0, count)), 0.0f);
  const auto n = static_cast<juce::int64>(audio.getNumSamples());
  for (int i = 0; i < count; ++i) {
    const auto from = static_cast<int>(n * i / count), to = static_cast<int>(n * (i + 1) / count);
    if (to > from) peaks[static_cast<size_t>(i)] = audio.getMagnitude(from, to - from);
  }
  return peaks;
}

// --- Capture -----------------------------------------------------------------

void PhraseCapture::start() {
  cancel();
  rate_ = station_.sampleRate();
  for (auto& side : dry_) {
    side.clear();
    side.reserve(static_cast<size_t>(rate_ * (Phrase::kMostSeconds + 1.0)));
  }
  peaks_.clear();
  length_ = 0;
  level_ = -100.0f;
  for (auto& c : read_) c.resize(kStep);
  // What the ring still holds is from the last time it was on.
  std::array<float*, resoniq::AudioTap::kChannels> into{read_[0].data(), read_[1].data(), read_[2].data(), read_[3].data()};
  while (station_.tap.read(into.data(), kStep) > 0) {}
  lost_ = station_.tap.dropped();
  station_.tap.setEnabled(true);
  state_ = State::waiting;
  startTimerHz(30);
  if (onChange) onChange();
}

void PhraseCapture::cancel() {
  if (state_ == State::idle) return;
  stopTimer();
  station_.tap.setEnabled(false);
  state_ = State::idle;
  if (onChange) onChange();
}

void PhraseCapture::stop() {
  if (state_ == State::idle) return;
  timerCallback();  // what came in since the last look
  if (state_ != State::idle) finish();
}

void PhraseCapture::timerCallback() {
  if (std::abs(station_.sampleRate() - rate_) > 0.5) {
    cancel();
    if (onProblem) onProblem("The sample rate changed. Play it again.");
    return;
  }
  std::array<float*, resoniq::AudioTap::kChannels> into{read_[0].data(), read_[1].data(), read_[2].data(), read_[3].data()};
  float loudest = 0.0f;
  bool any = false;
  for (int n = station_.tap.read(into.data(), kStep); n > 0; n = station_.tap.read(into.data(), kStep)) {
    any = true;
    // The guitar as it came in, on whichever input of the pair it is.
    for (size_t c = 0; c < dry_.size(); ++c)
      for (int i = 0; i < n; ++i) {
        const float v = read_[2 + c][static_cast<size_t>(i)];
        dry_[c].push_back(std::isfinite(v) ? v : 0.0f);
        loudest = std::max(loudest, std::abs(dry_[c].back()));
      }
  }
  if (station_.tap.dropped() != lost_) {
    cancel();
    if (onProblem) onProblem("The Mac was too busy to record that. Play it again.");
    return;
  }
  if (!any) return;
  level_ = juce::Decibels::gainToDecibels(loudest);
  if (state_ == State::waiting) {
    size_t first = dry_[0].size();
    for (const auto& side : dry_)
      for (size_t i = 0; i < first; ++i)
        if (std::abs(side[i]) >= kNote) first = i;
    if (first < dry_[0].size()) state_ = State::recording;
    const auto keep = static_cast<size_t>(kPreRoll * rate_);
    for (auto& side : dry_) side.erase(side.begin(), side.begin() + static_cast<std::ptrdiff_t>(first > keep ? first - keep : 0));
  }
  if (state_ == State::recording) {
    length_ = static_cast<int>(dry_[0].size());
    const auto each = static_cast<size_t>(rate_ / kPeaksPerSecond);
    while ((peaks_.size() + 1) * each <= dry_[0].size()) {
      float peak = 0.0f;
      for (size_t i = peaks_.size() * each; i < (peaks_.size() + 1) * each; ++i) peak = std::max({peak, std::abs(dry_[0][i]), std::abs(dry_[1][i])});
      peaks_.push_back(peak);
    }
    if (seconds() >= Phrase::kMostSeconds) return finish();
  }
  if (onChange) onChange();
}

void PhraseCapture::finish() {
  const bool heard = state_ == State::recording;
  const double length = seconds();
  cancel();
  if (!heard || length < Phrase::kLeastSeconds) {
    if (onProblem) onProblem(heard ? "That was too short. Play for ten seconds or so." : "No guitar was heard.");
    return;
  }
  Phrase phrase;
  phrase.name = "Just played";
  phrase.sampleRate = rate_;
  auto audio = std::make_shared<juce::AudioBuffer<float>>(1, length_);
  const auto loud = [&](const std::vector<float>& side) { return juce::FloatVectorOperations::findMaximum(side.data(), length_) - juce::FloatVectorOperations::findMinimum(side.data(), length_); };
  const float left = loud(dry_[0]), right = loud(dry_[1]);
  // An input nothing is plugged into would only halve the other.
  const float l = left < 0.01f * right ? 0.0f : right < 0.01f * left ? 1.0f : 0.5f;
  audio->copyFrom(0, 0, dry_[0].data(), length_, l);
  audio->addFrom(0, 0, dry_[1].data(), length_, 1.0f - l);
  phrase.peaks = peaks_;
  phrase.dry = std::move(audio);
  if (onDone) onDone(std::move(phrase));
}

// --- Takes -------------------------------------------------------------------

std::vector<DryTake> dryTakes(const resoniq::SessionData& data) {
  std::vector<DryTake> takes;
  for (const auto& track : data.tracks)
    for (const auto& clip : track.clips)
      for (const auto& take : clip.takes) {
        if (take.di.file.isEmpty() || static_cast<double>(take.length) < Phrase::kLeastSeconds * data.sampleRate) continue;
        const auto name = clip.takes.size() > 1 && take.name.isNotEmpty() ? track.name + ", " + take.name : track.name;
        takes.push_back({name, take.di, take.length});
      }
  std::reverse(takes.begin(), takes.end());  // the newest first
  return takes;
}

Phrase readTake(const DryTake& take, const juce::File& audioFolder, double sampleRate, juce::String& problem) {
  resoniq::rec::AudioFiles files(audioFolder, sampleRate);
  const int n = static_cast<int>(std::min<std::int64_t>(take.length, static_cast<std::int64_t>(Phrase::kMostSeconds * sampleRate)));
  juce::AudioBuffer<float> both(2, n);
  files.read(take.file.file, take.file.start, n, both.getWritePointer(0), both.getWritePointer(1));
  if (!files.problems().isEmpty()) {
    problem = files.problems().joinIntoString(" ");
    return {};
  }
  if (both.getMagnitude(0, n) < kNote) {
    problem = "There is no guitar in the first half minute of that take.";
    return {};
  }
  Phrase phrase;
  phrase.name = take.name;
  phrase.sampleRate = sampleRate;
  auto audio = std::make_shared<juce::AudioBuffer<float>>(1, n);
  audio->copyFrom(0, 0, both, 0, 0, n);
  phrase.peaks = peaksOf(*audio, std::max(1, juce::roundToInt(n / sampleRate * kPeaksPerSecond)));
  phrase.dry = std::move(audio);
  return phrase;
}

// --- Through a rig -----------------------------------------------------------

Audio playThrough(Background::Job& job, resoniq::RigRenderer& renderer, const juce::var& rig, const Phrase& phrase, const Progressed& progress, juce::String& problem) {
  constexpr int kBlock = 512;
  {
    const juce::ScopedLock lock(job.cancelLock);
    if (job.stop) return nullptr;
    job.interrupt = [&renderer] { renderer.cancel(); };
  }
  {
    const juce::ScopeGuard clear{[&] {
      const juce::ScopedLock lock(job.cancelLock);
      job.interrupt = {};
    }};
    if (!renderer.prepare(rig, phrase.sampleRate, kBlock, problem) || job.stop) {
      if (problem.isEmpty()) problem = "The rig could not be loaded.";
      return nullptr;
    }
  }
  const int length = phrase.dry->getNumSamples(), latency = std::max(0, renderer.latencySamples());
  auto out = std::make_shared<juce::AudioBuffer<float>>(2, length);
  out->clear();
  juce::AudioBuffer<float> block(2, kBlock);
  for (int at = 0; at < length + latency; at += kBlock) {
    block.clear();
    if (const int n = std::min(kBlock, length - at); n > 0)
      for (int c = 0; c < 2; ++c) block.copyFrom(c, 0, *phrase.dry, 0, at, n);
    renderer.process(block);
    const int first = std::max(0, latency - at), end = std::min(kBlock, length + latency - at);
    for (int c = 0; c < 2 && end > first; ++c) {
      const auto* from = block.getReadPointer(c);
      for (int i = first; i < end; ++i)
        if (!std::isfinite(from[i])) {
          problem = "The rig made invalid sound.";
          return nullptr;
        }
      out->copyFrom(c, at + first - latency, block, c, first, end - first);
    }
    if (progress && !progress(std::min(1.0, static_cast<double>(at + kBlock) / (length + latency)))) return nullptr;
  }
  return out;
}

Audio atRate(const juce::AudioBuffer<float>& audio, double from, double to) {
  const int channels = audio.getNumChannels(), n = audio.getNumSamples();
  if (std::abs(from - to) < 0.5) return std::make_shared<juce::AudioBuffer<float>>(audio);
  resoniq::rec::Resampler resampler(from, to, channels);
  std::vector<std::vector<float>> made(static_cast<size_t>(channels));
  resampler.process(audio.getArrayOfReadPointers(), n, made);
  resampler.finish(made);
  auto out = std::make_shared<juce::AudioBuffer<float>>(channels, static_cast<int>(made.front().size()));
  for (int c = 0; c < channels; ++c) out->copyFrom(c, 0, made[static_cast<size_t>(c)].data(), out->getNumSamples());
  return out;
}

std::optional<double> loudnessOf(const juce::AudioBuffer<float>& audio, double sampleRate) {
  if (audio.getNumChannels() < 1) return {};
  resoniq::rec::IntegratedLoudness meter(sampleRate);
  meter.add(audio.getReadPointer(0), audio.getReadPointer(audio.getNumChannels() > 1 ? 1 : 0), audio.getNumSamples());
  return meter.lufs();
}

}  // namespace t3k::ui
