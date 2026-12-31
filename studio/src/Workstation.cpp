#include "studio/Workstation.h"

namespace resoniq {

namespace {
constexpr juce::uint32 kLongestWaitMs = 1500;  // for the disk, before playing anyway
constexpr juce::uint32 kAutosaveMs = 10000;
}  // namespace

Workstation::Workstation() { drums.setOn(false); }

Workstation::~Workstation() {
  onChange = nullptr;
  stop();
  close();
}

void Workstation::prepare(double sampleRate, int maxBlock) {
  rate = sampleRate;
  transport.prepare(sampleRate);
  metronome.prepare(sampleRate, maxBlock);
  drums.prepare(sampleRate, maxBlock);
  looper.prepare(sampleRate, maxBlock);
  backing.prepare(sampleRate, maxBlock);
  microscope.prepare(sampleRate);
  tap.prepare(static_cast<int>(2.0 * sampleRate));
  comparison.prepare(sampleRate);
  player.prepare(sampleRate, maxBlock);
  for (auto* buffers : {&dry, &wet, &mix})
    for (auto& b : *buffers) b.assign(static_cast<std::size_t>(std::max(1, maxBlock)), 0.0f);
  captured = 0;
  prepared.store(true);
}

void Workstation::captureInput(const float* const* in, int numChannels, int numSamples) noexcept {
  captured = 0;
  if (numChannels < 1 || numSamples > static_cast<int>(dry[0].size())) return;
  for (std::size_t c = 0; c < dry.size(); ++c)
    std::copy_n(in[numChannels > 1 ? c : 0], numSamples, dry[c].data());
  captured = numSamples;
  capturedChannels = numChannels > 1 ? 2 : 1;
}

void Workstation::process(float* const* out, int numChannels, int numSamples) noexcept {
  // Never in practice: the device promised a size. The rig is still heard.
  if (numChannels < 1 || captured != numSamples) return;
  for (std::size_t c = 0; c < wet.size(); ++c) {
    std::copy_n(out[numChannels > 1 ? c : 0], numSamples, wet[c].data());
    std::fill_n(mix[c].data(), numSamples, 0.0f);
  }
  const float* const played[]{dry[0].data(), dry[1].data()};
  const float* const heard[]{wet[0].data(), wet[1].data()};
  if (watchesInput.load()) {
    microscope.push(played, capturedChannels, numSamples);
  } else {
    microscope.pushReference(played, capturedChannels, numSamples);
    microscope.push(heard, 2, numSamples);
  }
  tap.pushReference(played, capturedChannels, numSamples);
  tap.push(heard, 2, numSamples);

  std::array<RecordFeed, kMaxArmed> feeds;
  feeds.fill({{played[0], played[1]}, {heard[0], heard[1]}});
  metronome.drive(transport, numSamples, [&](const Segment& s) {
    player.process(s, mix[0].data() + s.offset, mix[1].data() + s.offset);
    recorder.process(s, feeds.data(), kMaxArmed);
    looper.process(s, heard, 2, out, numChannels);
    drums.process(s, out, numChannels);
    backing.process(s, out, numChannels);
    metronome.process(s, out, numChannels);
  });
  for (int i = 0; i < numSamples; ++i)
    practice::addFrame(out, numChannels, i, mix[0][static_cast<std::size_t>(i)], mix[1][static_cast<std::size_t>(i)]);
  comparison.process(out, numChannels, numSamples);
}

void Workstation::watchInput(bool on) noexcept {
  watchesInput.store(on);
  microscope.setEnabled(microscope.isEnabled());
}

void Workstation::update() {
  if (prepared.exchange(false)) sync();
  player.update();
  comparison.collect();
  const auto now = juce::Time::getMillisecondCounter();
  if (waitingToPlay && (player.isReady(transport.position()) || now - waitingSince > kLongestWaitMs)) {
    waitingToPlay = false;
    transport.play();
  }
  if (recorder.isRunning())
    if (const auto error = recorder.error(); error.isNotEmpty()) {
      stop();
      notice = "Recording stopped: " + error;
    }
  if (current != nullptr && now - savedAt > kAutosaveMs) {
    savedAt = now;
    if (const auto r = current->autosave(); r.failed()) notice = r.getErrorMessage();
  }
}

juce::Result Workstation::create(const juce::File& folder) {
  std::unique_ptr<Session> made;
  if (const auto r = Session::create(folder, rate, made); r.failed()) return r;
  if (const auto r = close(); r.failed()) return r;
  // What was set up to practise with carries over.
  made->perform("Set up", [&](SessionData& d) {
    d.tempo = transport.tempo();
    d.loop = freeLoop;
    return true;
  });
  adopt(std::move(made));
  return current->save();
}

juce::Result Workstation::open(const juce::File& folder, const juce::File& version) {
  // An open session is written to its folder first, or it would be read as it
  // was before.
  if (version != juce::File())
    if (const auto r = close(); r.failed()) return r;
  std::unique_ptr<Session> opened;
  const auto autosave = version != juce::File() ? juce::File() : Session::newerAutosave(folder);
  if (const auto r = Session::open(folder, opened, version != juce::File() ? version : autosave); r.failed()) return r;
  if (const auto r = close(); r.failed()) return r;
  if (autosave != juce::File()) notice = "Brought back changes that had not been saved.";
  for (const auto& cutOff : Recorder::unfinished(*opened)) {
    const auto r = Recorder::recover(*opened, cutOff);
    notice = r.wasOk() ? "Brought back a recording that was cut off." : r.getErrorMessage();
  }
  if (const auto missing = opened->missingAudio(); !missing.isEmpty())
    notice = "Missing audio: " + missing.joinIntoString(", ");
  adopt(std::move(opened));
  return juce::Result::ok();
}

juce::Result Workstation::close() {
  if (current == nullptr) return juce::Result::ok();
  stop();
  if (current->isDirty())
    if (const auto r = current->save(); r.failed()) return r;
  freeLoop = current->data()->loop;
  SessionData nothing;
  nothing.sampleRate = rate;
  player.setSession(std::make_shared<const SessionData>(std::move(nothing)), {});
  adopt(nullptr);
  return juce::Result::ok();
}

void Workstation::adopt(std::unique_ptr<Session> next) {
  current = std::move(next);
  if (current != nullptr) {
    current->onChange = [this] { sync(); };
    transport.seek(0);
  }
  sync();
}

void Workstation::sync() {
  const auto range = loop();
  const auto start = range.on ? range.start : 0, end = range.on ? range.end : 0;
  transport.setLoop(start, end);
  backing.setTimelineLoop(start, end);
  if (current != nullptr) {
    transport.setTempo(current->data()->tempo);
    if (const auto r = player.setSession(current->data(), current->audioFolder()); r.failed()) notice = r.getErrorMessage();
  }
  if (onChange) onChange();
}

void Workstation::audition(std::shared_ptr<const SessionData> other) {
  if (current == nullptr || other == nullptr) return sync();
  transport.setLoop(other->loop.on ? other->loop.start : 0, other->loop.on ? other->loop.end : 0);
  if (const auto r = player.setSession(std::move(other), current->audioFolder()); r.failed()) notice = r.getErrorMessage();
}

void Workstation::play() {
  if (transport.isPlaying() || isStarting()) return;
  if (current == nullptr || player.isReady(transport.position())) {
    transport.play();
    return;
  }
  waitingToPlay = true;
  waitingSince = juce::Time::getMillisecondCounter();
}

void Workstation::stop() {
  waitingToPlay = false;
  metronome.cancelCountIn();
  transport.stop();
  finishRecording();
}

void Workstation::seek(std::int64_t position) {
  if (!isRecording()) transport.seek(position);
}

juce::Result Workstation::record(const Source& source) {
  if (current == nullptr) return juce::Result::fail("Open a session to record into.");
  if (isRecording()) return juce::Result::ok();
  if (const auto wanted = current->data()->sampleRate; std::abs(wanted - rate) > 0.5)
    return juce::Result::fail("This session is at " + juce::String(wanted) + " Hz. Set the interface to that rate to record.");
  waitingToPlay = false;
  metronome.cancelCountIn();
  transport.stop();
  const auto armed = [this] {
    std::vector<RecordTrack> tracks;
    for (const auto& t : current->data()->tracks)
      if (t.arm && t.kind != TrackKind::bus && static_cast<int>(tracks.size()) < kMaxArmed) {
        auto& track = tracks.emplace_back();
        track.trackId = t.id;
        track.diChannels = t.kind == TrackKind::guitar ? 1 : 0;
      }
    return tracks;
  };
  RecordOptions options;
  options.tracks = armed();
  if (options.tracks.empty()) {
    current->perform("New track", [](SessionData& d) {
      findTrack(d, addTrack(d, TrackKind::guitar, "Guitar"))->arm = true;
      return true;
    });
    options.tracks = armed();
  }
  for (auto& t : options.tracks) {
    t.wetLatencySamples = source.rigLatencySamples;
    t.rig = source.rig;
  }
  options.roundTripSamples = source.roundTripSamples;
  if (const auto r = recorder.start(*current, options); r.failed()) return r;
  metronome.startWithCountIn(true);
  return juce::Result::ok();
}

void Workstation::finishRecording() {
  if (!recorder.isRunning()) return;
  const auto lost = recorder.lostSamples();
  if (const auto r = recorder.finish(*current); r.failed()) notice = r.getErrorMessage();
  else if (lost > 0) notice = "The disk was too slow: " + juce::String(static_cast<double>(lost) / rate, 2) + " s are missing.";
  if (const auto r = current->save(); r.failed()) notice = r.getErrorMessage();
}

void Workstation::setTempo(const Tempo& tempo, const juce::String& gesture) {
  if (current == nullptr) transport.setTempo(tempo);
  else current->perform("Tempo", [&](SessionData& d) { d.tempo = tempo; return true; }, gesture);
}

void Workstation::setLoop(const TimeRange& range, const juce::String& gesture) {
  if (current != nullptr) {
    current->perform("Loop", [&](SessionData& d) { d.loop = range; return true; }, gesture);
    return;
  }
  freeLoop = range;
  sync();
}

}  // namespace resoniq
