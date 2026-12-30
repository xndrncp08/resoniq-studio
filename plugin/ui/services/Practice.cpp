#include "Practice.h"

#include <algorithm>

namespace t3k::ui {

namespace {
constexpr const char* kPrefs = "studio.practice";
constexpr int kSaveMs = 400;
constexpr size_t kDrumSteps = 40;  // edits of the drums that can be taken back
constexpr int kMetreBeats = 32;

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields) {
  auto* o = new juce::DynamicObject();
  for (const auto& [name, value] : fields) o->setProperty(name, value);
  return o;
}

bool same(const resoniq::DrumPattern& a, const resoniq::DrumPattern& b) {
  const auto step = [](const resoniq::DrumPattern::Step& x, const resoniq::DrumPattern::Step& y) {
    return x.velocity == y.velocity && x.chance == y.chance;
  };
  return a.name == b.name && a.beatsPerBar == b.beatsPerBar && a.beatUnit == b.beatUnit && a.stepsPerBar == b.stepsPerBar &&
         a.bars == b.bars && a.swing == b.swing &&
         std::equal(a.steps.begin(), a.steps.end(), b.steps.begin(),
                    [&](const auto& x, const auto& y) { return std::equal(x.begin(), x.end(), y.begin(), step); });
}
}  // namespace

Practice::Practice(Studio& studio, UiPrefs& prefs, Toast& toast)
    : studio_(studio), prefs_(prefs), toast_(toast), builtIn_(resoniq::DrumProject::factory()), drums_(builtIn_) {
  if (!studio_.available()) return;
  restore();
  studio_.backend().addListener(this);
}

Practice::~Practice() {
  if (!studio_.available()) return;
  studio_.backend().removeListener(this);
  if (saver_.pending()) save();
}

void Practice::changed(bool keep) {
  if (keep) saver_.start(kSaveMs, [this] { save(); });
  listeners_.call([](Listener& l) { l.practiceChanged(); });
}

void Practice::studioControlPressed(const juce::String& id) {
  if (id == "transportPlay") studio_.togglePlay();
  else if (id == "transportRecord") studio_.toggleRecord();
  else if (id == "looperSwitch") stomp();
  else if (id == "looperStop") stopAllLoops();
  else if (id == "looperUndo") undoLoop();
  else if (id == "looperClear") canRestoreLoop(loop_) ? restoreLoop() : clearLoop();
  else if (id == "backingPlay") playSong();
}

void Practice::restore() {
  const auto all = prefs_.getJson(kPrefs);
  const auto click = all["click"], drums = all["drums"], looper = all["looper"], song = all["song"];
  const auto number = [](const juce::var& from, const char* name, double fallback) {
    return static_cast<double>(from.getProperty(name, fallback));
  };

  setClick({static_cast<float>(number(click, "level", click_.level)), static_cast<int>(number(click, "subdivision", 1)),
            static_cast<int>(number(click, "countIn", 1))});
  const auto accents = click["accents"].toString();
  for (int beat = 0; beat < std::min(kMetreBeats, accents.length()); ++beat)
    station().metronome.setAccent(beat, static_cast<Accent>(juce::jlimit(0, 2, static_cast<int>(accents[beat] - '0'))));

  if (resoniq::DrumProject kept; drums["project"].isObject() && resoniq::DrumProject::fromJson(drums["project"], kept).wasOk() &&
                                 kept.patterns.size() >= builtIn_.patterns.size())
    drums_ = std::move(kept);
  pattern_ = juce::jlimit(0, static_cast<int>(drums_.patterns.size()) - 1, static_cast<int>(number(drums, "pattern", 0)));
  drumLevel_ = static_cast<float>(number(drums, "level", drumLevel_));
  songMode_ = static_cast<bool>(drums["songMode"]) && !drums_.song.empty();
  sendDrums();

  setBarQuantise(static_cast<bool>(looper["bar"]));
  for (int i = 0; i < resoniq::Looper::kTracks; ++i) {
    auto& loop = loops_[static_cast<size_t>(i)];
    if (i < looper["levels"].size()) loop.level = static_cast<float>(looper["levels"][i]);
    if (i < looper["pans"].size()) loop.pan = static_cast<float>(looper["pans"][i]);
    setLoopSettings(i, loop);
  }

  if (const auto path = song["file"].toString(); juce::File::isAbsolutePath(path)) song_.file = juce::File(path);
  song_.level = static_cast<float>(number(song, "level", song_.level));
  song_.speed = number(song, "speed", 1.0);
  song_.semitones = number(song, "semitones", 0.0);
  song_.loopStart = number(song, "loopStart", 0.0);
  song_.loopEnd = number(song, "loopEnd", 0.0);
  song_.loopOn = static_cast<bool>(song["loopOn"]);
  sendSong({});
  setSongFollows(false);
  saver_.cancel();
}

