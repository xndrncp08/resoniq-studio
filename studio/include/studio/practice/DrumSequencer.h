// Step sequencer with synthesised drums, locked to the transport.
//
//   DrumProject project = DrumProject::factory();   message thread
//   drums.prepare(rate, maxBlock);                  audio stopped
//   drums.setProject(project);                      message thread, after every edit
//   drums.process(segment, out, channels);          audio thread
//
// The UI keeps the DrumProject, edits it and sends it again; the audio thread
// works from its own copy. Step 1 of a pattern is at sample 0 of the timeline.
#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "studio/Transport.h"
#include "studio/practice/Common.h"

namespace resoniq {

enum class DrumVoice { kick, snare, closedHat, openHat, clap, rim, lowTom, highTom, crash, ride };
constexpr int kDrumVoices = 10;
const char* drumVoiceName(DrumVoice) noexcept;  // "kick", "snare"... also the key in the JSON

struct DrumPattern {
  static constexpr int kMaxSteps = 16, kMaxBars = 4;
  struct Step {
    std::uint8_t velocity{0};  // 0 = no hit, 1..127
    std::uint8_t chance{100};  // percent
  };

  juce::String name;
  // The pattern's own metre. Tempo comes from the transport, so set the
  // transport to the same metre if the metronome is to agree on the bar.
  int beatsPerBar{4}, beatUnit{4};
  int stepsPerBar{16};  // 1..16, evenly across the bar: 12 in 4/4 are triplets
  int bars{1};          // 1..4
  float swing{0.0f};    // 0..1: how late every second step is, 1 = half a step, 2/3 = triplet feel
  std::array<std::array<Step, kMaxSteps * kMaxBars>, kDrumVoices> steps{};
  juce::var source;     // the JSON it was loaded from, so fields we do not know survive a save

  Step& at(DrumVoice v, int bar, int step) { return steps[static_cast<size_t>(v)][static_cast<size_t>(bar * kMaxSteps + step)]; }
  const Step& at(DrumVoice v, int bar, int step) const { return const_cast<DrumPattern*>(this)->at(v, bar, step); }
  double quartersPerBar() const noexcept { return beatsPerBar * 4.0 / beatUnit; }
};

struct DrumProject {
  static constexpr int kVersion = 1, kMaxPatterns = 64, kMaxParts = 256;
  struct Mix {
    float level{1.0f};  // 0..2
    float pan{0.0f};    // -1..1
    float tune{0.0f};   // semitones, -12..12
    float decay{1.0f};  // 0.25..3 times the natural length
  };
  struct Part {
    int pattern{0};
    int repeats{1};     // 1..99
  };

  std::vector<DrumPattern> patterns;
  std::vector<Part> song;  // played in order, then from the top
  std::array<Mix, kDrumVoices> kit;
  juce::var source;

  static DrumProject factory();  // the built-in patterns, a balanced kit and no song

  juce::var toJson() const;
  static juce::Result fromJson(const juce::var&, DrumProject&);  // leaves the project alone on failure
  juce::Result save(const juce::File&) const;
  static juce::Result load(const juce::File&, DrumProject&);
  void clamp();  // brings every value into range; setProject and fromJson do it themselves
};

class DrumSynth;

class DrumSequencer {
public:
  DrumSequencer();
  ~DrumSequencer();

  void prepare(double sampleRate, int maxBlock);  // audio stopped
  void setProject(DrumProject);                   // message thread

  // Settings: any thread.
  void setOn(bool v) noexcept { on.store(v); }  // sounds already ringing die away by themselves
  bool isOn() const noexcept { return on.load(); }
  void setLevel(float gain) noexcept { level.store(practice::bounded(gain, 0.0f, 2.0f)); }
  void selectPattern(int index) noexcept { wantedPattern.store(index); }  // while playing, at the next bar
  void setSongMode(bool v) noexcept { songMode.store(v); }                // needs a song in the project
  // A pad played by hand, 1..127: sounds with the next block, whether or not the sequence runs.
  void hit(DrumVoice v, int velocity) noexcept { pads[static_cast<size_t>(v)].store(practice::bounded(velocity, 0, 127)); }

  // State for a UI: any thread. -1 while nothing plays.
  int currentStep() const noexcept { return (shown.load() & 0xff) - 1; }  // counted from the pattern's first bar
  int currentPattern() const noexcept { return (shown.load() >> 8 & 0xff) - 1; }
  int currentPart() const noexcept { return (shown.load() >> 16) - 1; }

  // audio thread
  void process(const Segment&, float* const* out, int numChannels) noexcept;

private:
  struct Place;
  Place find(const DrumProject&, std::int64_t position, double quarter) const noexcept;
  void play(const DrumPattern&, const DrumProject&, int step) noexcept;
  std::uint32_t roll() noexcept;

  std::atomic<bool> on{true}, songMode{false};
  std::atomic<float> level{0.8f};
  std::atomic<int> wantedPattern{0}, shown{0};
  std::array<std::atomic<int>, kDrumVoices> pads{};  // velocities waiting to be played
  practice::Handoff<DrumProject> project;
  std::unique_ptr<DrumSynth> synth;
  // Audio thread.
  int pattern{0};
  std::uint32_t dice{0x9e3779b9};
};

}  // namespace resoniq
