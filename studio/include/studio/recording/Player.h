// Plays a session: every clip streamed from disk, mixed with fades, automation,
// buses, mute and solo.
//
// A thread of its own reads ahead by about two seconds. The audio thread takes
// whole prepared plans from the message thread, only once the new audio is
// there, and glides from one to the next over 5 ms. The same happens at every
// start, stop and seek. Clips that begin exactly where playing starts keep
// their attack.
//
//   message thread                            audio thread
//   prepare(rate, maxBlock)                   transport.process(n, [&](auto& s) {
//   setSession(session.data(), audioFolder)     player.process(s, left + s.offset,
//     again in Session::onChange                               right + s.offset, rig);
//   update() from a timer                     });
//
// The transport must loop where the session does, and the device must run at
// the session's rate.
#pragma once

#include <functional>
#include <memory>
#include <utility>

#include "studio/recording/SessionData.h"

namespace resoniq {

// The tone engine, as far as playing needs it. Called on the audio thread.
struct LiveRig {
  virtual ~LiveRig() = default;
  // A live track's dry signal, the same on both channels, to be turned into
  // what is heard. Called for every block, also while stopped, so tails ring out.
  virtual void process(int handle, float* left, float* right, int numSamples) noexcept = 0;
  // The value of an automated rig parameter for the block that comes next.
  virtual void setParameter(int /*handle*/, float /*value*/) noexcept {}
};

// A guitar track that plays its dry file through the live rig, not its wet one.
// Clip gain and fades then come before the rig, as if from the guitar.
struct LiveTrack {
  juce::String trackId;
  int handle{0};          // given back to LiveRig::process
  int latencySamples{0};  // of the rig; the track is read this much early to stay in time
};

class Player {
public:
  Player();
  ~Player();

  // Audio stopped.
  void prepare(double sampleRate, int maxBlockSize);

  // Message thread. Cheap when only levels or automation changed.
  juce::Result setSession(std::shared_ptr<const SessionData>, const juce::File& audioFolder);
  void setLiveTracks(std::vector<LiveTrack>);
  // Turns a rig automation lane into the handle for LiveRig::setParameter, or
  // -1 to leave it out. Asked when a session is set, on the message thread.
  std::function<int(const juce::String& trackId, const juce::String& target)> rigParameter;

  void update();               // frees what the audio thread has let go of
  // The latest session is in place and buffered at this position. To hear the
  // first note whole after a seek, call play() once isReady(transport.position()).
  bool isReady(std::int64_t position) const;
  int bufferedSamples() const;  // read ahead by the track that has the least
  std::pair<float, float> takePeak(const juce::String& trackId = {});  // since last asked; master if empty
  std::int64_t missedSamples() const noexcept;  // the disk was too slow for these
  juce::StringArray problems() const;           // files that are missing or cannot be read

  // Audio thread, for every segment, also while stopped. Adds to the buffers,
  // which start at the segment's first sample. `rig` may be null if no track is live.
  void process(const Segment&, float* left, float* right, LiveRig* rig = nullptr) noexcept;

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

}  // namespace resoniq
