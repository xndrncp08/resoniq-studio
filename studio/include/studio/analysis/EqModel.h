// The chain's six-band block EQ as plain numbers: same bands, limits and RBJ
// curves as the plugin's BlockEq, so a suggestion made here sounds as
// predicted there. Keep the two in step.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace resoniq {

struct EqBand {
  enum class Type { lowCut, lowShelf, bell, highShelf, highCut };  // BlockEq::BandType, same order
  Type type{Type::bell};
  float hz{1000.0f}, gainDb{0.0f}, q{1.0f};

  static constexpr float kMinHz = 20.0f, kMaxHz = 20000.0f, kMaxGainDb = 15.0f, kMinQ = 0.1f, kMaxQ = 10.0f;
  bool isCut() const noexcept { return type == Type::lowCut || type == Type::highCut; }
  bool isActive() const noexcept { return isCut() || std::abs(gainDb) >= 0.05f; }
};

// The first band is a low shelf or low cut, the last a high shelf or high
// cut, the rest are bells.
using EqBands = std::array<EqBand, 6>;

inline EqBands defaultEq() noexcept {
  using T = EqBand::Type;
  return {{{T::lowShelf, 100.0f, 0.0f, 0.71f}, {T::bell, 250.0f, 0.0f, 1.0f}, {T::bell, 650.0f, 0.0f, 1.0f},
           {T::bell, 1600.0f, 0.0f, 1.0f}, {T::bell, 3500.0f, 0.0f, 1.4f}, {T::highShelf, 8000.0f, 0.0f, 0.71f}}};
}

struct EqFilter {
  double b0{1.0}, b1{0.0}, b2{0.0}, a1{0.0}, a2{0.0};

  EqFilter() = default;
  EqFilter(const EqBand& band, double sampleRate) noexcept {
    const double hz = std::clamp<double>(band.hz, EqBand::kMinHz, std::min<double>(EqBand::kMaxHz, sampleRate * 0.49));
    const double w = juce::MathConstants<double>::twoPi * hz / sampleRate, cs = std::cos(w);
    const double a = std::pow(10.0, band.gainDb / 40.0), alpha = std::sin(w) / (2.0 * band.q);
    const double slope = 2.0 * std::sqrt(a) * alpha;
    double a0 = 1.0;
    switch (band.type) {
      case EqBand::Type::lowCut:
      case EqBand::Type::highCut: {
        const double side = band.type == EqBand::Type::lowCut ? 1.0 : -1.0;
        b0 = b2 = (1.0 + side * cs) * 0.5;
        b1 = -side * (1.0 + side * cs);
        a0 = 1.0 + alpha; a1 = -2.0 * cs; a2 = 1.0 - alpha;
        break;
      }
      case EqBand::Type::bell:
        b0 = 1.0 + alpha * a; b1 = -2.0 * cs; b2 = 1.0 - alpha * a;
        a0 = 1.0 + alpha / a; a1 = -2.0 * cs; a2 = 1.0 - alpha / a;
        break;
      case EqBand::Type::lowShelf:
      case EqBand::Type::highShelf: {
        // The high shelf is the low shelf mirrored about its frequency.
        const double side = band.type == EqBand::Type::lowShelf ? 1.0 : -1.0, c = side * cs;
        b0 = a * ((a + 1.0) - (a - 1.0) * c + slope);
        b1 = side * 2.0 * a * ((a - 1.0) - (a + 1.0) * c);
        b2 = a * ((a + 1.0) - (a - 1.0) * c - slope);
        a0 = (a + 1.0) + (a - 1.0) * c + slope;
        a1 = side * -2.0 * ((a - 1.0) + (a + 1.0) * c);
        a2 = (a + 1.0) + (a - 1.0) * c - slope;
        break;
      }
    }
    b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
  }

  double gainDb(double hz, double sampleRate) const noexcept {
    const double s = std::sin(juce::MathConstants<double>::pi * std::min(hz / sampleRate, 0.5)), p = s * s;
    const auto square = [p](double c0, double c1, double c2) {
      return (c0 + c1 + c2) * (c0 + c1 + c2) - 4.0 * (c0 * c1 + 4.0 * c0 * c2 + c1 * c2) * p + 16.0 * c0 * c2 * p * p;
    };
    return 10.0 * std::log10(std::max(1e-20, square(b0, b1, b2)) / std::max(1e-20, square(1.0, a1, a2)));
  }
};

inline double eqGainDb(const EqBands& bands, double hz, double sampleRate) noexcept {
  double sum = 0.0;
  for (const auto& band : bands)
    if (band.isActive()) sum += EqFilter(band, sampleRate).gainDb(hz, sampleRate);
  return sum;
}

inline void applyEq(const EqBands& bands, juce::AudioBuffer<float>& audio, double sampleRate) noexcept {
  for (const auto& band : bands) {
    if (!band.isActive()) continue;
    const EqFilter f(band, sampleRate);
    for (int c = 0; c < audio.getNumChannels(); ++c) {
      double z1 = 0.0, z2 = 0.0;
      float* data = audio.getWritePointer(c);
      for (int i = 0; i < audio.getNumSamples(); ++i) {
        const double x = data[i], y = f.b0 * x + z1;
        z1 = f.b1 * x - f.a1 * y + z2;
        z2 = f.b2 * x - f.a2 * y;
        data[i] = static_cast<float>(y);
      }
    }
  }
}

}  // namespace resoniq
