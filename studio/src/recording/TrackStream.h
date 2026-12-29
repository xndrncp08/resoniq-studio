// A track's audio on its way from the disk to the audio thread: a ring of
// blocks, each labelled with the place on the timeline it belongs to. After a
// seek the audio thread throws away blocks made for the old place, so neither
// side ever waits for the other.
#pragma once

#include <atomic>

#include "studio/recording/ClipLayer.h"

namespace resoniq::rec {

class TrackStream {
public:
  // Reads `lead` samples early, for a rig that delays by that much.
  TrackStream(ClipLayer, int lead, std::int64_t loopStart, std::int64_t loopEnd, double sampleRate);
  bool isFor(const ClipLayer&, int lead, std::int64_t loopStart, std::int64_t loopEnd) const;

  // Streaming thread. Starts from the playhead unless a place was asked for.
  // Returns how many blocks it added.
  int fill(AudioFiles&, std::int64_t playhead, int mostBlocks);

  // Any thread.
  bool hasStarted() const noexcept { return primed.load() >= 0; }
  bool isPrimed() const noexcept { return primed.load() == wanted.load(); }
  int buffered() const noexcept { return isPrimed() ? fifo.getNumReady() * kBlock : 0; }

  // Audio thread.
  enum class Found { yes, notYet, elsewhere };
  Found find(std::int64_t position) noexcept;  // moves on to it if it can
  bool atStart() const noexcept { return onFirst && used == 0; }  // found where the stream was asked to begin
  // Up to n samples from there on. `position` is where they must belong, or -1 to take what comes.
  int read(std::int64_t position, float* left, float* right, int n) noexcept;
  void request(std::int64_t position) noexcept;
  void makeRoom() noexcept { head(); }  // call while not reading, or old blocks stand in the way of new ones
  std::int64_t after(std::int64_t position, int n) const noexcept;  // where the transport is n samples later

private:
  static constexpr int kBlock = 512;
  struct Label {
    int serial{0};
    std::int64_t position{0};
    int length{0};
    bool first{false};
  };
  int head() noexcept;  // index of the oldest block that is still wanted, or -1
  void drop() noexcept;

  const ClipLayer layer;
  const int lead;
  const std::int64_t loopStart, loopEnd;
  juce::AudioBuffer<float> audio;
  std::vector<Label> labels;
  juce::AbstractFifo fifo;

  // Each request gets a number, and blocks carry the one they were made for.
  std::atomic<int> wanted{0};
  std::atomic<std::int64_t> wantedPosition{0};
  std::atomic<int> primed{-1};  // the last request for which enough is buffered

  // Streaming thread.
  int serial{-1}, blocksMade{0};
  LayerPath clock, content;  // where the transport will be, and what sounds there

  // Audio thread.
  int used{0};  // samples taken from the oldest block
  bool onFirst{false};
};

}  // namespace resoniq::rec
