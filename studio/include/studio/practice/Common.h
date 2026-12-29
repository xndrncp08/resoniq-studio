// Small pieces the practice tools share.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>

namespace resoniq::practice {

// Clamps, and turns NaN into the lower bound (std::clamp lets it through).
template <typename T>
T bounded(T v, T lo, T hi) noexcept { return v >= lo ? std::min(v, hi) : lo; }

// Audio we did not make ourselves: never NaN, never large enough to overflow.
inline float safeSample(float v) noexcept { return std::isfinite(v) ? bounded(v, -8.0f, 8.0f) : 0.0f; }

inline std::int64_t floorDiv(std::int64_t a, std::int64_t b) noexcept { return a / b - (a % b < 0 ? 1 : 0); }
inline std::int64_t floorMod(std::int64_t a, std::int64_t b) noexcept { return a - floorDiv(a, b) * b; }

// The sample of line n in a grid `step` samples apart. Always worked out from
// n, never by adding up, so nothing drifts and the block size cannot matter.
inline std::int64_t gridSample(std::int64_t n, double step) noexcept { return std::llround(static_cast<double>(n) * step); }

// The first line at or after a sample.
inline std::int64_t gridLineFrom(std::int64_t sample, double step) noexcept {
  auto n = static_cast<std::int64_t>(std::floor(static_cast<double>(sample) / step)) - 1;
  while (gridSample(n, step) < sample) ++n;
  return n;
}

// S-curve from 0 to 1. fadeCurve(x) + fadeCurve(1 - x) == 1.
inline float fadeCurve(float x) noexcept { return x * x * (3.0f - 2.0f * x); }

constexpr double kFadeSeconds = 0.005;
inline int fadeLength(double sampleRate) noexcept { return std::max(16, static_cast<int>(sampleRate * kFadeSeconds)); }

// A gain that glides to its target over about 20 ms.
struct Glide {
  float value{1.0f};
  float next(float target, float rate) noexcept {
    value += (target - value) * rate;
    if (std::abs(target - value) < 1.0e-5f) value = target;
    return value;
  }
  static float rateFor(double sampleRate) noexcept { return static_cast<float>(1.0 - std::exp(-1.0 / (0.005 * sampleRate))); }
};

// Left and right gains for pan -1..1. Constant power, 1 in the centre.
struct Pan {
  float left, right;
  explicit Pan(float pan) noexcept {
    const float angle = (bounded(pan, -1.0f, 1.0f) + 1.0f) * 0.78539816f;
    left = 1.41421356f * std::cos(angle);
    right = 1.41421356f * std::sin(angle);
  }
};

// Adds one stereo sample: channels 1 and 2, or the average on a mono output.
inline void addFrame(float* const* out, int numChannels, int i, float left, float right) noexcept {
  if (numChannels >= 2) {
    out[0][i] += left;
    out[1][i] += right;
  } else if (numChannels == 1) {
    out[0][i] += 0.5f * (left + right);
  }
}

// Hands whole objects to the audio thread and takes the old ones back, so they
// are only ever freed on the message thread.
template <typename T>
class Handoff {
public:
  Handoff() = default;
  Handoff(const Handoff&) = delete;
  ~Handoff() { delete incoming.load(); delete outgoing.load(); delete current; }

  // Message thread.
  void send(std::unique_ptr<const T> next) {
    delete outgoing.exchange(nullptr);
    delete incoming.exchange(next.release());
  }
  // Audio thread. The newest object, or nullptr before the first.
  const T* receive() noexcept {
    // While the last one waits to be collected there is no room to return another.
    if (outgoing.load() == nullptr)
      if (const auto* next = incoming.exchange(nullptr)) {
        outgoing.store(current);
        current = next;
      }
    return current;
  }

private:
  std::atomic<const T*> incoming{nullptr}, outgoing{nullptr};
  const T* current{nullptr};  // audio thread
};

}  // namespace resoniq::practice