void Practice::save() {
  juce::String accents;
  for (int beat = 0; beat < kMetreBeats; ++beat) accents << static_cast<int>(station().metronome.accent(beat));
  juce::Array<juce::var> levels, pans;
  for (const auto& loop : loops_) {
    levels.add(loop.level);
    pans.add(loop.pan);
  }
  // As they came, the patterns need no copy, and keep up with a newer Studio's.
  const bool edited = drums_.patterns.size() != builtIn_.patterns.size() || !drums_.song.empty() ||
                      !std::equal(drums_.patterns.begin(), drums_.patterns.end(), builtIn_.patterns.begin(), same);
  prefs_.setJson(kPrefs, object({
      {"click", object({{"level", click_.level}, {"subdivision", click_.subdivision}, {"countIn", click_.countIn},
                        {"accents", accents}})},
      {"drums", object({{"project", edited ? drums_.toJson() : juce::var()}, {"pattern", pattern_}, {"level", drumLevel_},
                        {"songMode", songMode_}})},
      {"looper", object({{"bar", barQuantise_}, {"levels", levels}, {"pans", pans}})},
      {"song", object({{"file", song_.file.getFullPathName()}, {"level", song_.level}, {"speed", song_.speed},
                       {"semitones", song_.semitones}, {"loopStart", song_.loopStart}, {"loopEnd", song_.loopEnd},
                       {"loopOn", song_.loopOn}})},
  }));
}

// --- Metronome -----------------------------------------------------------------

void Practice::setClick(const Click& wanted) {
  click_ = {juce::jlimit(0.0f, 2.0f, wanted.level), juce::jlimit(1, 4, wanted.subdivision), juce::jlimit(0, 4, wanted.countIn)};
  auto& metronome = station().metronome;
  metronome.setLevel(click_.level);
  metronome.setSubdivision(static_cast<resoniq::Metronome::Subdivision>(click_.subdivision));
  metronome.setCountInBars(click_.countIn);
  changed();
}

bool Practice::clickSounds() const { return station().metronome.currentBeat() >= 0 || station().metronome.isCountingIn(); }

void Practice::startClick() {
  station().metronome.setFreeRun(true);
  station().metronome.setOn(true);
  changed(false);
}

void Practice::stopClick() {
  station().metronome.setFreeRun(false);
  station().metronome.setOn(false);
  changed(false);
}

void Practice::setAccent(int beat, Accent accent) {
  station().metronome.setAccent(beat, accent);
  changed();
}

void Practice::setMetre(int beatsPerBar, int beatUnit) {
  auto tempo = studio_.tempo();
  if (tempo.beatsPerBar == beatsPerBar && tempo.beatUnit == beatUnit) return;
  tempo.beatsPerBar = beatsPerBar;
  tempo.beatUnit = beatUnit;
  studio_.setTempo(tempo);
}

void Practice::tap(double seconds) {
  const double bpm = tapTempo_.tap(seconds);
  if (bpm <= 0.0) {
    tapGesture_ = juce::Uuid().toString();  // a new run of taps, one step to undo
    return;
  }
  auto tempo = studio_.tempo();
  // The foot taps beats; the tempo counts quarter notes.
  tempo.bpm = std::round(bpm * 4.0 / tempo.beatUnit * 10.0) / 10.0;
  studio_.setTempo(tempo, tapGesture_);
}

// --- Drums ---------------------------------------------------------------------

void Practice::sendDrums() {
  auto& drums = station().drums;
  drums.setProject(drums_);
  drums.selectPattern(pattern_);
  drums.setLevel(drumLevel_);
  drums.setSongMode(songMode_);
}

