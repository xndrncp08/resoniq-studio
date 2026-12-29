#include "studio/recording/SessionData.h"

#include <concepts>
#include <set>

#include "studio/recording/SafeFile.h"

namespace resoniq {

float Fade::gainAt(std::int64_t done) const noexcept {
  if (done >= length) return 1.0f;
  if (done <= 0) return 0.0f;
  const double t = static_cast<double>(done) / static_cast<double>(length);
  return static_cast<float>(curve == FadeCurve::linear ? t : std::sin(t * juce::MathConstants<double>::halfPi));
}

const Take* Clip::take() const noexcept {
  for (const auto& t : takes)
    if (t.id == takeId) return &t;
  return nullptr;
}

float AutomationLane::valueAt(std::int64_t position) const noexcept {
  const auto next = std::upper_bound(points.begin(), points.end(), position,
                                     [](std::int64_t p, const AutomationPoint& point) { return p < point.position; });
  if (next == points.begin()) return next->value;
  const auto& before = *(next - 1);
  if (next == points.end() || before.hold) return before.value;
  const double t = static_cast<double>(position - before.position) / static_cast<double>(next->position - before.position);
  return static_cast<float>(before.value + (next->value - before.value) * t);
}

const AutomationLane* Track::lane(const juce::String& target) const noexcept {
  for (const auto& l : lanes)
    if (l.target == target) return &l;
  return nullptr;
}

std::int64_t SessionData::end() const noexcept {
  std::int64_t last = 0;
  for (const auto& t : tracks)
    for (const auto& c : t.clips) last = std::max(last, c.end());
  return last;
}

namespace {

template <class T, class U>
concept Like = std::same_as<std::remove_const_t<T>, U>;

const char* const kCurves[] = {"linear", "equalPower"};
const char* const kKinds[] = {"guitar", "audio", "bus"};

juce::var write(const juce::String& v) { return v; }
juce::var write(std::int64_t v) { return static_cast<juce::int64>(v); }
juce::var write(int v) { return v; }
juce::var write(double v) { return v; }
juce::var write(bool v) { return v; }
juce::var write(const juce::var& v) { return v; }
juce::var write(FadeCurve v) { return kCurves[static_cast<int>(v)]; }
juce::var write(TrackKind v) { return kKinds[static_cast<int>(v)]; }
juce::var write(const AutomationPoint& p) {
  return juce::Array<juce::var>{static_cast<juce::int64>(p.position), p.value, p.hold};
}

void read(const juce::var& in, juce::String& v) { v = in.toString(); }
void read(const juce::var& in, std::int64_t& v) { v = static_cast<juce::int64>(in); }
void read(const juce::var& in, int& v) { v = in; }
void read(const juce::var& in, double& v) { v = in; }
void read(const juce::var& in, bool& v) { v = in; }
void read(const juce::var& in, juce::var& v) { v = in; }
void read(const juce::var& in, FadeCurve& v) { v = in.toString() == kCurves[1] ? FadeCurve::equalPower : FadeCurve::linear; }
void read(const juce::var& in, TrackKind& v) {
  for (int i = 0; i < 3; ++i)
    if (in.toString() == kKinds[i]) v = static_cast<TrackKind>(i);
}
void read(const juce::var& in, AutomationPoint& p) {
  p = {static_cast<juce::int64>(in[0]), static_cast<float>(in[1]), static_cast<bool>(in[2])};
}

template <class T>
juce::var write(const T& object);
template <class T>
void read(const juce::var& in, T& object);

template <class T>
juce::var write(const std::vector<T>& list) {
  juce::Array<juce::var> out;
  out.ensureStorageAllocated(static_cast<int>(list.size()));
  for (const auto& item : list) out.add(write(item));
  return out;
}
template <class T>
void read(const juce::var& in, std::vector<T>& list) {
  list.clear();
  if (const auto* items = in.getArray())
    for (const auto& item : *items) read(item, list.emplace_back());
}

// One list of fields per type drives both directions, so what is written is
// always what is read. Small groups are written flat, which leaves only the
// types with an `extra` as places where an unknown field can sit.
void fields(auto& f, Like<Take> auto& t) {
  f("id", t.id);
  f("name", t.name);
  f("diFile", t.di.file);
  f("diStart", t.di.start);
  f("wetFile", t.wet.file);
  f("wetStart", t.wet.start);
  f("length", t.length);
  f("tail", t.tail);
  f("at", t.at);
  f("gainDb", t.gainDb);
  f("lostSamples", t.lostSamples);
  f("rig", t.rig);
}
void fields(auto& f, Like<Clip> auto& c) {
  f("id", c.id);
  f("position", c.position);
  f("length", c.length);
  f("offset", c.offset);
  f("gainDb", c.gainDb);
  f("fadeIn", c.fadeIn.length);
  f("fadeInCurve", c.fadeIn.curve);
  f("fadeOut", c.fadeOut.length);
  f("fadeOutCurve", c.fadeOut.curve);
  f("take", c.takeId);
  f("takes", c.takes);
}
void fields(auto& f, Like<AutomationLane> auto& l) {
  f("target", l.target);
  f("points", l.points);
}
void fields(auto& f, Like<Track> auto& t) {
  f("id", t.id);
  f("name", t.name);
  f("kind", t.kind);
  f("output", t.output);
  f("levelDb", t.levelDb);
  f("pan", t.pan);
  f("mute", t.mute);
  f("solo", t.solo);
  f("arm", t.arm);
  f("lanes", t.lanes);
  f("clips", t.clips);
}
void fields(auto& f, Like<Marker> auto& m) {
  f("id", m.id);
  f("name", m.name);
  f("position", m.position);
}
void fields(auto& f, Like<SessionData> auto& s) {
  f("sampleRate", s.sampleRate);
  f("bpm", s.tempo.bpm);
  f("beatsPerBar", s.tempo.beatsPerBar);
  f("beatUnit", s.tempo.beatUnit);
  f("loopOn", s.loop.on);
  f("loopStart", s.loop.start);
  f("loopEnd", s.loop.end);
  f("punchOn", s.punch.on);
  f("punchIn", s.punch.start);
  f("punchOut", s.punch.end);
  f("masterDb", s.masterDb);
  f("markers", s.markers);
  f("tracks", s.tracks);
}

template <class T>
juce::var write(const T& object) {
  auto* out = new juce::DynamicObject();
  juce::var result(out);
  auto field = [out](const char* key, const auto& value) { out->setProperty(key, write(value)); };
  fields(field, object);
  for (const auto& unknown : object.extra) out->setProperty(unknown.name, unknown.value);
  return result;
}

template <class T>
void read(const juce::var& in, T& object) {
  const auto* source = in.getDynamicObject();
  if (source == nullptr) return;
  object.extra = source->getProperties();
  auto field = [&object](const char* key, auto& value) {
    if (const auto* found = object.extra.getVarPointer(key)) {
      read(*found, value);
      object.extra.remove(key);
    }
  };
  fields(field, object);
}

struct Damaged {
  juce::String why;
};

// 90 years at 96 kHz: far past any use, and sums of a few never overflow.
constexpr std::int64_t kFurthest = std::int64_t{1} << 48;

void check(bool good, const juce::String& why) {
  if (!good) throw Damaged{why};
}
void checkPosition(std::int64_t p, const juce::String& what) { check(p >= 0 && p < kFurthest, "bad position in " + what); }
void checkId(std::set<juce::String>& seen, const juce::String& id, const juce::String& what) {
  check(id.isNotEmpty() && seen.insert(id).second, "a " + what + " id is missing or repeated");
}
void checkFile(const AudioRef& ref) {
  check(ref.file.isEmpty() || rec::isPlainName(ref.file), "unsafe file name " + ref.file.quoted());
  checkPosition(ref.start, ref.file);
}

void checkAll(const SessionData& s) {
  check(s.sampleRate >= 8000 && s.sampleRate <= 384000, "no usable sample rate");
  check(s.tempo.bpm >= 20 && s.tempo.bpm <= 400 && s.tempo.beatsPerBar >= 1 && s.tempo.beatsPerBar <= 32 &&
            (s.tempo.beatUnit == 2 || s.tempo.beatUnit == 4 || s.tempo.beatUnit == 8),
        "bad tempo");
  for (const auto& range : {s.loop, s.punch}) {
    checkPosition(range.start, "the loop or punch range");
    checkPosition(range.end, "the loop or punch range");
  }
  std::set<juce::String> trackIds, clipIds, markerIds;
  for (const auto& m : s.markers) {
    checkId(markerIds, m.id, "marker");
    checkPosition(m.position, "a marker");
  }
  for (const auto& t : s.tracks) {
    checkId(trackIds, t.id, "track");
    check(t.kind != TrackKind::bus || t.clips.empty(), "a bus holds clips");
    for (const auto& l : t.lanes) {
      check(l.target.isNotEmpty() && !l.points.empty(), "an empty automation lane");
      for (std::size_t i = 1; i < l.points.size(); ++i)
        check(l.points[i - 1].position < l.points[i].position, "automation points out of order");
      checkPosition(l.points.front().position, "automation");
      checkPosition(l.points.back().position, "automation");
    }
    for (const auto& c : t.clips) {
      checkId(clipIds, c.id, "clip");
      checkPosition(c.position, "a clip");
      check(c.length > 0 && c.length < kFurthest && std::abs(c.offset) < kFurthest, "bad clip length");
      check(c.fadeIn.length >= 0 && c.fadeOut.length >= 0 && c.fadeIn.length <= c.length &&
                c.fadeOut.length <= c.length - c.fadeIn.length,
            "a fade is longer than its clip");
      check(c.take() != nullptr, "a clip has no take to play");
      std::set<juce::String> takeIds;
      for (const auto& take : c.takes) {
        checkId(takeIds, take.id, "take");
        check(take.length > 0 && take.length < kFurthest && take.tail >= 0 && take.tail < kFurthest && std::abs(take.at) < kFurthest, "bad take length");
        checkFile(take.di);
        checkFile(take.wet);
      }
    }
  }
  for (const auto& t : s.tracks) {
    const auto* bus = t.output.isEmpty() ? nullptr : findTrack(s, t.output);
    check(t.output.isEmpty() || (t.kind != TrackKind::bus && bus != nullptr && bus->kind == TrackKind::bus),
          "a track feeds something that is not a bus");
  }
}

}  // namespace

juce::var toVar(const SessionData& s) { return write(s); }
juce::var toVar(const Take& t) { return write(t); }

juce::Result fromVar(const juce::var& in, SessionData& out) {
  if (!in.isObject() || !in.hasProperty("sampleRate")) return juce::Result::fail("This is not a session.");
  SessionData parsed;
  read(in, parsed);
  try {
    checkAll(parsed);
  } catch (const Damaged& damaged) {
    return juce::Result::fail("The session is damaged: " + damaged.why + ".");
  }
  out = std::move(parsed);
  return juce::Result::ok();
}

}  // namespace resoniq
