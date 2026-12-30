#include "Waveforms.h"

#include <algorithm>
#include <cmath>

namespace t3k::ui::track {

namespace {
constexpr int kChunk = 1 << 16;      // samples read at once
constexpr int kLookAgainMs = 200;    // at a recording that is being written
constexpr int kGiveUpMs = 4000;      // on the thread at the end
}  // namespace

float Waveforms::Shape::peak(std::int64_t start, std::int64_t end) const {
  const juce::ScopedLock lock(lock_);
  const auto size = static_cast<std::int64_t>(fine_.size());
  auto i = std::clamp<std::int64_t>(start / kStep, 0, size);
  const auto last = std::clamp<std::int64_t>((end + kStep - 1) / kStep, 0, size);
  if (end <= 0) return 0.0f;
  float most = 0.0f;
  while (i < last) {
    if (i % kCoarse == 0 && i + kCoarse <= last) {
      most = std::max(most, coarse_[static_cast<std::size_t>(i / kCoarse)]);
      i += kCoarse;
    } else {
      most = std::max(most, fine_[static_cast<std::size_t>(i++)]);
    }
  }
  return most;
}

void Waveforms::Shape::add(const std::vector<float>& peaks, std::int64_t length) {
  const juce::ScopedLock lock(lock_);
  for (const float p : peaks) {
    if (fine_.size() % kCoarse == 0) coarse_.push_back(0.0f);
    coarse_.back() = std::max(coarse_.back(), p);
    fine_.push_back(p);
  }
  length_.store(length);
}

Waveforms::Waveforms() : juce::Thread("Waveforms") {}

Waveforms::~Waveforms() {
  onRead = nullptr;
  cancelPendingUpdate();
  stopThread(kGiveUpMs);
}

std::shared_ptr<const Waveforms::Shape> Waveforms::get(const juce::File& file, bool growing) {
  const juce::ScopedLock lock(lock_);
  auto& shape = shapes_[file.getFullPathName()];
  const bool fresh = shape == nullptr;
  if (fresh) shape = std::make_shared<Shape>();
  // One that has stopped growing is read once more, to its end.
  if (shape->growing_.exchange(growing) != growing) shape->whole_.store(false);
  if (fresh || !shape->isWhole()) {
    if (!isThreadRunning()) startThread(juce::Thread::Priority::low);
    notify();
  }
  return shape;
}

void Waveforms::keepOnly(const juce::Array<juce::File>& keep) {
  juce::StringArray names;
  for (const auto& f : keep) names.add(f.getFullPathName());
  const juce::ScopedLock lock(lock_);
  std::erase_if(shapes_, [&](const auto& entry) { return !names.contains(entry.first); });
}

void Waveforms::run() {
  while (!threadShouldExit()) {
    std::vector<std::pair<juce::File, std::shared_ptr<Shape>>> open;
    {
      const juce::ScopedLock lock(lock_);
      for (const auto& [path, shape] : shapes_)
        if (!shape->isWhole()) open.emplace_back(juce::File(path), shape);
    }
    bool growing = false;
    for (auto& [file, shape] : open) {
      if (threadShouldExit()) return;
      const bool still = shape->growing_.load();
      growing |= still;
      if (read(file, *shape)) triggerAsyncUpdate();
      if (!still && !shape->growing_.load()) shape->whole_.store(true);
    }
    wait(open.empty() ? -1 : growing ? kLookAgainMs : 0);
  }
}

bool Waveforms::read(const juce::File& file, Shape& shape) {
  juce::WavAudioFormat wav;
  std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
  if (reader == nullptr) return false;
  const int channels = static_cast<int>(reader->numChannels);
  juce::AudioBuffer<float> buffer(channels, kChunk);
  std::vector<float> peaks;
  bool any = false;
  while (!threadShouldExit()) {
    const auto from = shape.length();
    // Whole peaks only, until the file has ended.
    auto n = std::min<std::int64_t>(kChunk, reader->lengthInSamples - from);
    if (shape.growing_.load()) n -= n % kStep;
    if (n <= 0 || from % kStep != 0) break;
    if (!reader->read(&buffer, 0, static_cast<int>(n), from, true, true)) break;
    peaks.clear();
    for (int i = 0; i < n; i += kStep)
      peaks.push_back(buffer.getMagnitude(i, static_cast<int>(std::min<std::int64_t>(kStep, n - i))));
    shape.add(peaks, from + n);
    any = true;
    triggerAsyncUpdate();
  }
  return any;
}

}  // namespace t3k::ui::track