void Practice::choosePattern(int index) {
  pattern_ = juce::jlimit(0, static_cast<int>(drums_.patterns.size()) - 1, index);
  station().drums.selectPattern(pattern_);
  matchMetre();
  changed();
}

bool Practice::metreAgrees() const {
  const auto tempo = studio_.tempo();
  const auto& p = shownPattern();
  return tempo.beatsPerBar == p.beatsPerBar && tempo.beatUnit == p.beatUnit;
}

void Practice::matchMetre() { setMetre(shownPattern().beatsPerBar, shownPattern().beatUnit); }

void Practice::editDrums(const std::function<void(resoniq::DrumProject&)>& edit, const juce::String& gesture) {
  if (gesture.isEmpty() || gesture != drumGesture_) {
    if (drumsBefore_.size() == kDrumSteps) drumsBefore_.erase(drumsBefore_.begin());
    drumsBefore_.push_back(drums_);
  }
  drumGesture_ = gesture;
  edit(drums_);
  drums_.clamp();
  pattern_ = std::min(pattern_, static_cast<int>(drums_.patterns.size()) - 1);
  songMode_ = songMode_ && !drums_.song.empty();
  sendDrums();
  changed();
}

void Practice::undoDrums() {
  if (drumsBefore_.empty()) return;
  drums_ = std::move(drumsBefore_.back());
  drumsBefore_.pop_back();
  drumGesture_.clear();
  pattern_ = std::min(pattern_, static_cast<int>(drums_.patterns.size()) - 1);
  songMode_ = songMode_ && !drums_.song.empty();
  sendDrums();
  changed();
}

bool Practice::isEdited(int index) const {
  const auto i = static_cast<size_t>(index);
  return isBuiltIn(index) && !same(drums_.patterns[i], builtIn_.patterns[i]);
}

void Practice::resetPattern() {
  if (const auto i = static_cast<size_t>(pattern_); isEdited(pattern_))
    editDrums([&](resoniq::DrumProject& d) { d.patterns[i] = builtIn_.patterns[i]; });
}

void Practice::copyPattern() {
  if (drums_.patterns.size() >= static_cast<size_t>(resoniq::DrumProject::kMaxPatterns)) {
    toast_.show("There is no room for more patterns.");
    return;
  }
  auto copy = shownPattern();
  const auto base = copy.name.upToLastOccurrenceOf(" ", false, false).isNotEmpty() && copy.name.getTrailingIntValue() > 1
                        ? copy.name.upToLastOccurrenceOf(" ", false, false)
                        : copy.name;
  const auto taken = [this](const juce::String& name) {
    return std::any_of(drums_.patterns.begin(), drums_.patterns.end(), [&](const auto& p) { return p.name == name; });
  };
  for (int n = 2; taken(copy.name); ++n) copy.name = base + " " + juce::String(n);
  pattern_ = static_cast<int>(drums_.patterns.size());
  editDrums([&](resoniq::DrumProject& d) { d.patterns.push_back(copy); });
}

void Practice::deletePattern() {
  if (isBuiltIn(pattern_)) return;
  editDrums([gone = pattern_](resoniq::DrumProject& d) {
    d.patterns.erase(d.patterns.begin() + gone);
    std::erase_if(d.song, [gone](const auto& part) { return part.pattern == gone; });
    for (auto& part : d.song) part.pattern -= part.pattern > gone ? 1 : 0;
  });
}

void Practice::setDrumLevel(float level) {
  drumLevel_ = level;
  station().drums.setLevel(level);
  changed();
}

void Practice::setSongMode(bool on) {
  if (on && drums_.song.empty()) editDrums([this](resoniq::DrumProject& d) { d.song = {{pattern_, 4}}; });
  songMode_ = on;
  station().drums.setSongMode(on);
  changed();
}

// --- Looper --------------------------------------------------------------------

Practice::LoopState Practice::loopState(int track) const {
  return cleared_[static_cast<size_t>(track)] ? LoopState::empty : station().looper.state(track);
}

bool Practice::hasLoop(int track) const {
  const auto state = loopState(track);
  return state == LoopState::playing || state == LoopState::overdubbing || state == LoopState::stopped;
}

void Practice::selectLoop(int track) {
  loop_ = juce::jlimit(0, resoniq::Looper::kTracks - 1, track);
  changed(false);
}

