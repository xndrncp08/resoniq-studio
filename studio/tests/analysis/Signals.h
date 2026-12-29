// Signals with known answers.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
#include <complex>
#include <random>
#include <vector>

namespace signals {

using Samples = std::vector<float>;

inline Samples sine(double hz, double amplitude, double sampleRate, double seconds, double phase = 0.0) {
  Samples out(static_cast<std::size_t>(sampleRate * seconds));
  for (std::size_t i = 0; i < out.size(); ++i)
    out[i] = static_cast<float>(amplitude * std::sin(juce::MathConstants<double>::twoPi * hz * static_cast<double>(i) / sampleRate + phase));
  return out;
}

// Gaussian, so its level is `rms` and its spectrum flat.
inline Samples noise(double rms, double sampleRate, double seconds, unsigned seed = 1) {
  std::mt19937 random(seed);
  std::normal_distribution<double> normal(0.0, rms);
  Samples out(static_cast<std::size_t>(sampleRate * seconds));
  for (auto& x : out) x = static_cast<float>(normal(random));
  return out;
}

inline Samples operator+(Samples a, const Samples& b) {
  for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) a[i] += b[i];
  return a;
}

inline Samples operator*(Samples a, double gain) {
  for (auto& x : a) x *= static_cast<float>(gain);
  return a;
}

inline Samples join(Samples a, const Samples& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

inline Samples silence(double sampleRate, double seconds) {
  return Samples(static_cast<std::size_t>(sampleRate * seconds), 0.0f);
}

inline juce::AudioBuffer<float> buffer(const Samples& left, const Samples& right = {}) {
  juce::AudioBuffer<float> out(right.empty() ? 1 : 2, static_cast<int>(left.size()));
  out.copyFrom(0, 0, left.data(), static_cast<int>(left.size()));
  if (!right.empty()) out.copyFrom(1, 0, right.data(), static_cast<int>(left.size()));
  return out;
}

// A plucked string: 40 partials that die faster the higher they are. `stop`
// damps it dead after that many seconds.
inline Samples pluck(double hz, double amplitude, double sampleRate, double seconds, double stop = 1e9, double stiffness = 0.0) {
  Samples out(static_cast<std::size_t>(sampleRate * seconds));
  for (int n = 1; n <= 40; ++n) {
    const double f = n * hz * std::sqrt((1.0 + stiffness * n * n) / (1.0 + stiffness));
    if (f > 0.45 * sampleRate) break;
    const double a = amplitude * std::sin(n * 0.6) / n;
    // One turn and one step of decay per sample: far quicker than sin and exp.
    std::complex<double> z = a * std::polar(1.0, static_cast<double>(n));
    const auto ring = std::polar(std::exp(-(1.5 + 0.35 * n) / sampleRate), juce::MathConstants<double>::twoPi * f / sampleRate);
    const double damp = std::exp(-400.0 / sampleRate);
    for (std::size_t i = 0; i < out.size(); ++i) {
      const double t = static_cast<double>(i) / sampleRate;
      out[i] += static_cast<float>(z.imag() * std::min(1.0, t * 1000.0));
      z *= t < stop ? ring : ring * damp;
    }
  }
  return out;
}

// Single notes picked at random between E2 and E4, three a second, each
// damped before the next.
inline Samples riff(double sampleRate, double seconds, unsigned seed) {
  std::mt19937 random(seed);
  Samples out;
  while (static_cast<double>(out.size()) < seconds * sampleRate) {
    const int semitone = static_cast<int>(random() % 25);
    const double strength = 0.2 + 0.3 * static_cast<double>(random() % 100) / 100.0;
    out = join(std::move(out), pluck(82.41 * std::exp2(semitone / 12.0), strength, sampleRate, 0.33, 0.25));
  }
  return out;
}

constexpr double kRates[]{44100.0, 48000.0, 96000.0};
constexpr int kBlocks[]{1, 17, 64, 480, 512, 4096};

}  // namespace signals
