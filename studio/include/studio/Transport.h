// The one clock that recording, backing tracks, metronome, looper and drums
// follow. Controls are safe from any thread; process() belongs to the audio
// thread and never locks or allocates.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace resoniq {

struct Tempo {
  double bpm{120.0};
  int beatsPerBar{4};
  int beatUnit{4};  // 4 = quarter note, 8 = eighth

  // Length of one beat (one beatUnit note). bpm counts quarter notes.
  double samplesPerBeat(double sampleRate) const noexcept {
    return sampleRate * 60.0 / bpm * 4.0 / beatUnit;
  }
};

// A stretch of the callback with no jump inside it.
struct Segment {
  int offset{0};              // first sample within the callback's buffers
  int length{0};
  std::int64_t position{0};   // timeline sample of `offset`
  bool playing{false};
  bool recording{false};      // only ever true while playing
  bool jumped{false};         // position does not follow on from the last segment
  double sampleRate{48000.0};
  Tempo tempo;
};

class Transport {
public:
  // Audio stopped. Keeps position, tempo and loop.
  void prepare(double newSampleRate) noexcept { sampleRate = newSampleRate; }

  void play() noexcept { playing.store(true); }
  void stop() noexcept { recording.store(false); playing.store(false); }
  void setRecording(bool on) noexcept { recording.store(on); if (on) playing.store(true); }
  void seek(std::int64_t sample) noexcept { pendingSeek.store(std::max<std::int64_t>(0, sample)); }
  void setTempo(const Tempo& t) noexcept {
    bpm.store(std::clamp(t.bpm, 20.0, 400.0));
    metre.store(std::clamp(t.beatsPerBar, 1, 32) << 8 | (t.beatUnit == 8 ? 8 : t.beatUnit == 2 ? 2 : 4));
  }
  // Both ends travel in one atomic, so the audio thread never sees half a
  // change. 32 bits each: six hours at 192 kHz. end <= start turns it off.
  void setLoop(std::int64_t start, std::int64_t end) noexcept {
    constexpr std::int64_t max = 0xffffffff;
    start = std::clamp<std::int64_t>(start, 0, max);
    end = std::clamp<std::int64_t>(end, 0, max);
    loop.store(end > start ? static_cast<std::uint64_t>(start) << 32 | static_cast<std::uint64_t>(end) : 0);
  }

  bool isPlaying() const noexcept { return playing.load(); }
  bool isRecording() const noexcept { return recording.load(); }
  std::int64_t position() const noexcept {
    const auto pending = pendingSeek.load();
    return pending >= 0 ? pending : published.load();
  }
  Tempo tempo() const noexcept {
    const int m = metre.load();
    return {bpm.load(), m >> 8, m & 0xff};
  }

  // Audio thread, once per callback. Calls fn(const Segment&) for each
  // stretch between jumps; the lengths always add up to numSamples.
  template <typename Fn>
  void process(int numSamples, Fn&& fn) noexcept {
    const bool isOn = playing.load();
    const bool rec = isOn && recording.load();
    const auto range = loop.load();
    const auto loopStart = static_cast<std::int64_t>(range >> 32);
    const auto loopEnd = static_cast<std::int64_t>(range & 0xffffffff);
    bool jumped = isOn && !wasPlaying;
    if (auto target = pendingSeek.load(); target >= 0) {
      now = target;
      jumped = true;
      // Shown before the request is cleared, or position() would go back in
      // between. A newer request stays, for the next callback.
      published.store(target);
      pendingSeek.compare_exchange_strong(target, -1);
    }
    wasPlaying = isOn;
    int done = 0;
    while (done < numSamples) {
      int length = numSamples - done;
      // Playing from beyond the loop runs on; only crossing its end wraps.
      const bool wraps = isOn && range != 0 && now < loopEnd && loopEnd - now <= length;
      if (wraps) length = static_cast<int>(loopEnd - now);
      fn(Segment{done, length, now, isOn, rec, jumped, sampleRate, tempo()});
      jumped = false;
      done += length;
      if (isOn) now += length;
      if (wraps) {
        now = loopStart;
        jumped = true;
      }
    }
    if (jumped) wasPlaying = false;  // wrapped on the last sample: the next callback reports it
    published.store(now);
  }

private:
  std::atomic<bool> playing{false}, recording{false};
  std::atomic<std::int64_t> pendingSeek{-1}, published{0};
  std::atomic<std::uint64_t> loop{0};
  std::atomic<double> bpm{120.0};
  std::atomic<int> metre{4 << 8 | 4};
  double sampleRate{48000.0};
  std::int64_t now{0};      // audio thread
  bool wasPlaying{false};   // audio thread
};

}  // namespace resoniq