void Practice::setLoopSettings(int track, const Loop& wanted) {
  auto& loop = loops_[static_cast<size_t>(track)];
  loop = {juce::jlimit(0.0f, 2.0f, wanted.level), juce::jlimit(-1.0f, 1.0f, wanted.pan), wanted.reverse, wanted.half};
  auto& looper = station().looper;
  looper.setLevel(track, loop.level);
  looper.setPan(track, loop.pan);
  looper.setReverse(track, loop.reverse);
  looper.setHalfSpeed(track, loop.half);
  changed();
}

void Practice::setBarQuantise(bool on) {
  barQuantise_ = on;
  station().looper.setBarQuantise(on);
  changed();
}

void Practice::stomp() {
  auto& looper = station().looper;
  switch (loopState(loop_)) {
    case LoopState::empty:
      // Cleared loops go for good now: they would still set the new one's length.
      forgetCleared();
      looper.record(loop_);
      break;
    case LoopState::waiting: looper.stop(loop_); break;
    case LoopState::recording:
    case LoopState::overdubbing:
    case LoopState::stopped: looper.play(loop_); break;
    case LoopState::playing:
      if (loopSettings(loop_).half) toast_.show("Half speed cannot be overdubbed.");
      else looper.overdub(loop_);
      break;
  }
  changed(false);
}

void Practice::stopLoop() {
  if (cleared_[static_cast<size_t>(loop_)]) return;
  station().looper.stop(loop_);
  changed(false);
}

bool Practice::anyLoopRuns() const {
  for (int i = 0; i < resoniq::Looper::kTracks; ++i)
    if (const auto state = loopState(i); state != LoopState::empty && state != LoopState::stopped) return true;
  return false;
}

void Practice::stopAllLoops() {
  const bool stop = anyLoopRuns();
  for (int i = 0; i < resoniq::Looper::kTracks; ++i)
    if (loopState(i) != LoopState::empty) stop ? station().looper.stop(i) : station().looper.play(i);
  changed(false);
}

void Practice::undoLoop() {
  if (hasLoop(loop_)) station().looper.undo(loop_);
  changed(false);
}

void Practice::redoLoop() {
  if (hasLoop(loop_)) station().looper.redo(loop_);
  changed(false);
}

void Practice::clearLoop() {
  const auto state = loopState(loop_);
  if (state == LoopState::empty) return;
  station().looper.stop(loop_);
  // One that is still being recorded is over with this, but kept all the same.
  cleared_[static_cast<size_t>(loop_)] = state != LoopState::waiting;
  changed(false);
}

void Practice::restoreLoop() {
  cleared_[static_cast<size_t>(loop_)] = false;
  changed(false);
}

void Practice::forgetCleared() {
  for (int i = 0; i < resoniq::Looper::kTracks; ++i) {
    if (!std::exchange(cleared_[static_cast<size_t>(i)], false)) continue;
    station().looper.clear(i);
    auto fresh = loops_[static_cast<size_t>(i)];
    fresh.reverse = fresh.half = false;
    setLoopSettings(i, fresh);
  }
}

bool Practice::saveLoop(const juce::File& file, bool allOfThem) {
  // shortcut: writes on the message thread, as the engine asks (one loop 20 ms, a mix that is long in
  // coming round 1 to 2 s), until Looper can export while the device is being changed.
  const auto& looper = station().looper;
  const auto result = allOfThem ? looper.exportMix(file) : looper.exportTrack(loop_, file);
  toast_.show(result.wasOk() ? "Saved " + file.getFileName() : result.getErrorMessage());
  return result.wasOk();
}

