// Compares a reference recording with the player's own signal and suggests
// what to change, one adjustable step at a time. It measures tone; it does
// not and cannot say what equipment made it. Not for the audio thread, and
// long enough on a whole song to belong on a worker.
#pragma once

#include "studio/analysis/EqModel.h"
#include "studio/analysis/Spectrum.h"

#include <optional>
#include <vector>

namespace resoniq {

// What was measured in one recording, over the parts where something plays.
struct ToneProfile {
  double activeSeconds{0.0};
  float loudnessLufs{kSilenceDb};
  Thirds bandDb{};                  // long-term average, relative to the total
  std::array<float, kNumThirds> spreadDb{};  // how far each band wanders between passages (standard error)
  float crestDb{0.0f};              // median peak over RMS of 170 ms stretches
  float harmonicDensity{0.0f};      // 0..1, share of the third octaves from 500 Hz to 8 kHz with a partial within 40 dB of the strongest, median
  float bassEdgeHz{0.0f};           // where the notes begin: lowest band within 15 dB of the loudest
  std::optional<float> width;       // stereo only; share of energy in the side signal

  // From the moments a note is stopped dead. Empty when there were none.
  struct Room {
    int noteOffs{0};
    float decaySeconds{0.0f};       // time to fall 60 dB; 0 = no tail
    float levelDb{kSilenceDb};      // where the tail starts, against the note
  };
  std::optional<Room> room;
};

struct ToneSuggestion {
  enum class Target {
    eqBand,       // set band `band` to `suggestedBand`
    inputGain,    // dB to add before the amp
    outputLevel,  // dB to add at the end, once the other changes are in
    roomDecay,    // seconds
    stereoWidth   // share of energy in the side signal
  };
  Target target{Target::eqBand};
  int band{-1};
  EqBand currentBand, suggestedBand;
  float current{0.0f}, suggested{0.0f};
  const char* unit{"dB"};
  juce::String reason;      // the measurement behind it
  float confidence{0.0f};   // 0..1; under 0.3 is a guess worth hearing, no more
};

struct ToneMatchResult {
  bool enoughSignal{false};
  juce::String problem;  // why not, when enoughSignal is false
  ToneProfile reference, player;

  Thirds differenceDb{};                       // reference against player, with the median of the trusted bands at 0
  std::array<float, kNumThirds> bandConfidence{};  // 0..1
  EqBands currentEq, suggestedEq;              // the whole fit, for previewing it at once
  float fitErrorDb{0.0f};                      // RMS of what the EQ cannot reach
  std::vector<ToneSuggestion> suggestions;
  juce::StringArray warnings;
  float confidence{0.0f};                      // the ceiling on every suggestion
};

// `playerEq` is the EQ that was on while the player's signal was recorded;
// suggestions replace its settings, they do not stack on top.
ToneMatchResult matchTone(const juce::AudioBuffer<float>& reference, double referenceRate,
                          const juce::AudioBuffer<float>& player, double playerRate,
                          const EqBands& playerEq = defaultEq());

// The measuring half on its own.
ToneProfile profileTone(const juce::AudioBuffer<float>& audio, double sampleRate);

}  // namespace resoniq
