// Eight-track stereo looper.
//
//   looper.prepare(rate, maxBlock);                      audio stopped
//   looper.process(segment, in, numIn, out, numOut);     audio thread
//   looper.record(0); looper.play(0); looper.overdub(0)  any thread
//
// The first loop sets the length. Loops recorded after it start with it and
// last a whole number of times as long. With bar quantise on, the first loop
// starts on a bar of the playing transport and lasts whole bars, and from then
// on the loops follow the timeline, seeks and all, as long as the tempo stays.
// Whoever ends a recording a little late or early gets the nearest whole length.
//
// Nothing compensates for the latency of the interface: an overdub sits as
// late as the round trip.
#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <vector>

#include "studio/Transport.h"
#include "studio/practice/Common.h"

namespace resoniq {

class Looper {
public:
  static constexpr int kTracks = 8;
  enum class State { empty, waiting, recording, playing, overdubbing, stopped };  // waiting: for the bar or the loop to start

  // Allocates all memory and forgets every loop. `seconds` of stereo are
  // shared by the tracks and their undo layers; one loop may use it all.
  void prepare(double sampleRate, int maxBlock, double seconds = 240.0);

  // Any thread. They take effect with the next block, in order. False if 64
  // are already waiting because no audio is running.
  bool record(int track) noexcept { return send(track, Action::record); }    // an empty track; again to finish and play
  bool play(int track) noexcept { return send(track, Action::play); }        // also ends a recording or an overdub
  bool overdub(int track) noexcept { return send(track, Action::overdub); }  // not at half speed
  bool stop(int track) noexcept { return send(track, Action::stop); }
  bool undo(int track) noexcept { return send(track, Action::undo); }        // the last overdub, however many passes it had
  bool redo(int track) noexcept { return send(track, Action::redo); }
  bool clear(int track) noexcept { return send(track, Action::clear); }

  // Settings: any thread. A new direction or speed waits for an overdub to end.
  void setBarQuantise(bool v) noexcept { barQuantise.store(v); }  // for the next first loop
  void setLevel(int track, float gain) noexcept { if (valid(track)) at(track).level.store(practice::bounded(gain, 0.0f, 2.0f)); }
  void setPan(int track, float pan) noexcept { if (valid(track)) at(track).pan.store(practice::bounded(pan, -1.0f, 1.0f)); }
  void setReverse(int track, bool v) noexcept { if (valid(track)) at(track).reverse.store(v); }
  void setHalfSpeed(int track, bool v) noexcept { if (valid(track)) at(track).half.store(v); }  // an octave down

  // State for a UI: any thread.
  State state(int track) const noexcept { return valid(track) ? at(track).shownState.load() : State::empty; }
  std::int64_t length(int track) const noexcept { return valid(track) ? at(track).shownLength.load() : 0; }      // samples; grows while recording
  std::int64_t position(int track) const noexcept { return valid(track) ? at(track).shownPosition.load() : 0; }  // in the loop
  bool canUndo(int track) const noexcept { return valid(track) && at(track).undoable.load(); }
  bool canRedo(int track) const noexcept { return valid(track) && at(track).redoable.load(); }
  bool ranOutOfSpace() const noexcept { return ranOut.load(); }  // the last recording or overdub was cut short
  double secondsFree() const noexcept { return framesFree.load() / sampleRate; }
  size_t memoryBytes() const noexcept;                           // what prepare() allocated

  // Message thread. 32-bit float WAV, through a temporary file. They fail
  // while a loop they need is being recorded onto. A track is written as
  // recorded. The mix has every track that holds a loop, playing or not, with
  // its level, pan, direction and speed, and lasts until all come round together.
  juce::Result exportTrack(int track, const juce::File&) const;
  juce::Result exportMix(const juce::File&) const;

  // audio thread. `in` and `out` are whole callback buffers; the segment says
  // which part. Adds the loops to `out`, never the input. They may be the
  // same buffers only if nothing else has been added to them yet.
  void process(const Segment&, const float* const* in, int numIn, float* const* out, int numOut) noexcept;

private:
  enum class Action { record, play, overdub, stop, undo, redo, clear };
  struct Command { int track{0}; Action action{}; };
  struct Frame { float left{0}, right{0}; };

  // Any thread may push, one thread pops: each slot counts whose turn it is.
  class Commands {
  public:
    Commands() noexcept { for (std::uint32_t i = 0; i < kSize; ++i) slots[i].turn.store(i); }
    bool push(Command) noexcept;
    bool pop(Command&) noexcept;
  private:
    static constexpr std::uint32_t kSize = 64;
    struct Slot { std::atomic<std::uint32_t> turn{0}; Command command; };
    std::array<Slot, kSize> slots;
    std::atomic<std::uint32_t> head{0};
    std::uint32_t tail{0};
  };

