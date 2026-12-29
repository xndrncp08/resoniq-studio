// Plays a song to practise with, straight from disk, at any speed and pitch.
//
//   player.prepare(rate, maxBlock);           audio stopped
//   player.load(file);                        message thread
//   player.process(segment, out, channels);   audio thread
//
// Locked (the default), it plays while the transport plays and every timeline
// position has its fixed place in the song: speed and offset decide which.
// Free, it has its own play, stop and seek, and a new speed carries on from
// where the song is.
//
// A thread of its own reads, converts and stretches ahead of time, so the
// audio thread only copies. After a seek there are some milliseconds of
// silence while it reads the new place; loops and restarts play on without.
#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "studio/Transport.h"
#include "studio/practice/Common.h"

namespace resoniq {

class BackingPlayer {
public:
  BackingPlayer();
  ~BackingPlayer();

  void prepare(double sampleRate, int maxBlock);

  // Message thread. WAV, AIFF, FLAC, Ogg, MP3 and what Core Audio reads. On
  // failure the player is left empty.
  juce::Result load(const juce::File&);
  void unload();
  double lengthSeconds() const noexcept { return fileSeconds.load(); }  // 0 = nothing loaded

  // Any thread. For free mode.
  void setLocked(bool) noexcept;
  void play() noexcept;  // at the end it starts over
  void stop() noexcept { freePlaying.store(false); }
  void seek(double seconds) noexcept;  // in the song
  bool isPlaying() const noexcept { return sounding.load(); }  // in either mode

  // Settings: any thread. The level is heard at once, the others as soon as
  // the player's thread has read ahead with them.
  void setLevel(float gain) noexcept { level.store(practice::bounded(gain, 0.0f, 2.0f)); }
  void setSpeed(double factor) noexcept;         // 0.5..1.5, pitch stays
  void setTranspose(double semitones) noexcept;  // -12..12, speed stays
  void setStartOffset(double seconds) noexcept;  // locked: the place in the song at timeline 0. Below 0 it starts later.
  void setLoop(double startSeconds, double endSeconds) noexcept;  // a part of the song. Under 20 ms, or end <= start, is off.
  // Pass on whatever goes to Transport::setLoop. Without it every turn of the
  // transport's loop is a seek, with a seek's short silence.
  void setTimelineLoop(std::int64_t start, std::int64_t end) noexcept;

  // State for a UI: any thread.
  double positionSeconds() const noexcept { return position.load(); }  // in the song
  double bufferedSeconds() const noexcept;                // ready to play from here
  int underruns() const noexcept { return missed.load(); }  // times the disk did not keep up
  bool readFailed() const noexcept { return failed.load(); }  // part of the file could not be read and is silent

  // For drawing the song: lowest and highest sample of every hundredth of a
  // second, worked out in the background after load(). Message thread.
  struct Peak { float low{0}, high{0}; };
  static constexpr int kPeaksPerSecond = 100;
  std::vector<Peak> peaks() const;               // as far as it has got
  float peaksProgress() const noexcept { return peaksDone.load(); }  // 0..1

  // audio thread
  void process(const Segment&, float* const* out, int numChannels) noexcept;

private:
  class Worker;

  // Where a sound comes from: fixed for as long as a deck plays.
  struct Map {
    bool locked{true};
    std::int64_t timeline{0};  // locked: the timeline sample of the first frame
    double source{0.0};        // seconds in the song of the first frame, or of timeline 0 when locked
    double speed{1.0}, rate{48000.0};
    double length{0.0};        // of the song in seconds, 0 = there is none
    double loopStart{0.0}, loopEnd{0.0};
    std::int64_t timelineLoopStart{0}, timelineLoopEnd{0};
    bool carriesOn{false};     // free: takes over from the last deck, wherever that has got to

    double songAt(double frames) const noexcept;  // seconds, `frames` after the first
    std::int64_t after(std::int64_t timelinePosition, std::int64_t frames) const noexcept;
    std::int64_t distance(std::int64_t from, std::int64_t to) const noexcept;  // -1: it never gets there
  };
  // One reading of the song, written by the worker and read by the audio
  // thread. There are two, so a new one can be ready before the old one stops.
  struct Deck {
    std::vector<float> left, right;  // a power of two long
    std::atomic<std::int64_t> written{0}, read{0};
    std::atomic<bool> busy{false};   // the audio thread may be using it
    Map map;
  };
  struct Voice {
    int deck{-1};
    std::int64_t at{0};
    float gain{0.0f};
  };

  void letGo(Voice) noexcept;
  bool findPlace(const Segment&) noexcept;
  std::int64_t ready(const Voice&) const noexcept;
  void publish(const Segment&, double songBefore) noexcept;

  std::unique_ptr<Worker> worker;
  double sampleRate{48000.0};
  int fadeFrames{240};
  std::array<Deck, 2> decks;

  // Settings. `changes` counts them; the worker starts a new deck when it moves.
  std::atomic<std::uint32_t> changes{0}, requests{0}, seeks{0};
  std::atomic<bool> lockedMode{true}, freePlaying{false};
  std::atomic<float> level{0.8f};
  std::atomic<double> speed{1.0}, semitones{0.0}, startOffset{0.0}, loopStart{0.0}, loopEnd{0.0}, seekTo{0.0};
  std::atomic<std::int64_t> timelineLoopStart{0}, timelineLoopEnd{0};
  // Between the worker and the audio thread.
  std::atomic<int> offered{-1};         // a deck ready to be taken
  std::atomic<std::int64_t> cue{0};     // timeline position the audio thread needs next
  std::atomic<double> position{0.0};
  std::atomic<double> fileSeconds{0.0};
  std::atomic<int> missed{0}, playingDeck{-1};
  std::atomic<bool> failed{false}, sounding{false};
  std::atomic<float> peaksDone{0.0f};

  // Audio thread.
  Voice main;
  std::int64_t mainTimeline{0};         // locked: the timeline sample main.at belongs to
  std::array<Voice, 4> fading;
  practice::Glide loudness;
  bool asked{false}, starved{false};
};

}  // namespace resoniq