bool Practice::loopToTrack() {
  if (studio_.data() == nullptr && !studio_.create(juce::Time::getCurrentTime().formatted("%Y-%m-%d Session"))) return false;
  const double rate = station().sampleRate();
  if (const double wanted = studio_.data()->sampleRate; std::abs(wanted - rate) > 0.5) {
    toast_.show("This session is at " + juce::String(wanted) + " Hz, the loop at " + juce::String(rate) + " Hz.");
    return false;
  }
  const auto file = station().session()->audioFolder().getNonexistentChildFile("Loop " + juce::String(loop_ + 1), ".wav");
  if (const auto result = station().looper.exportTrack(loop_, file); result.failed()) {
    toast_.show(result.getErrorMessage());
    return false;
  }
  const auto length = station().looper.length(loop_);
  const auto tempo = studio_.tempo();
  const double bar = tempo.samplesPerBeat(rate) * tempo.beatsPerBar;
  const auto start = static_cast<std::int64_t>(std::llround(std::floor(static_cast<double>(studio_.position()) / bar) * bar));
  const bool placed = studio_.edit("Loop to track", [&](resoniq::SessionData& d) {
    resoniq::Take take;
    take.id = resoniq::newId();
    take.name = file.getFileNameWithoutExtension();
    take.wet.file = file.getFileName();
    take.length = length;
    const auto track = resoniq::addTrack(d, resoniq::TrackKind::audio, take.name);
    return resoniq::placeTakes(d, track, start, start + length, {take}, 0).isNotEmpty();
  });
  if (placed) toast_.show(file.getFileNameWithoutExtension() + " is now a track.");
  return placed;
}

// --- Backing track ---------------------------------------------------------------

bool Practice::openSong(const juce::File& file) {
  auto& backing = station().backing;
  backing.stop();
  const auto result = file.existsAsFile() ? backing.load(file) : juce::Result::fail("Could not find " + file.getFileName() + ".");
  songError_ = result.getErrorMessage();
  if (const auto before = song_; file != song_.file) {
    song_ = {file, song_.level};
    sendSong(before);
  }
  changed();
  return result.wasOk();
}

void Practice::reopenSong() {
  if (song_.file != juce::File() && !hasSong() && songError_.isEmpty()) openSong(song_.file);
}

void Practice::closeSong() {
  station().backing.stop();
  station().backing.unload();
  songError_.clear();
  const auto before = song_;
  song_ = {{}, song_.level};
  sendSong(before);
  changed();
}

void Practice::sendSong(const Song& before) {
  // Everything but the level makes the player read ahead anew, so only what changed is sent.
  auto& backing = station().backing;
  const auto loop = [](const Song& s) { return s.loopOn ? std::pair(s.loopStart, s.loopEnd) : std::pair(0.0, 0.0); };
  backing.setLevel(song_.level);
  if (song_.speed != before.speed) backing.setSpeed(song_.speed);
  if (song_.semitones != before.semitones) backing.setTranspose(song_.semitones);
  if (loop(song_) != loop(before)) backing.setLoop(loop(song_).first, loop(song_).second);
}

void Practice::setSong(const Song& wanted) {
  const double place = songPosition();
  const auto before = std::exchange(song_, wanted);
  song_.file = before.file;
  sendSong(before);
  // On the timeline another speed is another place; stay at the one heard.
  if (song_.speed != before.speed && songFollows_ && hasSong()) seekSong(place);
  changed();
}

void Practice::setSongFollows(bool follow) {
  songFollows_ = follow;
  auto& backing = station().backing;
  backing.stop();
  backing.setLocked(follow);
  backing.setStartOffset(0.0);
  changed(false);
}

bool Practice::songPlays() const {
  return hasSong() && (songFollows_ ? studio_.isPlaying() || studio_.isStarting() : station().backing.isPlaying());
}

void Practice::playSong() {
  if (!hasSong()) return;
  if (songPlays()) {
    if (songFollows_) studio_.togglePlay();
    else station().backing.stop();
  } else if (songFollows_ && click_.countIn > 0) {
    station().metronome.startWithCountIn(false);
  } else if (songFollows_) {
    studio_.togglePlay();
  } else {
    station().backing.play();
  }
  changed(false);
}

double Practice::songPosition() const { return station().backing.positionSeconds(); }

void Practice::seekSong(double seconds) {
  auto& backing = station().backing;
  seconds = juce::jlimit(0.0, backing.lengthSeconds(), seconds);
  if (!songFollows_) {
    backing.seek(seconds);
  } else if (station().isRecording()) {
    // The timeline may not jump under a recording, so the song moves along it.
    backing.setStartOffset(seconds - static_cast<double>(studio_.position()) / station().sampleRate() * song_.speed);
  } else {
    backing.setStartOffset(0.0);
    station().seek(static_cast<std::int64_t>(std::llround(seconds / song_.speed * station().sampleRate())));
  }
  changed(false);
}

}  // namespace t3k::ui
