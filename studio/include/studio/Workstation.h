// Everything around the rig in one place: the clock, the session with its
// player and recorder, the practice tools and the microscope. The application
// owns one and calls it twice per audio callback.
//
//   prepare(rate, maxBlock)                 audio stopped
//   captureInput(in, channels, n)           audio thread: the guitar, before the rig
//   process(out, channels, n)               audio thread: the rig's output, which this adds to
//   update()                                message thread, from a timer
//
// All other calls belong to the message thread.
#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#include "studio/Transport.h"
#include "studio/analysis/Microscope.h"
#include "studio/practice/AuditionPlayer.h"
#include "studio/practice/BackingPlayer.h"
#include "studio/practice/DrumSequencer.h"
#include "studio/practice/Looper.h"
#include "studio/practice/Metronome.h"
#include "studio/recording/Player.h"
#include "studio/recording/Recorder.h"
#include "studio/recording/Session.h"

namespace resoniq {

class Workstation {
public:
  static constexpr int kMaxArmed = 8;

  // What the application knows about the signal when a recording starts.
  struct Source {
    int roundTripSamples{0};   // out of the interface and back in
    int rigLatencySamples{0};  // how far the rig's output trails its input
    juce::var rig;             // kept with the take, for reamping
  };

  Workstation();
  ~Workstation();

  void prepare(double sampleRate, int maxBlock);

  // Audio thread.
  void captureInput(const float* const* in, int numChannels, int numSamples) noexcept;
  void process(float* const* out, int numChannels, int numSamples) noexcept;

  void update();

  // Session. A folder that holds a newer autosave, or a recording cut off by a
  // crash, opens with that work in it; notice() says so.
  juce::Result create(const juce::File& folder);
  // `version`: one of Session::backups(folder), to go back to. The session as
  // it was becomes a backup itself at the next save.
  juce::Result open(const juce::File& folder, const juce::File& version = {});
  juce::Result close();  // saves first, and stays open if that fails
  Session* session() const noexcept { return current.get(); }

  // Transport.
  void play();    // once the session is read ahead, so no first note is cut
  void stop();    // ends a recording too, and puts it on its tracks
  void seek(std::int64_t position);
  // Onto the armed tracks, or a new guitar track if none is. Counts in first
  // when the metronome is set to.
  juce::Result record(const Source&);
  bool isRecording() const noexcept { return recorder.isRunning(); }
  RecordingSoFar recordingSoFar() const { return recorder.soFar(); }  // nothing while none is running
  bool isStarting() const noexcept { return waitingToPlay || metronome.isCountingIn(); }
  void setTempo(const Tempo&, const juce::String& gesture = {});
  void setLoop(const TimeRange&, const juce::String& gesture = {});
  TimeRange loop() const { return current != nullptr ? current->data()->loop : freeLoop; }

  double sampleRate() const noexcept { return rate; }
  // The last thing that went wrong or was put right, until it is taken.
  juce::String takeNotice() { return std::exchange(notice, {}); }
  std::pair<float, float> takeTrackPeak(const juce::String& trackId) { return player.takePeak(trackId); }

  // What the microscope looks at: the rig's output against what was played, or
  // the guitar as it comes in. Starts it from a clean slate.
  void watchInput(bool) noexcept;
  bool isWatchingInput() const noexcept { return watchesInput.load(); }

  // Plays this instead of the session, round its own loop, until the next edit
  // or a null one. Shares the session's audio folder.
  void audition(std::shared_ptr<const SessionData>);

  std::function<void()> onChange;  // the session was opened, closed or edited

  Transport transport;
  Metronome metronome;
  DrumSequencer drums;
  Looper looper;
  BackingPlayer backing;
  Microscope microscope;
  AudioTap tap;  // the rig's output, with the guitar as it came in beside it. Two seconds, off until enabled.
  AuditionPlayer comparison;

private:
  void adopt(std::unique_ptr<Session>);
  void sync();  // hands the session as it now is to everything that follows it
  void finishRecording();

  std::unique_ptr<Session> current;
  Player player;
  Recorder recorder;
  TimeRange freeLoop;  // while no session is open
  juce::String notice;
  double rate{48000.0};
  bool waitingToPlay{false};
  juce::uint32 waitingSince{0}, savedAt{0};
  std::atomic<bool> prepared{false};  // the device came up with new settings

  // Audio thread. Whole callbacks: what went into the rig, what came out of
  // it, and the session's mix.
  std::array<std::vector<float>, 2> dry, wet, mix;
  int captured{0}, capturedChannels{1};
  std::atomic<bool> watchesInput{false};
};

}  // namespace resoniq
