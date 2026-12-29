// How sound leaves the audio thread to be analysed: a lock-free ring that
// one audio thread fills and one other thread empties. It carries the point
// being watched and, sample for sample beside it, an optional second point.
#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace resoniq {

class AudioTap {
public:
  static constexpr int kChannels = 4;  // left, right, reference left, reference right

  // Audio stopped, nobody reading.
  void prepare(int capacity) {
    fifo.setTotalSize(capacity + 1);
    for (auto& c : ring) c.assign(static_cast<std::size_t>(capacity + 1), 0.0f);
    referenceLength = 0;
    lost.store(0);
  }

  void setEnabled(bool on) noexcept { enabled.store(on, std::memory_order_relaxed); }
  bool isEnabled() const noexcept { return enabled.load(std::memory_order_relaxed); }

  // Audio thread. Optional, and before push() in the same callback: the
  // point to compare against, such as the input of a block.
  void pushReference(const float* const* in, int numChannels, int numSamples) noexcept {
    referenceLength = isEnabled() && write(in, numChannels, numSamples, 2) ? numSamples : 0;
  }

  // Audio thread. A mono signal is passed as one channel.
  void push(const float* const* in, int numChannels, int numSamples) noexcept {
    const int reference = std::exchange(referenceLength, 0);
    if (!isEnabled() || numSamples <= 0) return;
    if (!write(in, numChannels, numSamples, 0)) {
      lost.fetch_add(numSamples, std::memory_order_relaxed);
      return;
    }
    if (reference != numSamples) write(nullptr, 0, numSamples, 2);
    channelCount.store(numChannels > 1 ? 2 : 1, std::memory_order_relaxed);
    referenced.store(reference == numSamples, std::memory_order_relaxed);
    fifo.finishedWrite(numSamples);
  }

  // The reading thread. Fills up to `max` samples of each channel.
  int read(float* const* out, int max) noexcept {
    int start1, size1, start2, size2;
    fifo.prepareToRead(max, start1, size1, start2, size2);
    for (std::size_t c = 0; c < ring.size(); ++c) {
      std::copy_n(ring[c].data() + start1, size1, out[c]);
      std::copy_n(ring[c].data() + start2, size2, out[c] + size1);
    }
    fifo.finishedRead(size1 + size2);
    return size1 + size2;
  }

  int channels() const noexcept { return channelCount.load(std::memory_order_relaxed); }
  bool hasReference() const noexcept { return referenced.load(std::memory_order_relaxed); }
  // Samples thrown away because nobody read in time.
  std::int64_t dropped() const noexcept { return lost.load(std::memory_order_relaxed); }

private:
  // Whole callbacks or nothing, so the two points never slip apart.
  bool write(const float* const* in, int numChannels, int n, std::size_t first) noexcept {
    int start1, size1, start2, size2;
    fifo.prepareToWrite(n, start1, size1, start2, size2);
    if (size1 + size2 < n) return false;
    for (std::size_t c = 0; c < 2; ++c) {
      auto* to = ring[first + c].data();
      if (numChannels < 1) {
        std::fill_n(to + start1, size1, 0.0f);
        std::fill_n(to + start2, size2, 0.0f);
      } else {
        const float* from = in[numChannels > 1 ? c : 0];
        std::copy_n(from, size1, to + start1);
        std::copy_n(from + size1, size2, to + start2);
      }
    }
    return true;
  }

  juce::AbstractFifo fifo{1};
  std::array<std::vector<float>, kChannels> ring;
  std::atomic<bool> enabled{false}, referenced{false};
  std::atomic<int> channelCount{1};
  std::atomic<std::int64_t> lost{0};
  int referenceLength{0};  // audio thread
};

}  // namespace resoniq
