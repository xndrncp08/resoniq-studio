// Integrated loudness of a whole piece of audio, ITU-R BS.1770: K-weighting,
// 400 ms blocks overlapping by three quarters, gated at -70 LUFS and then at
// 10 LU below the mean of what is left. Keeps every block, so the gates are
// exact; for files, not for the audio thread.
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace resoniq::rec {

class IntegratedLoudness {
public:
  explicit IntegratedLoudness(double sampleRate) : stepLength(std::max(1, static_cast<int>(std::lround(sampleRate / 10.0)))) {
    // The standard gives its filters as a table for 48 kHz. These are the
    // analogue values behind it, which give that same table at 48 kHz.
    const double pi = 3.14159265358979323846;
    double k = std::tan(pi * 1681.974450955533 / sampleRate), q = 0.7071752369554196;
    const double high = std::pow(10.0, 3.999843853973347 / 20.0), band = std::pow(high, 0.4996667741545416);
    double a0 = 1.0 + k / q + k * k;
    shelf = {(high + band * k / q + k * k) / a0, 2.0 * (k * k - high) / a0, (high - band * k / q + k * k) / a0,
             2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    q = 0.5003270373238773;
    const auto scale = [&](double rate) {
      k = std::tan(pi * 38.13547087602444 / rate);
      return a0 = 1.0 + k / q + k * k;
    };
    // The table's low cut is not scaled to unity, and the standard's -0.691
    // counts on that. Other rates get the same gain, or they read low.
    const double table = scale(48000.0), b = table / scale(sampleRate);
    lowCut = {b, -2.0 * b, b, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
  }

  void add(const float* left, const float* right, int numSamples) {
    for (int i = 0; i < numSamples; ++i) {
      const double l = lowCut.run(shelf.run(left[i], state[0][0]), state[0][1]);
      const double r = lowCut.run(shelf.run(right[i], state[1][0]), state[1][1]);
      sum += l * l + r * r;
      if (++inStep < stepLength) continue;
      steps.push_back(sum / stepLength);
      sum = 0.0;
      inStep = 0;
    }
  }

  // Empty for silence, or for less than 400 ms.
  std::optional<double> lufs() const {
    std::vector<double> blocks;
    for (std::size_t i = 3; i < steps.size(); ++i) blocks.push_back((steps[i - 3] + steps[i - 2] + steps[i - 1] + steps[i]) / 4.0);
    const auto absolute = meanAbove(blocks, energyOf(-70.0));
    return absolute > 0.0 ? std::optional(loudnessOf(meanAbove(blocks, std::max(energyOf(-70.0), absolute * 0.1)))) : std::nullopt;
  }

private:
  struct Filter {
    double b0{}, b1{}, b2{}, a1{}, a2{};
    double run(double x, double (&z)[2]) const {
      const double y = b0 * x + z[0];
      z[0] = b1 * x - a1 * y + z[1];
      z[1] = b2 * x - a2 * y;
      return y;
    }
  };
  static double loudnessOf(double energy) { return -0.691 + 10.0 * std::log10(energy); }
  static double energyOf(double lufs) { return std::pow(10.0, (lufs + 0.691) / 10.0); }
  static double meanAbove(const std::vector<double>& blocks, double gate) {
    double total = 0.0;
    int count = 0;
    for (const double b : blocks)
      if (b > gate) {
        total += b;
        ++count;
      }
    return count > 0 ? total / count : 0.0;
  }

  Filter shelf, lowCut;
  double state[2][2][2]{};
  std::vector<double> steps;  // mean energy of each 100 ms
  double sum{0.0};
  int stepLength, inStep{0};
};

}  // namespace resoniq::rec
