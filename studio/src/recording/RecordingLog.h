// What was recorded where. It sits next to the audio while recording, so after
// a crash the files can still be turned into takes.
#pragma once

#include "studio/recording/Recorder.h"

namespace resoniq::rec {

struct RecordingLog {
  static constexpr const char* kSuffix = ".recording.json";

  struct Entry {
    RecordTrack track;
    juce::String trackName, di, wet;
    std::int64_t frames{0};  // on disk, known once the files are closed
  };
  struct Pass {
    std::int64_t file{0};      // sample of the files where it begins
    std::int64_t position{0};  // on the timeline
    std::int64_t length{-1};   // -1: still going
  };
  struct Gap {
    std::int64_t at{0}, length{0};  // in samples captured
  };

  double sampleRate{0.0};
  int roundTrip{0};
  std::vector<Entry> entries;
  std::vector<Pass> passes;
  std::vector<Gap> gaps;

  juce::Result write(const juce::File&) const;
  static juce::Result read(const juce::File&, RecordingLog&);

  // Turns the passes into takes on their tracks. Passes over the same stretch,
  // as round a loop, become takes of one clip. False if there was no audio.
  bool place(SessionData&, juce::StringArray* clipIds) const;

private:
  std::int64_t lostIn(const Entry&, const Pass&, std::int64_t length) const;
};

}  // namespace resoniq::rec
