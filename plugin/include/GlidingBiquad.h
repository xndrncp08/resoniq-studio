#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>

/**
 * A biquad for up to two channels whose changes glide: the coefficients ramp
 * to a new design across at least kGlideSeconds and at least one process()
 * call, so knobs, macros and morphs don't zipper at any block size. Two
 * stable biquads interpolate through stable ones only.
 *
 * Out of circuit is a design too, bypassed(): it is glided to and from like
 * any other, and once there, with the filter's ring gone, isIdle() says to
 * skip process().
 *
 * No allocation and no locking; the owner keeps glideTo() and process() off
 * each other.
 */
struct GlidingBiquad {
  using Coefficients = std::array<float, 5>;  // b0, b1, b2, a1, a2 (a0 == 1)
  static constexpr double kGlideSeconds = 0.015;

  // `design` out of circuit: its own poles, cancelled by its zeros. Keeping
  // the poles is what makes the glide between the two an even crossfade; from
  // a plain wire, a low shelf would do all its moving in the last samples.
  static Coefficients bypassed(const Coefficients& design) noexcept {
    return {1.0f, design[3], design[4], design[3], design[4]};
  }

  void glideTo(const Coefficients& wanted) noexcept {
    if (wanted == target)
      return;
    target = wanted;
    if (idle)
      now = bypassed(wanted);
    idle = idle && now == target;
    retargeted = !idle;
  }

  // There at once, with clean history.
  void snapTo(const Coefficients& wanted) noexcept {
    *this = {};
    now = target = wanted;
    idle = now == bypassed(now);
  }

  bool isIdle() const noexcept { return idle; }
  void resetState() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0.0f; }

  void process(float* const* channels, int numChannels, int numSamples,
               double sampleRate) noexcept {
    if (retargeted) {
      retargeted = false;
      glideLeft = juce::jmax(numSamples, juce::roundToInt(kGlideSeconds * sampleRate));
      for (size_t c = 0; c < step.size(); ++c)
        step[c] = (target[c] - now[c]) / static_cast<float>(glideLeft);
    }
    const int gliding = juce::jmin(glideLeft, numSamples);
    for (int i = 0; i < gliding; ++i) {
      for (size_t c = 0; c < step.size(); ++c)
        now[c] += step[c];
      for (int ch = 0; ch < numChannels; ++ch)
        channels[ch][i] = processSample(channels[ch][i], ch);
    }
    if (gliding > 0 && (glideLeft -= gliding) == 0)
      now = target;
    for (int ch = 0; ch < numChannels; ++ch)
      for (int i = gliding; i < numSamples; ++i)
        channels[ch][i] = processSample(channels[ch][i], ch);

    if (glideLeft == 0 && now == bypassed(now)) {
      const auto quiet = [](float z) { return std::abs(z) < 1.0e-4f; };
      idle = quiet(z1[0]) && quiet(z1[1]) && quiet(z2[0]) && quiet(z2[1]);
      if (idle)
        resetState();
    }
  }

private:
  float processSample(float x, int ch) noexcept {
    const float y = now[0] * x + z1[ch];
    z1[ch] = now[1] * x - now[3] * y + z2[ch];
    z2[ch] = now[2] * x - now[4] * y;
    return y;
  }

  Coefficients now{1.0f, 0.0f, 0.0f, 0.0f, 0.0f}, target{now}, step{};
  int glideLeft{0};        // samples until `now` is `target`
  bool retargeted{false};  // `target` moved since the last process()
  bool idle{true};
  float z1[2]{0.0f, 0.0f}, z2[2]{0.0f, 0.0f};  // TDF2 state per channel
};
