// A recording session as plain data, and the edits that can be made to it.
// An edit only changes numbers and names, never an audio file.
//
// Positions are samples at the session rate, counted from the start of the
// timeline. Every type keeps the JSON fields it does not know in `extra`, so
// they survive a load and save; callers may keep their own fields there too.
#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "studio/Transport.h"

namespace resoniq {

using Extra = juce::NamedValueSet;

enum class FadeCurve { linear, equalPower };

struct Fade {
  std::int64_t length{0};
  FadeCurve curve{FadeCurve::linear};

  // Level `done` samples into a fade in. A fade out is the same curve read
  // backwards, so two fades over the same stretch always make a crossfade.
  float gainAt(std::int64_t done) const noexcept;
};

struct AudioRef {
  juce::String file;      // a name inside the session's Audio folder, or empty
  std::int64_t start{0};  // sample of the file where the take begins
};

// One performance. Both files hold the same stretch of time.
struct Take {
  juce::String id, name;
  AudioRef di;                // dry signal, empty on an audio track
  AudioRef wet;               // what was heard
  std::int64_t length{0};
  std::int64_t tail{0};       // `wet` rings on for this long after `length`
  std::int64_t at{0};         // where it begins, counted from the clip's origin
  double gainDb{0.0};         // set by loudness matching
  std::int64_t lostSamples{0};  // silence written where the disk fell behind
  juce::var rig;              // how `wet` was made; opaque here
  Extra extra;
};

// A window onto one of its takes. The origin, where the takes are anchored,
// sits `offset` samples before `position`, so trimming never moves the audio.
struct Clip {
  juce::String id;
  std::int64_t position{0}, length{0}, offset{0};
  double gainDb{0.0};
  Fade fadeIn, fadeOut;
  juce::String takeId;  // the one that is heard
  std::vector<Take> takes;
  Extra extra;

  std::int64_t end() const noexcept { return position + length; }
  std::int64_t origin() const noexcept { return position - offset; }
  const Take* take() const noexcept;
};

struct AutomationPoint {
  std::int64_t position{0};
  float value{0.0f};
  bool hold{false};  // stay here until the next point instead of sliding to it
};

struct AutomationLane {
  static constexpr const char* kLevel = "level";  // dB
  static constexpr const char* kPan = "pan";      // -1 to 1

  juce::String target;  // kLevel, kPan, or the name of a rig parameter
  std::vector<AutomationPoint> points;  // in order of position
  Extra extra;

  float valueAt(std::int64_t position) const noexcept;  // needs a point
};

enum class TrackKind { guitar, audio, bus };

struct Track {
  juce::String id, name;
  TrackKind kind{TrackKind::audio};
  juce::String output;  // id of a bus; empty for the master
  double levelDb{0.0}, pan{0.0};
  bool mute{false}, solo{false}, arm{false};
  std::vector<AutomationLane> lanes;  // a level or pan lane replaces the fader
  std::vector<Clip> clips;
  Extra extra;

  const AutomationLane* lane(const juce::String& target) const noexcept;
};

struct Marker {
  juce::String id, name;
  std::int64_t position{0};
  Extra extra;
};

struct TimeRange {
  bool on{false};
  std::int64_t start{0}, end{0};
};

struct SessionData {
  double sampleRate{48000.0};
  Tempo tempo;
  TimeRange loop, punch;
  double masterDb{0.0};
  std::vector<Marker> markers;
  std::vector<Track> tracks;
  Extra extra;

  std::int64_t end() const noexcept;  // where the last clip stops
};

// JSON. Reading refuses data that could not have come from an edit: a missing
// sample rate, repeated ids, impossible lengths, a file name with a path.
juce::var toVar(const SessionData&);
juce::Result fromVar(const juce::var&, SessionData&);
juce::var toVar(const Take&);

// Edits. Each returns false, or an empty id, and changes nothing when it
// cannot be done. Pointers and clip references do not survive an edit.
juce::String newId();
Track* findTrack(SessionData&, const juce::String& id);
const Track* findTrack(const SessionData&, const juce::String& id);
std::pair<Track*, Clip*> findClip(SessionData&, const juce::String& id);
std::pair<const Track*, const Clip*> findClip(const SessionData&, const juce::String& id);

juce::String addTrack(SessionData&, TrackKind, const juce::String& name);
bool removeTrack(SessionData&, const juce::String& id);  // what fed a removed bus goes to the master
void setLane(Track&, const juce::String& target, std::vector<AutomationPoint>);  // no points removes it

bool moveClip(SessionData&, const juce::String& clipId, std::int64_t position, const juce::String& trackId = {});
// Stops where the longest take does.
bool trimClip(SessionData&, const juce::String& clipId, std::int64_t start, std::int64_t end);
juce::String splitClip(SessionData&, const juce::String& clipId, std::int64_t at);  // id of the right half
juce::String duplicateClip(SessionData&, const juce::String& clipId, std::int64_t position);
bool removeClip(SessionData&, const juce::String& clipId);
bool setFades(SessionData&, const juce::String& clipId, Fade in, Fade out);
// Overlaps two clips of one track by `length`, or by as much as their takes allow.
bool crossfade(SessionData&, const juce::String& leftId, const juce::String& rightId, std::int64_t length, FadeCurve);

bool addTake(SessionData&, const juce::String& clipId, Take, bool choose);
bool chooseTake(SessionData&, const juce::String& clipId, const juce::String& takeId);
bool removeTake(SessionData&, const juce::String& clipId, const juce::String& takeId);  // not the last one
// Comping: hear one take between two positions and leave the rest as it is.
// Cuts the clip there and crossfades the cuts. Returns the id of that stretch.
juce::String compTake(SessionData&, const juce::String& clipId, const juce::String& takeId, std::int64_t start,
                      std::int64_t end, std::int64_t fade);
// Places new takes, whose `at` counts from `start`. Clips already there are cut
// at both ends, and the takes inside stay available under the new one.
juce::String placeTakes(SessionData&, const juce::String& trackId, std::int64_t start, std::int64_t end,
                        std::vector<Take>, std::int64_t fade);

}  // namespace resoniq
