// Records the dry and the processed signal of every armed track together.
//
// Playing to a track, a note comes back `roundTripSamples` after the timeline
// sample it belongs to, and its processed version `wetLatencySamples` after
// that. Both are taken out here, so the two files of a take line up with each
// other and with the timeline, sample for sample.
//
// The audio thread only copies into a ring; a thread of its own writes the
// files. One run of the ring makes one pair of files per track, and each pass
// round a loop is a stretch of them, so nothing can go missing at the wrap.
//
//   message thread        audio thread, per segment
//   start(session, ...)   process(segment, feeds)
//   transport.setRecording(true) ... transport.stop()
//   finish(session)
#pragma once

#include <atomic>
#include <limits>
#include <memory>

#include "studio/recording/Session.h"

namespace resoniq {

struct RecordTrack {
  juce::String trackId;
  int diChannels{1};         // 0 on an audio track, which has nothing but `wet`
  int wetChannels{2};
  int wetLatencySamples{0};  // how far the processed signal trails the dry one
  juce::var rig;             // kept with every take
};

struct RecordOptions {
  std::vector<RecordTrack> tracks;
  int roundTripSamples{0};
  double bufferSeconds{4.0};  // how long the disk may stall before samples are lost
};

// This callback's buffers for one track, in the order of RecordOptions.tracks.
// They start at the callback's first sample. A null channel is silence.
struct RecordFeed {
  const float* di[2]{};
  const float* wet[2]{};
};

// A recording that is still running, for drawing it as it grows.
struct RecordingSoFar {
  struct Entry {
    juce::String trackId, di, wet;  // names in the session's Audio folder; empty if there is none
  };
  struct Pass {
    std::int64_t file{0};      // sample of the files where it begins
    std::int64_t position{0};  // on the timeline
    std::int64_t length{-1};   // -1: still going
  };
  std::vector<Entry> tracks;
  std::vector<Pass> passes;  // one more each time a loop starts over
};

class Recorder {
public:
  Recorder();
  ~Recorder();

  // Message thread. Creates the files, so a full or read-only disk is
  // reported here, before anyone has played a note. Uses the session's punch
  // range if it is on.
  juce::Result start(const Session&, const RecordOptions&);
  bool isRunning() const noexcept { return run != nullptr; }
  std::int64_t lostSamples() const noexcept;  // the disk fell behind by this much so far
  juce::String error() const;                 // empty while every file is being written
  RecordingSoFar soFar() const;               // message thread

  // Message thread. Ends the recording, waits for the last samples to arrive
  // (the latency above, a few milliseconds) and puts the takes on their tracks
  // as one step to undo. Also works if the audio device has gone. If a disk
  // error cut the files short, what they hold is still placed and the error
  // returned.
  juce::Result finish(Session&, juce::StringArray* clipIds = nullptr);

  // Audio thread, for every segment, also when not recording.
  void process(const Segment&, const RecordFeed* feeds, int numFeeds) noexcept;

  // After a crash: recordings in the session's folder that never reached it.
  static juce::Array<juce::File> unfinished(const Session&);
  // Repairs the files of one of them and puts its takes on their tracks.
  static juce::Result recover(Session&, const juce::File& unfinished, juce::StringArray* clipIds = nullptr);

private:
  struct Run;
  std::unique_ptr<Run> run;           // message thread
  std::atomic<Run*> active{nullptr};  // what the audio thread sees
  std::atomic<bool> busy{false};      // it is looking right now
};

}  // namespace resoniq
