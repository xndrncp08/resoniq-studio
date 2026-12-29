// Real-time measurement of one point in the chain, or of two at once. The
// audio thread only copies samples; update() does the work on one other
// thread, usually the interface timer.
#pragma once

#include "studio/analysis/AudioTap.h"
#include "studio/analysis/Loudness.h"
#include "studio/analysis/Spectrum.h"

#include <cstdint>
#include <optional>

namespace resoniq {

class Microscope {
public:
  static constexpr int kBins = 240;       // log spaced, 20 Hz to 20 kHz
  static constexpr int kTracePoints = 512;
  static double binHz(int bin) noexcept { return 20.0 * std::pow(1000.0, bin / (kBins - 1.0)); }

  // Levels are dBFS with a full-scale sine peaking at 0. Anything that cannot
  // be measured right now is empty, never zero.
  struct Reading {
    bool hasSignal{false};  // false: silent, only DC, or not enough audio yet
    std::array<float, kBins> spectrumDb, peakHoldDb;

    // Against the reference point: how much each frequency was raised or cut.
    std::array<std::optional<float>, kBins> transferDb;

    std::optional<Harmonics> harmonics;  // while one steady note sounds
    std::optional<float> noiseFloorDb;   // broadband RMS, see noisePower()

    // Over the last 400 ms, both channels together, with DC taken out of RMS.
    std::optional<float> rmsDb, peakDb, truePeakDb, crestDb;
    float dcOffset{0.0f};                // the larger of the channels, as a gain
    std::optional<float> maxTruePeakDb;  // since reset

    std::optional<float> momentaryLufs, shortTermLufs, integratedLufs;
    // How far the loud parts stand above the quiet ones: 95th against 10th
    // percentile of the 100 ms RMS levels over the last 10 s, silence left out.
    std::optional<float> dynamicRangeDb;

    // Stereo signals only.
    std::optional<float> correlation;  // -1 opposite, 0 unrelated, 1 the same
    std::optional<float> width;        // share of the energy in the side signal: 0 mono, 0.5 unrelated
    std::optional<float> balanceDb;    // right against left
    struct Point { float side{0.0f}, mid{0.0f}; };
    std::array<Point, kTracePoints> trace{};  // goniometer, oldest first

    std::int64_t droppedSamples{0};   // nobody called update() in time
    std::int64_t invalidSamples{0};   // NaN or infinity, read as silence
  };

  // Audio stopped and no update() running.
  void prepare(double sampleRate);

  // Any thread. Turning it on starts from a clean slate.
  void setEnabled(bool on) noexcept;
  bool isEnabled() const noexcept { return tap.isEnabled(); }
  void resetHolds() noexcept { resetRequested.store(true); }  // peaks and integrated loudness

  // Audio thread. pushReference() first when comparing two points.
  void pushReference(const float* const* in, int numChannels, int numSamples) noexcept {
    tap.pushReference(in, numChannels, numSamples);
  }
  void push(const float* const* in, int numChannels, int numSamples) noexcept {
    tap.push(in, numChannels, numSamples);
  }

  // The one analysing thread. True when the reading changed.
  bool update();
  const Reading& reading() const noexcept { return now; }

private:
  struct Step {  // 100 ms
    std::array<double, 2> square{}, sum{};
    double cross{0.0};
    float peak{0.0f}, truePeak{0.0f};
  };

  void clear();
  void clearHolds();
  void consume(int numSamples);
  void analyse();
  void measureLevels();
  void toDisplay(const std::vector<float>& power, std::array<float, kBins>& out) const;
  std::size_t stepAt(int back) const noexcept { return static_cast<std::size_t>((stepsSeen - back) % kSteps); }

  static constexpr int kSteps = 100;  // 10 s

  AudioTap tap;
  std::atomic<bool> restart{false}, resetRequested{false};

  double sampleRate{48000.0};
  int hop{1024}, waiting{0};  // samples gathered towards the next hop
  std::int64_t seen{0};
  std::unique_ptr<PowerSpectrum> spectrum;
  std::array<std::vector<float>, AudioTap::kChannels> history;
  std::vector<float> frame, scratch, smoothed, smoothedReference, held, quiet;
  bool averaging{false}, comparing{false};
  double noise{0.0};
  struct Range { int first, last; float mix; };  // display bin to FFT bins
  std::array<Range, kBins> ranges{};

  LoudnessMeter loudness;
  std::array<TruePeak, 2> truePeak;
  std::array<Step, kSteps> steps{};
  Step step;
  int stepLength{4800}, inStep{0}, stepsSeen{0}, channels{1};
  float maxTruePeak{0.0f};
  Reading now;
};

}  // namespace resoniq
