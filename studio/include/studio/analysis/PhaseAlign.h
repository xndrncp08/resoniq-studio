// Lines up two microphones, IRs or live signals before they are blended:
// the delay, down to a fraction of a sample, and the polarity that keep the
// most low and middle energy in the sum. Off the audio thread.
#pragma once

#include "studio/analysis/Spectrum.h"

namespace resoniq {

struct PhaseAlignment {
  bool valid{false};
  juce::String problem;  // why not, when valid is false

  // What to do to the second signal. Positive: delay it. Negative: it is
  // the late one, so trim an IR, or delay the first signal instead.
  double delaySamples{0.0};
  bool invert{false};

  // Level of the sum from 80 Hz to 1.2 kHz against the two in perfect step:
  // 0 dB is the best there is, unrelated signals reach about -3 dB.
  float lowMidBeforeDb{0.0f}, lowMidAfterDb{0.0f};
  // Deepest dip the blend cuts from 80 Hz to 5 kHz, over a sixth of an
  // octave, where both signals have something to lose. 0 = none.
  float combBeforeDb{0.0f}, combAfterDb{0.0f};
  float agreement{0.0f};   // 0..1, how alike the two are once aligned
  juce::String warning;    // set when no setting really helps
};

// Both at the same sample rate. For live signals pass the same stretch of
// both, half a second or more with several notes: one held note repeats
// itself, so of its equally good answers the smallest move is given.
PhaseAlignment alignPhase(const float* first, int firstCount, const float* second, int secondCount, double sampleRate,
                          double maxDelayMs = 5.0);

// Several microphones: each is aligned to the sum of those before it, so
// later ones support the whole blend. The first entry is always neutral.
std::vector<PhaseAlignment> alignPhase(const std::vector<std::vector<float>>& signals, double sampleRate, double maxDelayMs = 5.0);

// The second signal with the alignment applied, same length. A negative
// delay moves it earlier and drops what falls off the front.
std::vector<float> applyAlignment(const std::vector<float>& signal, const PhaseAlignment& alignment);

}  // namespace resoniq
