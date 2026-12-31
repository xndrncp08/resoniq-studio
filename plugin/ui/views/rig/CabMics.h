// What a cabinet's microphones come down to: where a recording was made, as
// far as its name says, what the blend sounds like, and the moves that bring
// the microphones into step. No component here, so all of it is tested alone.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <limits>
#include <memory>
#include <optional>
#include <vector>

#include "core/KnobScale.h"
#include "model/ChainState.h"

namespace t3k::ui::cab {

// Where a microphone stood in front of the speaker. An impulse response is a
// finished recording: its place is something known about it, never a control.
struct Place {
  float across = 0;           // 0 the middle of the cone, 1 its rim
  std::optional<float> cm;    // from the speaker, when that is known too
  bool operator==(const Place& o) const { return juce::exactlyEqual(across, o.across) && cm == o.cm; }
};
// Read from words like "cap edge 1in"; nothing when they do not say.
std::optional<Place> placeFrom(const juce::String& words);
// The mic's own place: what the player wrote, else what its recording is called.
std::optional<Place> placeOf(const CabMicState& mic, int modelId);
// The places a player can name.
struct Named {
  const char* name;
  float across;
};
const std::vector<Named>& namedPlaces();
juce::String wordsFor(const Place& place);

// The render that stands for it: ribbon, condenser or dynamic, by the words
// people file their recordings under.
juce::String shotFor(const CabMicState& mic, int modelId);
// Stands for "the one recording it has", as every mic but the first does.
inline constexpr int kOwnRecording = std::numeric_limits<int>::min();
// The recording a mic plays, and its name. `ownModel` is the block's active
// model, for the first mic.
const ToneModelRef* recordingOf(const CabMicState& mic, int ownModel);
// What to call the mic on its row.
juce::String nameOf(const CabMicState& mic, int ownModel);

// The recordings, decoded and measured once.
struct Recordings;
std::shared_ptr<const Recordings> measure(std::vector<juce::AudioBuffer<float>> irs);

// Levels in dB at frequencies evenly spaced by ear, the loudest of the sum at
// 0. The sum is the very blend that plays (CabBlend.h).
struct Response {
  static constexpr int kPoints = 160;
  static constexpr double kLow = 50, kHigh = 12000;
  std::vector<float> sum;                // empty when nothing plays
  std::vector<std::vector<float>> mics;  // each one's own share; empty where it plays nothing
};
Response respond(const Recordings& recordings, const std::vector<CabMicState>& mics);

// A mic's delay and polarity for the fullest blend. Everything in step with
// everything: only what the later ones need moves, and never backwards.
struct Alignment {
  struct Move {
    double delay = 0;
    bool invert = false;
  };
  std::vector<Move> moves;  // one for each mic; empty when nothing could be done
  juce::String problem;     // why not, or what stayed doubtful
};
Alignment align(const Recordings& recordings, const std::vector<CabMicState>& mics);

// Scales of a mic's controls.
const KnobScale& levelDb();      // unity at three quarters, finer around it
const KnobScale& delayMs();      // 0 to 50, most of the travel on the first few
const KnobScale& pan();          // "L 30", "C", "R 30"
const KnobScale& lowCutHz();     // off at the start
const KnobScale& highCutHz();    // off at the end
inline constexpr double kCmPerMs = 34.3;  // sound in air
juce::String distance(double ms);  // "12 cm", "1.4 m"

}  // namespace t3k::ui::cab
