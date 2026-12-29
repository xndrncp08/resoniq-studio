// Loudness (ITU-R BS.1770-4) and true peak. Both keep fixed-size state, so
// process() may run on the audio thread. Read results on the thread that
// calls process().
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace resoniq {

class LoudnessMeter {
public:
  void prepare(double sampleRate) noexcept {
    const double pi = 3.14159265358979323846;
    // The standard's two filters, rebuilt for any rate from the analogue
    // values behind its 48 kHz table. First the head's high shelf.
    double k = std::tan(pi * 1681.974450955533 / sampleRate);
    double q = 0.7071752369554196;
    const double vh = std::pow(10.0, 3.999843853973347 / 20.0), vb = std::pow(vh, 0.4996667741545416);
    double a0 = 1.0 + k / q + k * k;
    shelf = {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
             2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    // Then the low cut.
    k = std::tan(pi * 38.13547087602444 / sampleRate);
    q = 0.5003270373238773;
    a0 = 1.0 + k / q + k * k;
    lowCut = {1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    stepLength = std::max(1, static_cast<int>(std::lround(sampleRate / 10.0)));
    reset();
  }

  void reset() noexcept {
    state = {};
    steps = {};
    bins = {};
    sum = 0.0;
    inStep = stepsSeen = 0;
  }

  // Audio thread. One or two channels; more are ignored. A NaN counts as
  // silence: let in, it would stay in the filters for good.
  void process(const float* const* channels, int numChannels, int numSamples) noexcept {
    for (int i = 0; i < numSamples; ++i) {
      for (int c = 0; c < std::min(numChannels, 2); ++c) {
        auto& z = state[static_cast<std::size_t>(c)];
        const double x = std::isfinite(channels[c][i]) ? channels[c][i] : 0.0;
        const double y = lowCut.run(shelf.run(x, z[0]), z[1]);
        sum += y * y;
      }
      if (++inStep == stepLength) endStep();
    }
  }

  // LUFS. Empty until enough audio has passed, or when it is below -70 LUFS,
  // where the standard stops counting.
  std::optional<float> momentary() const noexcept { return over(4); }   // 400 ms
  std::optional<float> shortTerm() const noexcept { return over(30); }  // 3 s
  std::optional<float> integrated() const noexcept {
    // Blocks at or under -70 LUFS never reach the bins (absolute gate). The
    // relative gate then drops what is 10 LU under the mean of the rest.
    const double ungated = meanFrom(0);
    if (ungated <= 0.0) return {};
    return static_cast<float>(toLufs(meanFrom(binOf(toLufs(ungated) - 10.0) + 1)));
  }

private:
  struct Filter {
    double b0{}, b1{}, b2{}, a1{}, a2{};
    double run(double x, std::array<double, 2>& z) const noexcept {
      const double y = b0 * x + z[0];
      z[0] = b1 * x - a1 * y + z[1];
      z[1] = b2 * x - a2 * y;
      return y;
    }
  };
  struct Bin {
    double energy{0.0};
    long long blocks{0};
  };
  static constexpr double kGate = -70.0;
  // Integrated loudness keeps a histogram, so an evening's playing costs no
  // more memory than a bar. The bin width only blurs where the relative gate
  // falls: the energies themselves are exact.
  static constexpr double kBinLu = 0.05;
  static constexpr int kNumBins = 2000;  // up to +30 LUFS

  static double toLufs(double energy) noexcept { return -0.691 + 10.0 * std::log10(energy); }
  static int binOf(double lufs) noexcept {
    return std::clamp(static_cast<int>(std::floor((lufs - kGate) / kBinLu)), -1, kNumBins - 1);
  }

  double windowEnergy(int numSteps) const noexcept {
    double total = 0.0;
    for (int i = 1; i <= numSteps; ++i)
      total += steps[static_cast<std::size_t>((stepsSeen - i) % static_cast<int>(steps.size()))];
    return total / (static_cast<double>(stepLength) * numSteps);
  }
  std::optional<float> over(int numSteps) const noexcept {
    if (stepsSeen < numSteps) return {};
    const double energy = windowEnergy(numSteps);
    if (energy <= 0.0 || toLufs(energy) < kGate) return {};
    return static_cast<float>(toLufs(energy));
  }
  double meanFrom(int firstBin) const noexcept {
    double energy = 0.0;
    long long blocks = 0;
    for (auto i = static_cast<std::size_t>(std::max(0, firstBin)); i < bins.size(); ++i) {
      energy += bins[i].energy;
      blocks += bins[i].blocks;
    }
    return blocks > 0 ? energy / static_cast<double>(blocks) : 0.0;
  }
  void endStep() noexcept {
    steps[static_cast<std::size_t>(stepsSeen % static_cast<int>(steps.size()))] = sum;
    // Wraps before the int does, on a multiple of the ring's length.
    if (++stepsSeen == 1'000'000'020) stepsSeen = 60;
    sum = 0.0;
    inStep = 0;
    if (stepsSeen < 4) return;
    const double energy = windowEnergy(4);  // 400 ms blocks, 75% overlap
    if (energy <= 0.0 || toLufs(energy) <= kGate) return;
    auto& bin = bins[static_cast<std::size_t>(std::max(0, binOf(toLufs(energy))))];
    bin.energy += energy;
    ++bin.blocks;
  }

  Filter shelf, lowCut;
  std::array<std::array<std::array<double, 2>, 2>, 2> state{};
  std::array<double, 30> steps{};  // energy of each 100 ms step
  std::array<Bin, kNumBins> bins{};
  double sum{0.0};
  int stepLength{4800}, inStep{0}, stepsSeen{0};
};

// The peak between samples, found by 4x oversampling as BS.1770 describes.
class TruePeak {
public:
  TruePeak() noexcept {
    // Windowed sinc. Phase 0 is the sample itself.
    const double pi = 3.14159265358979323846;
    for (int phase = 1; phase < 4; ++phase) {
      double total = 0.0;
      for (int t = 0; t < kTaps; ++t) {
        const double x = t - (kTaps / 2 - 1) - phase / 4.0;
        const double window = 0.5 + 0.5 * std::cos(pi * x / (kTaps / 2.0));
        const double tap = std::sin(pi * x) / (pi * x) * window;
        taps[static_cast<std::size_t>(phase - 1)][static_cast<std::size_t>(t)] = static_cast<float>(tap);
        total += tap;
      }
      for (auto& tap : taps[static_cast<std::size_t>(phase - 1)]) tap /= static_cast<float>(total);
    }
  }
  void reset() noexcept { history = {}; write = 0; }

  // Audio thread. Returns the highest level in this stretch of one channel,
  // as a gain (1 = 0 dBTP).
  float process(const float* in, int numSamples) noexcept {
    float peak = 0.0f;
    for (int i = 0; i < numSamples; ++i) {
      // Kept twice, so the filter always reads one unbroken run.
      history[static_cast<std::size_t>(write)] = history[static_cast<std::size_t>(write + kTaps)] = in[i];
      write = (write + 1) % kTaps;
      const float* oldest = history.data() + write;
      peak = std::max(peak, std::abs(oldest[kTaps / 2]));
      for (const auto& phase : taps) {
        float y = 0.0f;
        // Filters run oldest first, so tap t sits kTaps - 1 - t samples back.
        for (int t = 0; t < kTaps; ++t) y += phase[static_cast<std::size_t>(t)] * oldest[t];
        peak = std::max(peak, std::abs(y));
      }
    }
    return peak;
  }

private:
  static constexpr int kTaps = 32;
  std::array<std::array<float, kTaps>, 3> taps{};
  std::array<float, 2 * kTaps> history{};
  int write{0};
};

}  // namespace resoniq
