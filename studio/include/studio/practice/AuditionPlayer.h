// Plays recordings of the same length in step with each other, one of them
// heard at a time, round and round: for choosing between them by ear.
//
//   player.setVoices({{first, 1.0f}, {second, 0.7f}});   message thread
//   player.setPlaying(true);
//   player.select(1);                                    heard within 20 ms
//   player.process(out, channels, n);                    audio thread, adds
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "studio/practice/Common.h"

namespace resoniq {

class AuditionPlayer {
public:
  static constexpr int kMostVoices = 8;
  // At the device's rate. A mono recording is heard on both sides.
  struct Voice { std::shared_ptr<const juce::AudioBuffer<float>> audio; float gain{1.0f}; };

  void prepare(double sampleRate) noexcept { rate = practice::Glide::rateFor(sampleRate); }

  // Message thread. Fades out what was playing and starts the new ones from
  // the beginning; none at all is silence.
  void setVoices(std::vector<Voice>);
  void collect() { sets.collect(); }  // now and then: frees what is no longer played

  // Any thread.
  void select(int voice) noexcept { chosen.store(voice); }
  int selected() const noexcept { return chosen.load(); }
  void setPlaying(bool on) noexcept { playing.store(on); }  // carries on where it stopped
  bool isPlaying() const noexcept { return playing.load(); }
  double progress() const noexcept { return place.load(); }  // 0..1

  // Audio thread.
  void process(float* const* out, int numChannels, int numSamples) noexcept;

private:
  struct Set { std::vector<Voice> voices; int length{0}; int serial{0}; };

  practice::Handoff<Set> sets;
  std::atomic<int> sent{0}, chosen{0};
  std::atomic<bool> playing{false};
  std::atomic<double> place{0.0};

  // Audio thread.
  const Set* set{nullptr};
  std::array<practice::Glide, kMostVoices> gains;
  practice::Glide loudness{0.0f};
  float rate{0.004f};
  int at{0};
};

}  // namespace resoniq
