// Signals with known answers.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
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

constexpr double kRates[]{44100.0, 48000.0, 96000.0};
constexpr int kBlocks[]{1, 17, 64, 480, 512, 4096};

}  // namespace signals
