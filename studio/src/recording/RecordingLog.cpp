#include "RecordingLog.h"

#include "studio/recording/SafeFile.h"

namespace resoniq::rec {

namespace {

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields) {
  auto* o = new juce::DynamicObject();
  for (const auto& f : fields) o->setProperty(f.first, f.second);
  return o;
}
juce::var number(std::int64_t v) { return static_cast<juce::int64>(v); }
std::int64_t number(const juce::var& v) { return static_cast<juce::int64>(v); }
juce::Array<juce::var> list(const juce::var& v) { return v.getArray() != nullptr ? *v.getArray() : juce::Array<juce::var>(); }

}  // namespace

juce::Result RecordingLog::write(const juce::File& file) const {
  juce::Array<juce::var> t, p, g;
  for (const auto& e : entries)
    t.add(object({{"track", e.track.trackId}, {"name", e.trackName}, {"di", e.di}, {"wet", e.wet},
                  {"diChannels", e.track.diChannels}, {"wetChannels", e.track.wetChannels},
                  {"wetLatency", e.track.wetLatencySamples}, {"rig", e.track.rig}}));
  for (const auto& pass : passes)
    p.add(object({{"file", number(pass.file)}, {"position", number(pass.position)}, {"length", number(pass.length)}}));
  for (const auto& gap : gaps) g.add(object({{"at", number(gap.at)}, {"length", number(gap.length)}}));
  return writeAtomically(file, toJson(object({{"version", 1}, {"sampleRate", sampleRate}, {"roundTrip", roundTrip},
                                              {"tracks", t}, {"passes", p}, {"gaps", g}})));
}

juce::Result RecordingLog::read(const juce::File& file, RecordingLog& log) {
  juce::var json;
  if (const auto r = readJson(file, json); r.failed()) return r;
  const auto damaged = juce::Result::fail(file.getFileName() + " is damaged.");
  log = {};
  log.sampleRate = json["sampleRate"];
  log.roundTrip = json["roundTrip"];
  if (!(log.sampleRate > 0)) return damaged;
  const auto usable = [](const juce::String& name, int channels) {
    return name.isEmpty() || (isPlainName(name) && channels >= 1 && channels <= 2);
  };
  for (const auto& t : list(json["tracks"])) {
    Entry e;
    e.track = {t["track"].toString(), t["diChannels"], t["wetChannels"], t["wetLatency"], t["rig"]};
    e.trackName = t["name"].toString();
    e.di = t["di"].toString();
    e.wet = t["wet"].toString();
    if (e.track.trackId.isEmpty() || !usable(e.di, e.track.diChannels) || !usable(e.wet, e.track.wetChannels)) return damaged;
    log.entries.push_back(std::move(e));
  }
  for (const auto& p : list(json["passes"])) {
    log.passes.push_back({number(p["file"]), number(p["position"]), number(p["length"])});
    if (log.passes.back().file < 0 || log.passes.back().position < 0) return damaged;
  }
  for (const auto& g : list(json["gaps"])) log.gaps.push_back({number(g["at"]), number(g["length"])});
  return log.entries.empty() ? damaged : juce::Result::ok();
}

std::int64_t RecordingLog::lostIn(const Entry& e, const Pass& pass, std::int64_t length) const {
  // The dry file runs this far behind the samples captured, and the wet one
  // its own latency further. A gap in either stretch spoils the take.
  const auto from = pass.file + roundTrip, to = from + length + e.track.wetLatencySamples;
  std::int64_t lost = 0;
  for (const auto& g : gaps) lost += std::max<std::int64_t>(0, std::min(to, g.at + g.length) - std::max(from, g.at));
  return std::min(lost, length);
}

bool RecordingLog::place(SessionData& d, juce::StringArray* clipIds) const {
  struct Group {
    std::int64_t start, end;
    std::vector<Take> takes;
  };
  bool placed = false;
  for (const auto& e : entries) {
    std::vector<Group> groups;
    for (const auto& pass : passes) {
      const auto available = e.frames - pass.file;
      const auto length = pass.length < 0 ? available : std::min(pass.length, available);
      if (length <= 0) continue;
      Take take;
      if (e.di.isNotEmpty()) take.di = {e.di, pass.file};
      if (e.wet.isNotEmpty()) take.wet = {e.wet, pass.file};
      take.length = length;
      take.at = pass.position;
      take.lostSamples = lostIn(e, pass, length);
      take.rig = e.track.rig;
      const auto end = pass.position + length;
      auto group = std::find_if(groups.begin(), groups.end(),
                                [&](const Group& g) { return pass.position < g.end && end > g.start; });
      if (group == groups.end()) group = groups.insert(groups.end(), {pass.position, end, {}});
      group->start = std::min(group->start, pass.position);
      group->end = std::max(group->end, end);
      group->takes.push_back(std::move(take));
    }
    if (groups.empty()) continue;
    if (findTrack(d, e.track.trackId) == nullptr) {  // deleted while recording
      const auto id = addTrack(d, e.di.isEmpty() ? TrackKind::audio : TrackKind::guitar, e.trackName);
      findTrack(d, id)->id = e.track.trackId;
    }
    for (auto& g : groups) {
      for (auto& take : g.takes) take.at -= g.start;
      const auto id = placeTakes(d, e.track.trackId, g.start, g.end, std::move(g.takes), juce::roundToInt(sampleRate * 0.005));
      if (id.isEmpty()) continue;
      placed = true;
      if (clipIds != nullptr) clipIds->add(id);
    }
  }
  return placed;
}

}  // namespace resoniq::rec
