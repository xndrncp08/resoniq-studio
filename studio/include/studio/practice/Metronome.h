// Click track and count-in. Follows the transport while it plays and can run
// on its own while it is stopped.
//
//   prepare()                                       audio stopped
//   metronome.drive(transport, n, [&](const Segment& s) {   audio thread
//     ...other engines...
//     metronome.process(s, out, channels);
//   });
//
// drive() stands in for transport.process(). It is what lets a count-in end,
// and the transport start, on an exact sample in the middle of a callback.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

#include "studio/Transport.h"

namespace resoniq {

class Metronome {
public:
  // Clicks per beat. A beat is one beatUnit note, so in 6/8 two per beat are sixteenths.
  enum class Subdivision { none = 1, eighths = 2, triplets = 3, sixteenths = 4 };
  enum class Accent { off = 0, beat = 1, accent = 2 };

  void prepare(double sampleRate, int maxBlock);

  // Settings: any thread.
  void setOn(bool v) noexcept { on.store(v); }
  bool isOn() const noexcept { return on.load(); }
  void setFreeRun(bool v) noexcept { freeRun.store(v); }  // click while the transport is stopped
  void setLevel(float gain) noexcept;                     // 0..2, taken up by the next click
  void setSubdivision(Subdivision s) noexcept { perBeat.store(static_cast<int>(s)); }
  void setAccent(int beatInBar, Accent a) noexcept;       // beatInBar 0..31. Default: accent on 0.
  Accent accent(int beatInBar) const noexcept;
  void setCountInBars(int bars) noexcept;                 // 0..4

  // Counts in, then starts the transport (recording, if asked). The clicks
  // sound even when the metronome is off and line up with the timeline, so
  // from the middle of a bar they lead in from the same point some bars back.
  // With 0 bars, or if it is already playing, the transport starts at once.
  void startWithCountIn(bool record) noexcept { request.store(record ? kRecord : kPlay); }
  // Call this next to Transport::stop(), or a count-in would still start it.
  void cancelCountIn() noexcept { request.store(kCancel); }

  // State for a UI: any thread.
  bool isCountingIn() const noexcept { return beatsToGo.load() > 0; }
  int countInBeatsLeft() const noexcept { return beatsToGo.load(); }
  int currentBeat() const noexcept { return shownBeat.load(); }  // in the bar, -1 when silent

  // audio thread
  template <typename Fn>
  void drive(Transport& transport, int numSamples, Fn&& fn) noexcept {
    const int counted = beginCountIn(transport, numSamples);
    if (counted > 0) {
      transport.process(counted, fn);  // still stopped: free-running engines carry on
      endCountIn(transport, counted);
    }
    if (counted < numSamples)
      transport.process(numSamples - counted, [&](Segment s) {
        s.offset += counted;
        fn(static_cast<const Segment&>(s));
      });
  }

  // audio thread
  void process(const Segment& segment, float* const* out, int numChannels) noexcept;

private:
  enum { kNothing, kPlay, kRecord, kCancel };
  struct Voice {
    const std::vector<float>* sound{nullptr};
    size_t next{0};
    float gain{0.0f};
  };
  int beginCountIn(Transport&, int numSamples) noexcept;
  void endCountIn(Transport&, int counted) noexcept;
  void click(std::int64_t tick, int ticksPerBeat, int beatsPerBar) noexcept;
  void render(float* const* out, int numChannels, int from, int to) noexcept;

  std::atomic<bool> on{false}, freeRun{false};
  std::atomic<float> level{0.7f};
  std::atomic<int> perBeat{1}, countInBars{1}, request{kNothing}, shownBeat{-1}, beatsToGo{0};
  std::atomic<std::uint64_t> accents{0x5555555555555556ull};  // two bits a beat

  double sampleRate{48000.0};
  std::vector<float> accentSound, beatSound, tickSound;
  // Audio thread from here on.
  std::array<Voice, 8> voices;
  std::int64_t countLeft{0};
  bool countRecords{false};
  std::int64_t freePosition{0};
  double freeTick{0.0};  // tick length the free position belongs to; 0 = not running
};

}  // namespace resoniq
