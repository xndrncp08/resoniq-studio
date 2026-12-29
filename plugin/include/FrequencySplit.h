#pragma once
// The branch point's crossover: one signal in, its low band for the Left
// chain and its high band for the Right (see chain-merge-spec.md).
//
// Fourth-order Linkwitz-Riley, so the two bands stay in phase with each other
// and add back up to the input's own spectrum at every crossover. A new
// crossover is glided to on a log scale; the filter's state-variable form
// takes the moving cutoff without a click.
//
// Audio thread only; nothing allocates after prepare().

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>

class FrequencySplit {
public:
  static constexpr float kMinHz = 60.0f, kMaxHz = 6000.0f, kDefaultHz = 500.0f;

  static float sanitize(double hz) noexcept {
    return std::isfinite(hz) ? juce::jlimit(kMinHz, kMaxHz, static_cast<float>(hz)) : kDefaultHz;
  }

  void prepare(double sampleRate) {
    filter.prepare({sampleRate, 1, 1});
    cutoff.reset(sampleRate, 0.05);
    snapTo(kDefaultHz);
  }

  /** Start afresh at `hz`. Only while the output is silent. */
  void snapTo(float hz) noexcept {
    filter.reset();
    cutoff.setCurrentAndTargetValue(hz);
    filter.setCutoffFrequency(hz);
  }

  /** `low` holds the signal and becomes the low band; `high` receives the
      high band. */
  void process(float* low, float* high, int numSamples, float hz) noexcept {
    cutoff.setTargetValue(hz);
    for (int at = 0; at < numSamples;) {
      const int n = cutoff.isSmoothing() ? std::min(kGlideStep, numSamples - at) : numSamples - at;
      if (cutoff.isSmoothing())
        filter.setCutoffFrequency(cutoff.skip(n));
      for (const int end = at + n; at < end; ++at)
        filter.processSample(0, low[at], low[at], high[at]);
    }
  }

private:
  static constexpr int kGlideStep = 8;
  juce::dsp::LinkwitzRileyFilter<float> filter;
  juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> cutoff{kDefaultHz};
};
