// Drum patterns as data: the factory set, and reading and writing JSON.
#include <array>
#include <cstring>
#include <initializer_list>
#include <utility>

#include "studio/practice/DrumSequencer.h"

namespace resoniq {
using practice::bounded;

namespace {
constexpr std::array<const char*, kDrumVoices> kNames{"kick", "snare", "closedHat", "openHat", "clap",
                                                      "rim",  "lowTom", "highTom",  "crash",   "ride"};

// One character a step, bars split by '|': X hard, x normal, o soft, g ghost.
struct Line {
  DrumVoice voice;
  const char* bars;
};
DrumPattern pattern(const char* name, int beats, int unit, int stepsPerBar, float swing, std::initializer_list<Line> lines) {
  DrumPattern p;
  p.name = name;
  p.beatsPerBar = beats;
  p.beatUnit = unit;
  p.stepsPerBar = stepsPerBar;
  p.swing = swing;
  for (const auto& line : lines) {
    int bar = 0, step = 0;
    for (const char* c = line.bars; *c != 0; ++c) {
      if (*c == '|') { ++bar; step = 0; continue; }
      const int velocity = *c == 'X' ? 120 : *c == 'x' ? 100 : *c == 'o' ? 72 : *c == 'g' ? 36 : 0;
      p.at(line.voice, bar, step++).velocity = static_cast<std::uint8_t>(velocity);
    }
    p.bars = std::max(p.bars, bar + 1);
  }
  return p;
}

juce::DynamicObject::Ptr copyOf(const juce::var& source) {
  auto* object = source.getDynamicObject();
  return object != nullptr ? juce::DynamicObject::Ptr(object->clone().release()) : juce::DynamicObject::Ptr(new juce::DynamicObject());
}

int whole(const juce::var& v, const char* key, int fallback) { return static_cast<int>(v.getProperty(key, fallback)); }
float number(const juce::var& v, const char* key, float fallback) { return static_cast<float>(static_cast<double>(v.getProperty(key, fallback))); }

juce::var toJson(const DrumPattern& p) {
  auto object = copyOf(p.source);
  object->setProperty("name", p.name);
  object->setProperty("beatsPerBar", p.beatsPerBar);
  object->setProperty("beatUnit", p.beatUnit);
  object->setProperty("stepsPerBar", p.stepsPerBar);
  object->setProperty("bars", p.bars);
  object->setProperty("swing", p.swing);
  auto voices = copyOf(p.source.getProperty("voices", {}));
  for (int v = 0; v < kDrumVoices; ++v) {
    const auto name = drumVoiceName(static_cast<DrumVoice>(v));
    juce::Array<juce::var> velocity, chance;
    bool used = false;
    for (int bar = 0; bar < p.bars; ++bar)
      for (int step = 0; step < p.stepsPerBar; ++step) {
        const auto& s = p.at(static_cast<DrumVoice>(v), bar, step);
        velocity.add(static_cast<int>(s.velocity));
        chance.add(static_cast<int>(s.chance));
        used = used || s.velocity > 0;
      }
    if (!used) { voices->removeProperty(name); continue; }
    auto voice = copyOf(voices->getProperty(name));
    voice->setProperty("velocity", velocity);
    voice->setProperty("chance", chance);
    voices->setProperty(name, voice.get());
  }
  object->setProperty("voices", voices.get());
  return object.get();
}

DrumPattern patternFrom(const juce::var& json) {
  DrumPattern p;
  p.source = json;
  p.name = json.getProperty("name", {}).toString();
  p.beatsPerBar = whole(json, "beatsPerBar", 4);
  p.beatUnit = whole(json, "beatUnit", 4);
  p.stepsPerBar = std::clamp(whole(json, "stepsPerBar", 16), 1, DrumPattern::kMaxSteps);
  p.bars = std::clamp(whole(json, "bars", 1), 1, DrumPattern::kMaxBars);
  p.swing = number(json, "swing", 0.0f);
  for (int v = 0; v < kDrumVoices; ++v) {
    const auto voice = json.getProperty("voices", {}).getProperty(drumVoiceName(static_cast<DrumVoice>(v)), {});
    const auto velocity = voice.getProperty("velocity", {}), chance = voice.getProperty("chance", {});
    for (int i = 0; i < std::min(velocity.size(), p.bars * p.stepsPerBar); ++i) {
      auto& s = p.at(static_cast<DrumVoice>(v), i / p.stepsPerBar, i % p.stepsPerBar);
      s.velocity = static_cast<std::uint8_t>(std::clamp(static_cast<int>(velocity[i]), 0, 127));
      if (i < chance.size()) s.chance = static_cast<std::uint8_t>(std::clamp(static_cast<int>(chance[i]), 0, 100));
    }
  }
  return p;
}
}  // namespace

const char* drumVoiceName(DrumVoice v) noexcept { return kNames[static_cast<size_t>(v)]; }

DrumProject DrumProject::factory() {
  constexpr auto K = DrumVoice::kick, S = DrumVoice::snare, H = DrumVoice::closedHat, O = DrumVoice::openHat,
                 C = DrumVoice::clap, M = DrumVoice::rim, L = DrumVoice::lowTom, T = DrumVoice::highTom,
                 A = DrumVoice::crash, R = DrumVoice::ride;
  DrumProject p;
  p.patterns = {
      pattern("Straight Rock", 4, 4, 16, 0.0f,
              {{K, "X.......X.x.....|X.....x.X.x....."},
               {S, "....X.......X...|....X.......X..g"},
               {H, "x.o.x.o.x.o.x.o.|x.o.x.o.x.o.x..."},
               {O, "................|..............x."}}),
      pattern("Garage Rock", 4, 4, 16, 0.0f,
              {{K, "X.x...x.X.x.....|X.x...x.X...x.x."},
               {S, "....X.......X...|....X.......X..."},
               {O, "o...o...o...o...|o...o...o...o..."},
               {H, "..o...o...o...o.|..o...o...o...o."}}),
      pattern("Arena Rock", 4, 4, 16, 0.0f,
              {{K, "X.......X.......|X.......X.x.....|X.......X.......|X.....x.X......."},
               {S, "....X.......X...|....X.......X...|....X.......X...|....X.......XoxX"},
               {R, "x...o...x...o...|x...o...x...o...|x...o...x...o...|x...o..........."},
               {T, "................|................|................|........Xx......"},
               {L, "................|................|................|..........Xx...."},
               {A, "X...............|................|................|................"}}),
      pattern("Double Kick", 4, 4, 16, 0.0f,
              {{K, "Xxxxxxxxxxxxxxxx|XxxxxxxxxxxxXx.."},
               {S, "....X.......X...|....X.......X.XX"},
               {R, "X...x...X...x...|X...x...X...x..."}}),
      pattern("Gallop", 4, 4, 16, 0.0f,
              {{K, "X.xxX.xxX.xxX.xx|X.xxX.xxX.xxX..."},
               {S, "....X.......X...|....X.......X.xX"},
               {H, "x...x...x...x...|x...x...x...x..."}}),
      pattern("Thrash", 4, 4, 16, 0.0f,
              {{K, "X...X...X...X...|X...X...X...X.x."},
               {S, "..X...X...X...X.|..X...X...X...X."},
               {H, "x.x.x.x.x.x.x.x.|x.x.x.x.x.x.x.x."}}),
      // Twelve steps to the bar: the first and third of each three are the shuffle.
      pattern("Blues Shuffle", 4, 4, 12, 0.0f,
              {{K, "X.....X.x...|X.....X....x"},
               {S, "...X.....X..|...X.....X.g"},
               {R, "x.ox.ox.ox.o|x.ox.ox.ox.o"}}),
      pattern("Slow Blues 12/8", 12, 8, 12, 0.0f,
              {{K, "X.....X....o|X....xX....."},
               {S, "...X.....X..|...X.....X.g"},
               {H, "xooxooxooxoo|xooxooxooxoo"}}),
      pattern("Pocket Funk", 4, 4, 16, 0.12f,
              {{K, "X.x.......x..x..|X.x....x..x....."},
               {S, "....X..g.g..X..g|....X..g.g.gX.g."},
               {H, "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxo.."},
               {O, "................|..............x."}}),
      pattern("Syncopated Funk", 4, 4, 16, 0.0f,
              {{K, "X..x..x...x..x..|X..x..x.x....x.."},
               {S, ".g..X..g.g..X.g.|.g..X..g.g..Xg.g"},
               {H, "x.x.x.x.x...x.x.|x.x.x.x.x.x.x.x."},
               {O, "..........x.....|................"}}),
      pattern("Four on the Floor", 4, 4, 16, 0.0f,
              {{K, "X...X...X...X...|X...X...X...X..."},
               {C, "....x.......x...|....x.......x..."},
               {H, "o.g.o.g.o.g.o.g.|o.g.o.g.o.g.o.g."},
               {O, "..o...o...o...o.|..o...o...o...o."}}),
      pattern("Pop Ballad", 4, 4, 16, 0.0f,
              {{K, "X......x..x.....|X......x..x...o."},
               {M, "....x.......x...|....x.......x..."},
               {H, "x.o.x.o.x.o.x.o.|x.o.x.o.x.o.x.o."}}),
      pattern("Jazz Ride", 4, 4, 12, 0.0f,
              {{R, "X..X.xX..X.x|X..X.xX..X.x"},
               {H, "...X.....X..|...X.....X.."},
               {K, "o..g..o..g..|o..g.xo..g.."},
               {S, "........o...|.....o......"}}),
      pattern("Half-Time Heavy", 4, 4, 16, 0.0f,
              {{K, "X..x......x.....|X..x..x...x...x."},
               {S, "........X.......|........X......."},
               {A, "X...............|................"},
               {O, "....x...x...x...|x...x...x...x..."}}),
      pattern("Half-Time Shuffle", 4, 4, 12, 0.0f,
              {{K, "X....x......|X....x..x..."},
               {S, ".g..g.Xg..g.|.g..g.Xg..g."},
               {H, "x.xx.xx.xx.x|x.xx.xx.xx.x"}}),
      pattern("6/8 Ballad", 6, 8, 12, 0.0f,
              {{K, "X.........x.|X.......o.x."},
               {S, "......X.....|......X....g"},
               {H, "x.o.o.x.o.o.|x.o.o.x.o.o."}}),
  };
  // As the audience sees the kit.
  const auto pan = [&p](DrumVoice v, float where) { p.kit[static_cast<size_t>(v)].pan = where; };
  pan(H, 0.25f);
  pan(O, 0.25f);
  pan(M, 0.1f);
  pan(T, 0.2f);
  pan(L, -0.35f);
  pan(A, 0.45f);
  pan(R, -0.4f);
  return p;
}

void DrumProject::clamp() {
  if (patterns.size() > kMaxPatterns) patterns.resize(kMaxPatterns);
  for (auto& p : patterns) {
    p.beatsPerBar = std::clamp(p.beatsPerBar, 1, 32);
    p.beatUnit = p.beatUnit == 8 ? 8 : p.beatUnit == 2 ? 2 : 4;
    p.stepsPerBar = std::clamp(p.stepsPerBar, 1, DrumPattern::kMaxSteps);
    p.bars = std::clamp(p.bars, 1, DrumPattern::kMaxBars);
    p.swing = bounded(p.swing, 0.0f, 1.0f);
    for (auto& voice : p.steps)
      for (auto& s : voice) s.velocity = std::min<std::uint8_t>(s.velocity, 127);
  }
  if (song.size() > kMaxParts) song.resize(kMaxParts);
  if (patterns.empty()) song.clear();
  for (auto& part : song) {
    part.pattern = std::clamp(part.pattern, 0, static_cast<int>(patterns.size()) - 1);
    part.repeats = std::clamp(part.repeats, 1, 99);
  }
  for (auto& m : kit) m = {bounded(m.level, 0.0f, 2.0f), bounded(m.pan, -1.0f, 1.0f), bounded(m.tune, -12.0f, 12.0f), bounded(m.decay, 0.25f, 3.0f)};
}

juce::var DrumProject::toJson() const {
  auto object = copyOf(source);
  object->setProperty("version", kVersion);
  juce::Array<juce::var> patternList, parts;
  for (const auto& p : patterns) patternList.add(resoniq::toJson(p));
  for (const auto& part : song) {
    auto item = copyOf({});
    item->setProperty("pattern", part.pattern);
    item->setProperty("repeats", part.repeats);
    parts.add(item.get());
  }
  object->setProperty("patterns", patternList);
  object->setProperty("song", parts);
  auto mixes = copyOf(source.getProperty("kit", {}));
  for (int v = 0; v < kDrumVoices; ++v) {
    const auto& m = kit[static_cast<size_t>(v)];
    const auto name = drumVoiceName(static_cast<DrumVoice>(v));
    auto item = copyOf(mixes->getProperty(name));
    item->setProperty("level", m.level);
    item->setProperty("pan", m.pan);
    item->setProperty("tune", m.tune);
    item->setProperty("decay", m.decay);
    mixes->setProperty(name, item.get());
  }
  object->setProperty("kit", mixes.get());
  return object.get();
}

juce::Result DrumProject::fromJson(const juce::var& json, DrumProject& result) {
  const auto* list = json.getProperty("patterns", {}).getArray();
  const int version = whole(json, "version", 0);
  if (version < 1 || list == nullptr) return juce::Result::fail("This is not a drum pattern file, or it is damaged.");
  if (version > kVersion) return juce::Result::fail("This drum file was made by a newer version of Studio.");
  DrumProject p;
  p.source = json;
  for (const auto& item : *list) {
    if (!item.isObject()) return juce::Result::fail("A pattern in this drum file is damaged.");
    p.patterns.push_back(patternFrom(item));
  }
  if (const auto* parts = json.getProperty("song", {}).getArray())
    for (const auto& part : *parts) p.song.push_back({whole(part, "pattern", 0), whole(part, "repeats", 1)});
  for (int v = 0; v < kDrumVoices; ++v) {
    const auto m = json.getProperty("kit", {}).getProperty(drumVoiceName(static_cast<DrumVoice>(v)), {});
    p.kit[static_cast<size_t>(v)] = {number(m, "level", 1.0f), number(m, "pan", 0.0f), number(m, "tune", 0.0f), number(m, "decay", 1.0f)};
  }
  p.clamp();
  result = std::move(p);
  return juce::Result::ok();
}

juce::Result DrumProject::save(const juce::File& file) const {
  // Not File::replaceWithText: that swaps the file in even if the disk filled up half way.
  juce::TemporaryFile temp(file);
  const bool written = temp.getFile().appendText(juce::JSON::toString(toJson())) && temp.overwriteTargetFileWithTemporary();
  return written ? juce::Result::ok() : juce::Result::fail("Could not write " + file.getFullPathName());
}

juce::Result DrumProject::load(const juce::File& file, DrumProject& result) {
  if (!file.existsAsFile()) return juce::Result::fail("Could not find " + file.getFullPathName());
  juce::var json;
  const auto parsed = juce::JSON::parse(file.loadFileAsString(), json);
  return parsed.wasOk() ? fromJson(json, result) : juce::Result::fail("This drum file is damaged: " + parsed.getErrorMessage());
}

}  // namespace resoniq
