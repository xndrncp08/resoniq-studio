// A phrase on the guitar, dry, for the Lab's instruments: played just now, or
// taken from the session. It can be sent through any rig, off to the side of
// the one that is heard.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>

#include <functional>
#include <memory>
#include <vector>

#include "Background.h"
#include "studio/Workstation.h"
#include "studio/recording/Reamp.h"

namespace t3k::ui {

using Audio = std::shared_ptr<const juce::AudioBuffer<float>>;

struct Phrase {
  static constexpr double kLeastSeconds = 2.0, kMostSeconds = 30.0;

  juce::String name;
  double sampleRate = 0;
  Audio dry;  // one channel
  std::vector<float> peaks;

  bool empty() const { return dry == nullptr; }
  double seconds() const { return dry != nullptr && sampleRate > 0 ? dry->getNumSamples() / sampleRate : 0.0; }
};

// The loudest sample of each of `count` stretches.
std::vector<float> peaksOf(const juce::AudioBuffer<float>& audio, int count);

// Records the guitar as it comes in. It waits for the first note, so nobody
// has to hurry from the mouse to the strings. Message thread.
class PhraseCapture : private juce::Timer {
public:
  enum class State { idle, waiting, recording };

  explicit PhraseCapture(resoniq::Workstation& station) : station_(station) {}
  ~PhraseCapture() override { cancel(); }

  void start();
  void stop();    // keeps what was played, if it is long enough
  void cancel();
  State state() const { return state_; }
  double seconds() const { return static_cast<double>(length_) / std::max(1.0, rate_); }
  float level() const { return level_; }  // dBFS, of the last moment
  // The recording so far, as the glass or a strip draws it.
  const std::vector<float>& peaks() const { return peaks_; }

  std::function<void()> onChange;             // the state, or more was played
  std::function<void(Phrase)> onDone;
  std::function<void(juce::String)> onProblem;

private:
  void timerCallback() override;
  void finish();

  resoniq::Workstation& station_;
  State state_ = State::idle;
  double rate_ = 0;
  std::array<std::vector<float>, 2> dry_;
  std::array<std::vector<float>, resoniq::AudioTap::kChannels> read_;
  std::vector<float> peaks_;
  int length_ = 0;
  float level_ = -100.0f;
  juce::int64 lost_ = 0;
};

// The takes of a session that kept their dry signal.
struct DryTake {
  juce::String name;
  resoniq::AudioRef file;
  std::int64_t length = 0;
};
std::vector<DryTake> dryTakes(const resoniq::SessionData&);

// Off the message thread from here on. `progress` returns false to stop.
using Progressed = std::function<bool(double)>;
Phrase readTake(const DryTake&, const juce::File& audioFolder, double sampleRate, juce::String& problem);
// What the rig makes of the phrase, in time with it, two channels. Null when
// it was stopped or the rig cannot be played; then `problem` says why.
Audio playThrough(Background::Job&, resoniq::RigRenderer&, const juce::var& rig, const Phrase&, const Progressed&, juce::String& problem);
Audio atRate(const juce::AudioBuffer<float>&, double from, double to);
// Integrated loudness in LUFS, or nothing for silence.
std::optional<double> loudnessOf(const juce::AudioBuffer<float>&, double sampleRate);

}  // namespace t3k::ui
