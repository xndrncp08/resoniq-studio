#include "Studio.h"

namespace t3k::ui {

namespace {
constexpr const char* kRecent = "studio.recentSessions";
constexpr int kRecentKept = 12;
constexpr int kNewLoopBars = 4;
}  // namespace

Studio::Studio(Backend& backend, UiClock& clock, UiPrefs& prefs, AudioDeviceStore& device, Toast& toast)
    : backend_(backend), clock_(clock), prefs_(prefs), device_(device), toast_(toast), station_(backend.workstation()) {
  if (!available()) return;
  station_->onChange = [this] { changed(); };
  seen_ = state();
  clock_.addListener(this);
}

Studio::~Studio() {
  if (!available()) return;
  clock_.removeListener(this);
  station_->onChange = nullptr;
}

Studio::State Studio::state() const {
  const auto tempo = station_->transport.tempo();
  return {isPlaying(), isRecording(), isStarting(), station_->metronome.isOn(), station_->drums.isOn(), tempo.bpm, tempo.beatsPerBar, tempo.beatUnit};
}

void Studio::tick() {
  if (const auto notice = station_->takeNotice(); notice.isNotEmpty()) toast_.show(notice);
  if (const auto now = state(); now != seen_) changed();
  if (const auto now = position(); now != shown_) {
    shown_ = now;
    listeners_.call([](Listener& l) { l.playHeadMoved(); });
  }
}

void Studio::changed() {
  seen_ = state();
  listeners_.call([](Listener& l) { l.studioChanged(); });
}

bool Studio::report(const juce::Result& result) {
  if (result.failed()) toast_.show(result.getErrorMessage());
  return result.wasOk();
}

void Studio::togglePlay() {
  if (isPlaying() || isStarting()) station_->stop();
  else station_->play();
  changed();
}

void Studio::toggleRecord() {
  if (isRecording() || isStarting()) {
    station_->stop();
    changed();
    return;
  }
  // Muted here means that the engine hears nothing at all.
  if (device_.state() && !device_.state()->hearYourself) {
    toast_.show("Turn on Hear Yourself to record.");
    return;
  }
  if (station_->session() == nullptr && !create(juce::Time::getCurrentTime().formatted("%Y-%m-%d Session"))) return;
  resoniq::Workstation::Source source;
  if (report(backend_.recordingSource(source))) report(station_->record(source));
  changed();
}

void Studio::toggleLoop() {
  auto range = station_->loop();
  range.on = !range.on;
  if (range.on && range.end <= range.start) {
    const auto t = tempo();
    const double bar = t.samplesPerBeat(station_->sampleRate()) * t.beatsPerBar;
    range.start = static_cast<std::int64_t>(std::floor(static_cast<double>(position()) / bar) * bar);
    range.end = range.start + static_cast<std::int64_t>(bar * kNewLoopBars);
  }
  station_->setLoop(range);
  changed();
}

void Studio::setTempo(resoniq::Tempo tempo, const juce::String& gesture) {
  tempo.bpm = juce::jlimit(20.0, 400.0, tempo.bpm);
  station_->setTempo(tempo, gesture);
  changed();
}

juce::String Studio::positionText(bool bars) const {
  const double rate = station_->sampleRate(), at = static_cast<double>(position());
  const auto two = [](int n) { return juce::String(n).paddedLeft('0', 2); };
  if (!bars) {
    const int hundredths = static_cast<int>(at / rate * 100.0);
    return juce::String(hundredths / 6000) + ":" + two(hundredths / 100 % 60) + "." + two(hundredths % 100);
  }
  const auto t = tempo();
  const double beats = at / t.samplesPerBeat(rate);
  const int beat = static_cast<int>(beats);
  return juce::String(beat / t.beatsPerBar + 1) + "." + juce::String(beat % t.beatsPerBar + 1) + "." +
         two(static_cast<int>((beats - beat) * 100.0));
}

std::shared_ptr<const resoniq::SessionData> Studio::data() const {
  auto* session = available() ? station_->session() : nullptr;
  return session != nullptr ? session->data() : nullptr;
}

juce::String Studio::sessionName() const {
  auto* session = available() ? station_->session() : nullptr;
  return session != nullptr ? session->folder().getFileName() : juce::String();
}

bool Studio::create(const juce::String& name) {
  const auto home = backend_.sessionsFolder();
  const auto folder = home.getNonexistentChildFile(juce::File::createLegalFileName(name.trim()), {});
  if (!report(home.createDirectory()) || !report(station_->create(folder))) return false;
  remember(folder);
  return true;
}

bool Studio::open(const juce::File& folder) {
  if (!report(station_->open(folder))) return false;
  remember(folder);
  return true;
}

bool Studio::restore(const juce::File& backup) {
  auto* session = available() ? station_->session() : nullptr;
  return session != nullptr && report(station_->open(juce::File(session->folder()), backup));
}

bool Studio::close() { return report(station_->close()); }

bool Studio::edit(const juce::String& name, const std::function<bool(resoniq::SessionData&)>& change, const juce::String& gesture) {
  return station_->session() != nullptr && station_->session()->perform(name, change, gesture);
}

bool Studio::undo() { return data() != nullptr && station_->session()->undo(); }
bool Studio::redo() { return data() != nullptr && station_->session()->redo(); }

juce::Array<juce::File> Studio::recentSessions() const {
  juce::Array<juce::File> found;
  const auto kept = prefs_.getJson(kRecent);
  for (int i = 0; i < kept.size(); ++i) {
    const auto path = kept[i].toString();
    if (juce::File::isAbsolutePath(path) && juce::File(path).isDirectory()) found.add(juce::File(path));
  }
  return found;
}

void Studio::remember(const juce::File& folder) {
  auto list = recentSessions();
  list.removeAllInstancesOf(folder);
  list.insert(0, folder);
  juce::Array<juce::var> paths;
  for (int i = 0; i < std::min(kRecentKept, list.size()); ++i) paths.add(list[i].getFullPathName());
  prefs_.setJson(kRecent, paths);
}

}  // namespace t3k::ui
