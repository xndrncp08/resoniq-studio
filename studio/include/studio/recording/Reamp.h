// Sends a dry recording through a rig again, faster or slower than real time.
//
// The functions that render block, so call them on a background thread with
// the session's data. They write new files and change nothing else. What they
// return is put into the session, as an ordinary edit, on the message thread;
// the takes that were there stay.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <functional>
#include <optional>

#include "studio/recording/Exporter.h"

namespace resoniq {

// A tone engine that can run on its own, away from the audio device.
struct RigRenderer {
  virtual ~RigRenderer() = default;
  // Starts afresh with this rig. May be called again for another one.
  virtual bool prepare(const juce::var& rig, double sampleRate, int blockSize, juce::String& error) = 0;
  virtual int latencySamples() const = 0;
  virtual double tailSeconds() const = 0;
  // Two channels, the dry signal on both, replaced by what is heard.
  virtual void process(juce::AudioBuffer<float>&) = 0;
  // From any thread: a prepare() that is waiting for something gives up.
  virtual void cancel() {}
};

struct NamedRig {
  juce::String name;
  juce::var rig;
};

struct Reamped {
  juce::Result result{juce::Result::ok()};
  juce::String name;
  Take take;  // its files are in the Audio folder; take.gainDb holds the loudness match
  std::optional<double> lufs;  // integrated loudness, before that gain
  float peakDb{-100.0f};
};

// One clip, from the dry file of the take that is heard. Renders two seconds
// more on either side where there is any, so the clip can still be opened up.
Reamped reampClip(const SessionData&, const juce::File& audioFolder, const juce::String& clipId, const NamedRig&,
                  RigRenderer&, const Progress& = {});

// A stretch of a guitar track, across its clips, fades and clip gains. Also
// writes that dry signal as one new file for the take to keep.
Reamped reampRange(const SessionData&, const juce::File& audioFolder, const juce::String& trackId, std::int64_t start,
                   std::int64_t end, const NamedRig&, RigRenderer&, const Progress& = {});

// The Reamp Room: one clip through many rigs, at most `workers` at a time, each
// with a renderer of its own. The results are matched in loudness to the take
// that is heard now, or lower if one of them would clip. To audition one, add
// it to a copy of the session's data and give that to the player. Files of
// results that are not kept are the caller's to delete.
std::vector<Reamped> reampRoom(const SessionData&, const juce::File& audioFolder, const juce::String& clipId,
                               const std::vector<NamedRig>&, const std::function<std::unique_ptr<RigRenderer>()>& makeRenderer,
                               int workers, const Progress& = {});

// Sets the gain of each result so that all are as loud as the take that is
// heard now, over the same stretch, or lower if one would pass -1 dBFS. Gives
// how loud that take is, if it can be measured. Reads its file.
std::optional<double> matchLoudness(const SessionData&, const juce::File& audioFolder, const juce::String& clipId, std::vector<Reamped>&);

// Edits. A clip that played its take to the end is opened up for the tail, as
// far as the next clip.
bool addReamped(SessionData&, const juce::String& clipId, const Reamped&, bool choose = true);
juce::String placeReamped(SessionData&, const juce::String& trackId, std::int64_t start, const Reamped&);

}  // namespace resoniq
