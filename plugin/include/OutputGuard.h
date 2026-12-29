#pragma once
// The last thing between the engine and the speakers.
//
//  - Start: after every prepare the output stays silent until the engine has
//    settled (gain ramps, DC blocker, models still being rebuilt), then ramps
//    in. Offline renders open at once: a bounce must keep its first samples.
//  - Non-finite samples: the block is replaced with silence and the output
//    ramps back in.
//  - Runaway level: +40 dBFS RMS, a hundred times full scale, held for a
//    tenth of a second or so, ramps to silence and stays there until clear().
//    No lower, because a working rig can get close: a capture labelled 50 dB
//    too quiet is normalized to +37 (NamNormalizeTest.GainIsNotLimited).
//
// While open, the samples are only read, so a normal signal passes bit for bit
// however hot it is.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

/** Sum of squares; not finite when any sample is not (or is beyond 1e19). */
inline float sumOfSquares(const float* x, int numSamples) noexcept {
  float lanes[4] = {};
  int i = 0;
  for (; i + 4 <= numSamples; i += 4)
    for (int k = 0; k < 4; ++k)
      lanes[k] += x[i + k] * x[i + k];
  for (; i < numSamples; ++i)
    lanes[0] += x[i] * x[i];
  return lanes[0] + lanes[1] + lanes[2] + lanes[3];
}

template <typename Channels>
inline bool allFinite(const Channels& channels, int numChannels, int numSamples) noexcept {
  for (int ch = 0; ch < numChannels; ++ch)
    if (!std::isfinite(sumOfSquares(channels[ch], numSamples)))
      return false;
  return true;
}

class OutputGuard {
public:
  static constexpr float kRunawayMeanSquare = 1.0e4f;
  static constexpr double kSettleSeconds = 0.05;       // the engine's own gain ramps
  static constexpr double kMaxWaitSeconds = 2.0;       // for models, as after a restore
  static constexpr double kRampSeconds = 0.025;

  /** While no callback runs. */
  void prepare(double sampleRate, bool openAtOnce) noexcept {
    rate = sampleRate;
    level = 0.0f;
    faulty = false;
    shut();
    if (openAtOnce && !runaway.load()) {
      settleLeft = 0;
      gain = 1.0f;
    }
  }

  /** The output is still waiting for the engine to settle. */
  bool isStarting() const noexcept { return settleLeft > 0; }

  /** Fully shut, for whichever reason. Audio thread. */
  bool isSilent() const noexcept { return gain == 0.0f; }

  /** Something upstream (the input, a chain block) made a non-finite sample
      this callback and dealt with it. Any audio thread. */
  void reportFault() noexcept { upstreamFault.store(true, std::memory_order_relaxed); }

  /** Audio thread. `ready`: the chain ran and waits for no model. Returns
      false when the block was not finite and has been silenced. */
  bool process(float* const* channels, int numChannels, int numSamples, bool ready) noexcept {
    float loudest = 0.0f;
    bool finite = true;
    for (int ch = 0; ch < numChannels; ++ch) {
      const float sum = sumOfSquares(channels[ch], numSamples);
      finite = finite && std::isfinite(sum);
      loudest = std::max(loudest, sum);
    }
    const bool fault = upstreamFault.exchange(false, std::memory_order_relaxed) || !finite;
    if (fault && !faulty)
      nonFiniteEvents.fetch_add(1, std::memory_order_relaxed);
    faulty = fault;
    if (!finite) {
      silence(channels, numChannels, numSamples);
      gain = 0.0f;
      return false;
    }

    if (clearRequested.exchange(false, std::memory_order_acq_rel)) {
      runaway.store(false, std::memory_order_release);
      level = 0.0f;
      shut();
    }
    if (!runaway.load(std::memory_order_relaxed)) {
      // Capped, so one enormous click cannot pass for a sustained level.
      const float now = std::min(loudest / static_cast<float>(numSamples), 4.0f * kRunawayMeanSquare);
      level += (now - level) * static_cast<float>(std::min(1.0, numSamples / (0.3 * rate)));
      if (level > kRunawayMeanSquare) {
        runaway.store(true, std::memory_order_release);
        runawayEvents.fetch_add(1, std::memory_order_relaxed);
      }
    }

    if (settleLeft > 0) {
      waitLeft -= numSamples;
      if (ready || waitLeft <= 0)
        settleLeft -= numSamples;
      silence(channels, numChannels, numSamples);
      return true;
    }
    const float target = runaway.load(std::memory_order_relaxed) ? 0.0f : 1.0f;
    if (gain == target) {
      if (target == 0.0f)
        silence(channels, numChannels, numSamples);
      return true;
    }
    const float step = static_cast<float>((target > gain ? 1.0 : -1.0) / (kRampSeconds * rate));
    for (int i = 0; i < numSamples; ++i) {
      gain = std::clamp(gain + step, 0.0f, 1.0f);
      for (int ch = 0; ch < numChannels; ++ch)
        channels[ch][i] *= gain;
    }
    return true;
  }

  /** Muted for a runaway level until clear(). Any thread. */
  bool isRunaway() const noexcept { return runaway.load(std::memory_order_acquire); }
  void clear() noexcept { clearRequested.store(true, std::memory_order_release); }
  uint32_t getRunawayEvents() const noexcept { return runawayEvents.load(); }
  uint32_t getNonFiniteEvents() const noexcept { return nonFiniteEvents.load(); }

private:
  void shut() noexcept {
    gain = 0.0f;
    settleLeft = static_cast<int>(kSettleSeconds * rate);
    waitLeft = static_cast<int>(kMaxWaitSeconds * rate);
  }
  static void silence(float* const* channels, int numChannels, int numSamples) noexcept {
    for (int ch = 0; ch < numChannels; ++ch)
      std::fill_n(channels[ch], numSamples, 0.0f);
  }

  double rate = 48000.0;
  float gain = 0.0f;
  float level = 0.0f;  // mean square of the louder channel, smoothed
  int settleLeft = 0, waitLeft = 0;
  bool faulty = false;
  std::atomic<bool> runaway{false}, clearRequested{false}, upstreamFault{false};
  std::atomic<uint32_t> runawayEvents{0}, nonFiniteEvents{0};
};
