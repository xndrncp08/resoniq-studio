#pragma once
// Always-on load metering behind getPerformanceMetrics(): what each block and
// the whole callback cost, cheap enough to never switch off (two clock reads
// per block, no locks, no allocation). StageProfiler is the opt-in trace for
// developers; this is the live readout.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

/** Callback time, smoothed and peak, in microseconds and as a share of the
    buffer's own duration. One writer at a time, any thread reads. */
class LoadMeter {
public:
  void add(double micros, double budgetMicros) noexcept {
    const auto us = static_cast<float>(micros);
    const auto load = budgetMicros > 0.0 ? static_cast<float>(micros / budgetMicros) : 0.0f;
    // Weighted by duration, so the readout settles equally fast at any buffer size.
    const auto k = static_cast<float>(std::min(1.0, budgetMicros / kSmoothingMicros));
    smoothedUs.store(primed ? smoothedUs.load(kRelaxed) + k * (us - smoothedUs.load(kRelaxed)) : us,
                     kRelaxed);
    smoothedLoad.store(
        primed ? smoothedLoad.load(kRelaxed) + k * (load - smoothedLoad.load(kRelaxed)) : load,
        kRelaxed);
    peakUs.store(std::max(peakUs.load(kRelaxed), us), kRelaxed);
    peakLoad.store(std::max(peakLoad.load(kRelaxed), load), kRelaxed);
    primed = true;
  }

  /** On the writer's thread, or while it cannot run. */
  void reset() noexcept {
    for (auto* value : {&smoothedUs, &peakUs, &smoothedLoad, &peakLoad})
      value->store(0.0f, kRelaxed);
    primed = false;
  }

  float getSmoothedMicros() const noexcept { return smoothedUs.load(kRelaxed); }
  float getPeakMicros() const noexcept { return peakUs.load(kRelaxed); }
  float getSmoothedLoad() const noexcept { return smoothedLoad.load(kRelaxed); }
  float getPeakLoad() const noexcept { return peakLoad.load(kRelaxed); }

private:
  static constexpr auto kRelaxed = std::memory_order_relaxed;
  static constexpr double kSmoothingMicros = 300000.0;

  std::atomic<float> smoothedUs{0.0f}, peakUs{0.0f}, smoothedLoad{0.0f}, peakLoad{0.0f};
  bool primed = false;  // writer only
};

/** Runs `done(micros)` with the time spent in the enclosing scope. */
template <typename Fn>
class ScopedMicros {
public:
  explicit ScopedMicros(Fn&& onDone) noexcept : done(std::forward<Fn>(onDone)) {}
  ~ScopedMicros() {
    done(std::chrono::duration<double, std::micro>(Clock::now() - start).count());
  }
  ScopedMicros(const ScopedMicros&) = delete;
  ScopedMicros& operator=(const ScopedMicros&) = delete;

private:
  using Clock = std::chrono::steady_clock;  // StageProfiler's clock, so the two compare
  Fn done;
  Clock::time_point start = Clock::now();
};

/** One chain block's share of the callback, guarded by chainMutex apart from
    the values it publishes. */
struct BlockLoad {
  LoadMeter time;
  // Chain passes whose post-gain input / final output went over full scale.
  std::atomic<uint32_t> inputClips{0}, outputClips{0};
  // Chain passes silenced for a non-finite sample (see silenceFaultyBlock).
  std::atomic<uint32_t> faults{0};
  // Spent so far in this callback, which can carry several chain passes.
  double pendingMicros = 0.0;

  void countClips(float inputPeak, float outputPeak) noexcept {
    if (inputPeak > 1.0f)
      inputClips.fetch_add(1, std::memory_order_relaxed);
    if (outputPeak > 1.0f)
      outputClips.fetch_add(1, std::memory_order_relaxed);
  }
  void publish(double budgetMicros) noexcept {
    time.add(pendingMicros, budgetMicros);
    pendingMicros = 0.0;
  }
  void reset() noexcept {
    time.reset();
    inputClips.store(0, std::memory_order_relaxed);
    outputClips.store(0, std::memory_order_relaxed);
    faults.store(0, std::memory_order_relaxed);
  }
};

/** The whole callback. The audio thread is the only writer of `time`, so a
    reset from elsewhere is a request it honours at its next callback. */
struct CallbackLoad {
  LoadMeter time;
  std::atomic<uint32_t> callbacks{0}, overBudget{0};
  std::atomic<bool> resetRequested{false};

  void add(double micros, double budgetMicros) noexcept {
    if (resetRequested.exchange(false, std::memory_order_acq_rel))
      reset();
    time.add(micros, budgetMicros);
    callbacks.fetch_add(1, std::memory_order_relaxed);
    if (micros > budgetMicros)
      overBudget.fetch_add(1, std::memory_order_relaxed);
  }
  void reset() noexcept {
    time.reset();
    callbacks.store(0, std::memory_order_relaxed);
    overBudget.store(0, std::memory_order_relaxed);
  }
};