  // Where a track is being read. Any change of these is a crossfade.
  struct Head {
    std::int64_t shift{0};
    bool reverse{false}, half{false};
    int version{0};
    bool operator==(const Head&) const = default;
  };

  // A loop is a table of pages from the shared pool. There are two versions
  // of the table, sharing every page that is the same in both: the live one,
  // and the one undo or redo goes to. An overdub copies a page when it first
  // writes to it.
  struct Track {
    std::atomic<float> level{1.0f}, pan{0.0f};
    std::atomic<bool> reverse{false}, half{false}, undoable{false}, redoable{false}, writing{false};
    std::atomic<State> shownState{State::empty};
    std::atomic<std::int64_t> shownLength{0}, shownPosition{0};
    // Written by the audio thread, read by an export, which reads while the
    // audio runs on. The revision moves before and after every change of what
    // it may be reading, and an export that sees it move throws its work away.
    std::atomic<std::uint32_t> revision{0};
    std::atomic<std::int64_t> length{0}, origin{0};
    std::atomic<int> live{0};
    std::array<std::vector<std::uint32_t>, 2> pages;
    // Audio thread.
    State state{State::empty}, after{State::playing};
    std::int64_t recorded{0}, finishAt{0}, startBar{0};
    double quantum{0.0};        // what the length must be a multiple of
    std::vector<Frame> before;  // the input just before recording began
    Head now, from;
    int fade{0};
    float gate{0.0f}, dub{0.0f};  // 0..1: playback and overdub fading in and out
    practice::Glide left, right;
    bool wantsUndo{false}, wantsRedo{false}, clearing{false}, recordNext{false};

    std::vector<std::uint32_t>& table() noexcept { return pages[static_cast<size_t>(live.load())]; }
    std::vector<std::uint32_t>& otherTable() noexcept { return pages[static_cast<size_t>(1 - live.load())]; }
  };

  struct Changing {
    explicit Changing(Track& t) noexcept : track(t) { ++track.revision; std::atomic_thread_fence(std::memory_order_seq_cst); }
    ~Changing() { std::atomic_thread_fence(std::memory_order_seq_cst); ++track.revision; }
    Changing(const Changing&) = delete;
    Track& track;
  };

  static bool valid(int track) noexcept { return track >= 0 && track < kTracks; }
  Track& at(int track) noexcept { return tracks[static_cast<size_t>(track)]; }
  const Track& at(int track) const noexcept { return tracks[static_cast<size_t>(track)]; }
  bool send(int track, Action a) noexcept { return valid(track) && commands.push({track, a}); }

  static bool active(const Track&) noexcept;
  void handle(Track&, Action) noexcept;
  void tick(Track&, std::int64_t position, const Segment&, Frame input, Frame gains, float glide, Frame& sum) noexcept;
  void startWaiting(Track&, const Segment&, std::int64_t position) noexcept;
  void recordFrame(Track&, Frame) noexcept;
  void askToFinish(Track&, State after) noexcept;
  void finish(Track&) noexcept;
  void beginLayer(Track&) noexcept;
  void empty(Track&) noexcept;
  void release(std::uint32_t page) noexcept { if (page != 0) freePages[freeCount++] = page; }
  Frame* writable(Track&, std::int64_t index) noexcept;
  bool followsTimeline(const Segment&) const noexcept;
  std::int64_t timelineClock(const Segment&, std::int64_t position) const noexcept;
  Frame frame(const Track&, int version, std::int64_t index) const noexcept;
  static std::int64_t place(const Track&, const Head&, std::int64_t time) noexcept;
  Frame read(const Track&, const Head&, std::int64_t time) const noexcept;
  juce::Result write(const juce::File&, std::int64_t frames, const std::function<Frame(std::int64_t)>& frameAt,
                     const std::function<bool()>& unchanged) const;

  std::atomic<bool> barQuantise{false}, ranOut{false};
  std::atomic<int> framesFree{0};
  std::array<Track, kTracks> tracks;
  Commands commands;

  double sampleRate{48000.0};
  int fadeFrames{240};
  std::vector<Frame> pool;               // page 0 is silence and is never written
  std::vector<std::uint32_t> freePages;  // a stack
  // Audio thread.
  size_t freeCount{0};
  std::vector<Frame> history;  // ring of the latest input
  size_t historyNext{0};
  std::int64_t clock{0};       // samples since the first loop began
  std::int64_t cycle{0};       // its length; 0 = there is none
  std::int64_t cycleBars{0}, cycleStartBar{0};  // 0 bars = not tied to the timeline
};

}  // namespace resoniq
