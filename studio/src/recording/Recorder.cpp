#include "studio/recording/Recorder.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

#include "RecordingLog.h"
#include "studio/recording/SafeFile.h"
#include "studio/recording/WavFile.h"

namespace resoniq {

using rec::RecordingLog;

namespace {

struct Event {
  enum Kind { begin, end, gap } kind{begin};
  std::int64_t at{0};     // samples captured when it happened
  std::int64_t value{0};  // begin: timeline position. gap: samples lost
};

// Once the takes are in a file that will be read again, the log has done its work.
juce::Result settle(Session& session, const juce::File& log) {
  const auto saved = session.autosave();
  if (saved.wasOk()) log.deleteFile();
  return saved;
}

}  // namespace

struct Recorder::Run : juce::Thread {
  Run() : juce::Thread("Studio recorder") {}
  ~Run() override { stopThread(-1); }

  // ---- audio thread ----

  void capture(const Segment& s, const RecordFeed* feeds, int numFeeds) noexcept {
    if (done.load()) return;
    const bool stopping = stopRequested.load() || broken.load();
    const bool rolling = s.recording && !stopping;
    int from = 0;
    while (from < s.length) {
      const auto position = s.position + (s.playing ? from : 0);
      const bool wanted = rolling && position >= punchIn && position < punchOut;
      // Up to the next edge of the punch range, if it lies in this segment.
      auto stretch = static_cast<std::int64_t>(s.length - from);
      if (rolling && position < punchIn) stretch = std::min(stretch, punchIn - position);
      if (wanted) stretch = std::min(stretch, punchOut - position);
      const int n = static_cast<int>(stretch);
      if (wanted) {
        if (!open || position != nextPosition) note({Event::begin, captured, position});
        open = true;
        nextPosition = position + n;
        tailLeft = tail;
        push(s, feeds, numFeeds, from, n);
      } else {
        if (open) note({Event::end, captured, 0});
        open = false;
        // What was played last is still on its way through the converters and the rig.
        const int late = std::min(n, tailLeft);
        tailLeft -= late;
        if (late > 0) push(s, feeds, numFeeds, from, late);
      }
      from += n;
    }
    if (stopping && !open && tailLeft == 0) {
      noteGap();
      done.store(true);
    }
  }

  void push(const Segment& s, const RecordFeed* feeds, int numFeeds, int from, int n) noexcept {
    if (fifo.getFreeSpace() < n) {
      lost.fetch_add(n);
      gapLength += n;
    } else {
      noteGap();
      int start1, size1, start2, size2;
      fifo.prepareToWrite(n, start1, size1, start2, size2);
      int channel = 0;
      const auto copy = [&](const float* const* source, int numChannels) {
        for (int c = 0; c < numChannels; ++c, ++channel) {
          if (source == nullptr || source[c] == nullptr) {
            ring.clear(channel, start1, size1);
            ring.clear(channel, start2, size2);
          } else {
            const auto* in = source[c] + s.offset + from;
            ring.copyFrom(channel, start1, in, size1);
            if (size2 > 0) ring.copyFrom(channel, start2, in + size1, size2);
          }
        }
      };
      for (std::size_t t = 0; t < log.entries.size(); ++t) {
        const bool fed = static_cast<int>(t) < numFeeds;
        copy(fed ? feeds[t].di : nullptr, log.entries[t].track.diChannels);
        copy(fed ? feeds[t].wet : nullptr, log.entries[t].track.wetChannels);
      }
      fifo.finishedWrite(n);
    }
    captured += n;
  }

  void noteGap() noexcept {
    if (gapLength > 0) note({Event::gap, captured - gapLength, gapLength});
    gapLength = 0;
  }

  void note(Event e) noexcept {
    int start1, size1, start2, size2;
    eventFifo.prepareToWrite(1, start1, size1, start2, size2);
    if (size1 + size2 < 1) {
      // A thousand passes behind: the disk is gone. Without the note the
      // samples after it could not be placed, so this ends the recording.
      broken.store(true);
      return;
    }
    events[static_cast<std::size_t>(size1 > 0 ? start1 : start2)] = e;
    eventFifo.finishedWrite(1);
  }

  // ---- writer thread ----

  struct Output {
    rec::WavWriter wav;
    std::size_t entry{0};
    int firstChannel{0}, numChannels{0};
    std::int64_t skip{0};  // samples captured before the first one that belongs on the timeline
  };

  void run() override {
    auto lastFlush = juce::Time::getMillisecondCounter();
    while (!threadShouldExit()) {
      const bool last = closing.load();
      pump();
      if (last) break;
      if (const auto now = juce::Time::getMillisecondCounter(); now - lastFlush >= 500) {
        for (auto& o : outputs) o->wav.flush();
        noticeErrors();
        lastFlush = now;
      }
      wait(10);
    }
    for (auto& o : outputs) o->wav.close();
    noticeErrors();
  }

  void pump() {
    for (;;) {
      // In this order: a note is always sent before the samples it is about.
      auto ready = fifo.getNumReady();
      readEvents();
      if (!gaps.empty() && gaps.front().at == written) {
        const auto length = gaps.front().value;
        for (auto& o : outputs) o->wav.writeSilence(length - std::clamp<std::int64_t>(o->skip - written, 0, length));
        written += length;
        gaps.erase(gaps.begin());
        continue;
      }
      if (!gaps.empty()) ready = static_cast<int>(std::min<std::int64_t>(ready, gaps.front().at - written));
      if (ready <= 0) break;
      int start1, size1, start2, size2;
      fifo.prepareToRead(std::min(ready, 8192), start1, size1, start2, size2);
      writeOut(start1, size1);
      writeOut(start2, size2);
      fifo.finishedRead(size1 + size2);
    }
    noticeErrors();
  }

  void readEvents() {
    bool changed = false;
    while (eventFifo.getNumReady() > 0) {
      int start1, size1, start2, size2;
      eventFifo.prepareToRead(1, start1, size1, start2, size2);
      const auto e = events[static_cast<std::size_t>(size1 > 0 ? start1 : start2)];
      eventFifo.finishedRead(1);
      if (e.kind == Event::gap) {
        gaps.push_back(e);
        log.gaps.push_back({e.at, e.value});
      } else {
        if (!log.passes.empty() && log.passes.back().length < 0) log.passes.back().length = e.at - log.passes.back().file;
        if (e.kind == Event::begin) log.passes.push_back({e.at, e.value, -1});
      }
      changed = true;
    }
    if (!changed) return;
    // If this fails the last version stays, and the audio itself is safe.
    log.write(logFile);
    std::vector<RecordingSoFar::Pass> passes;
    for (const auto& p : log.passes) passes.push_back({p.file, p.position, p.length});
    const juce::ScopedLock lock(errorLock);
    shown.swap(passes);
  }

  void writeOut(int start, int n) {
    if (n <= 0) return;
    for (auto& o : outputs) {
      const auto skip = static_cast<int>(std::clamp<std::int64_t>(o->skip - written, 0, n));
      const auto frames = n - skip;
      if (frames == 0) continue;
      interleaved.resize(static_cast<std::size_t>(frames * o->numChannels));
      for (int c = 0; c < o->numChannels; ++c) {
        const auto* in = ring.getReadPointer(o->firstChannel + c, start + skip);
        for (int i = 0; i < frames; ++i) interleaved[static_cast<std::size_t>(i * o->numChannels + c)] = in[i];
      }
      o->wav.write(interleaved.data(), frames);
    }
    written += n;
  }

  void noticeErrors() {
    for (const auto& o : outputs)
      if (o->wav.status().failed()) {
        const juce::ScopedLock lock(errorLock);
        if (firstError.isEmpty()) firstError = o->wav.status().getErrorMessage();
      }
  }

  // Set before the audio thread sees this. The log's entries stay as they are;
  // its passes and gaps are the writer's.
  RecordingLog log;
  juce::File logFile;
  std::int64_t punchIn{0}, punchOut{std::numeric_limits<std::int64_t>::max()};
  int tail{0};
  juce::AudioBuffer<float> ring;
  juce::AbstractFifo fifo{1};
  std::array<Event, 1024> events;
  juce::AbstractFifo eventFifo{1024};

  // Audio thread.
  std::int64_t captured{0}, nextPosition{0}, gapLength{0};
  int tailLeft{0};
  bool open{false};

  // Writer thread.
  std::vector<std::unique_ptr<Output>> outputs;
  std::vector<Event> gaps;
  std::vector<float> interleaved;
  std::int64_t written{0};

  // Shared.
  std::atomic<bool> stopRequested{false}, broken{false}, done{false}, closing{false};
  std::atomic<std::int64_t> lost{0};
  juce::CriticalSection errorLock;  // for the two below; never taken on the audio thread
  juce::String firstError;
  std::vector<RecordingSoFar::Pass> shown;  // the log's passes, for the message thread
};

Recorder::Recorder() = default;

Recorder::~Recorder() {
  active.store(nullptr);
  while (busy.load()) juce::Thread::yield();
}

std::int64_t Recorder::lostSamples() const noexcept { return run != nullptr ? run->lost.load() : 0; }

juce::String Recorder::error() const {
  if (run == nullptr) return {};
  const juce::ScopedLock lock(run->errorLock);
  return run->firstError;
}

RecordingSoFar Recorder::soFar() const {
  RecordingSoFar all;
  if (run == nullptr) return all;
  for (const auto& e : run->log.entries) all.tracks.push_back({e.track.trackId, e.di, e.wet});
  const juce::ScopedLock lock(run->errorLock);
  all.passes = run->shown;
  return all;
}

juce::Result Recorder::start(const Session& session, const RecordOptions& options) {
  if (run != nullptr) return juce::Result::fail("A recording is already running.");
  if (options.tracks.empty()) return juce::Result::fail("No track is armed.");
  const auto data = session.data();
  auto fresh = std::make_unique<Run>();
  const int roundTrip = fresh->log.roundTrip = std::max(0, options.roundTripSamples);
  fresh->log.sampleRate = data->sampleRate;
  if (data->punch.on && data->punch.end > data->punch.start) {
    fresh->punchIn = data->punch.start;
    fresh->punchOut = data->punch.end;
  }
  const auto folder = session.audioFolder();
  const auto stamp = juce::Time::getCurrentTime().formatted(" %Y%m%d-%H%M%S");
  const auto giveUp = [&](const juce::Result& why) {
    for (const auto& o : fresh->outputs)
      if (o->wav.status().wasOk()) {  // only files made here
        o->wav.close();
        o->wav.path().deleteFile();
      }
    return why;
  };
  int channel = 0;
  for (const auto& wanted : options.tracks) {
    const auto* track = findTrack(*data, wanted.trackId);
    if (track == nullptr || track->kind == TrackKind::bus) return giveUp(juce::Result::fail("An armed track cannot be recorded."));
    RecordingLog::Entry entry;
    entry.track = wanted;
    entry.track.diChannels = std::clamp(wanted.diChannels, 0, 2);
    entry.track.wetChannels = std::clamp(wanted.wetChannels, 0, 2);
    entry.track.wetLatencySamples = std::max(0, wanted.wetLatencySamples);
    entry.trackName = track->name;
    const auto add = [&](const char* suffix, int channels, int skip, juce::String& name) {
      if (channels == 0) return juce::Result::ok();
      auto& output = *fresh->outputs.emplace_back(std::make_unique<Run::Output>());
      output.entry = fresh->log.entries.size();
      output.firstChannel = channel;
      output.numChannels = channels;
      output.skip = skip;
      channel += channels;
      const auto file = folder.getNonexistentChildFile(rec::fileNameFrom(track->name, "Track") + stamp + suffix, ".wav");
      name = file.getFileName();
      return output.wav.open(file, data->sampleRate, channels);
    };
    const int wetSkip = roundTrip + entry.track.wetLatencySamples;
    if (const auto r = add(" DI", entry.track.diChannels, roundTrip, entry.di); r.failed()) return giveUp(r);
    if (const auto r = add("", entry.track.wetChannels, wetSkip, entry.wet); r.failed()) return giveUp(r);
    fresh->tail = std::max(fresh->tail, wetSkip);
    fresh->log.entries.push_back(std::move(entry));
  }
  if (channel == 0) return juce::Result::fail("The armed tracks have no channels to record.");
  fresh->logFile = folder.getNonexistentChildFile("Recording" + stamp, RecordingLog::kSuffix);
  if (const auto r = fresh->log.write(fresh->logFile); r.failed()) return giveUp(r);
  const int frames = juce::roundToInt(std::clamp(options.bufferSeconds, 0.05, 30.0) * data->sampleRate);
  fresh->ring.setSize(channel, frames + 1);
  fresh->ring.clear();  // touches the memory now rather than in the callback
  fresh->fifo.setTotalSize(frames + 1);
  fresh->startThread(juce::Thread::Priority::high);
  run = std::move(fresh);
  active.store(run.get());
  return juce::Result::ok();
}

void Recorder::process(const Segment& s, const RecordFeed* feeds, int numFeeds) noexcept {
  busy.store(true);
  if (auto* now = active.load()) now->capture(s, feeds, numFeeds);
  busy.store(false);
}

juce::Result Recorder::finish(Session& session, juce::StringArray* clipIds) {
  if (run == nullptr) return juce::Result::fail("Nothing is being recorded.");
  run->stopRequested.store(true);
  // The audio thread still has the last samples to collect. If it is gone,
  // take what there is.
  const auto patience = 250 + juce::roundToInt(2000.0 * run->tail / run->log.sampleRate);
  for (int waited = 0; !run->done.load() && waited < patience; ++waited) juce::Thread::sleep(1);
  active.store(nullptr);
  while (busy.load()) juce::Thread::yield();
  run->closing.store(true);
  run->notify();
  if (!run->waitForThreadToExit(30000))
    return juce::Result::fail("The disk is not responding. The recording is still being written.");

  const auto finished = std::move(run);
  auto& log = finished->log;
  for (const auto& o : finished->outputs) log.entries[o->entry].frames = std::max(log.entries[o->entry].frames, o->wav.frames());
  auto error = finished->firstError;
  if (finished->broken.load() && error.isEmpty()) error = "The disk could not keep up, so the recording was ended early.";
  const bool placed = session.perform("Recording", [&](SessionData& d) { return log.place(d, clipIds); });
  if (placed) {
    if (const auto r = settle(session, finished->logFile); r.failed() && error.isEmpty()) error = r.getErrorMessage();
  } else if (log.passes.empty()) {
    // It never reached the punch range, so these files hold nothing.
    for (const auto& o : finished->outputs) o->wav.path().deleteFile();
    finished->logFile.deleteFile();
  }
  return error.isEmpty() ? juce::Result::ok() : juce::Result::fail(error);
}

juce::Array<juce::File> Recorder::unfinished(const Session& session) {
  juce::StringArray used;
  for (const auto& track : session.data()->tracks)
    for (const auto& clip : track.clips)
      for (const auto& take : clip.takes) used.addArray({take.di.file, take.wet.file});
  juce::Array<juce::File> found;
  for (const auto& file : session.audioFolder().findChildFiles(juce::File::findFiles, false, juce::String("*") + RecordingLog::kSuffix)) {
    RecordingLog log;
    if (RecordingLog::read(file, log).failed()) continue;
    const auto waiting = [&](const juce::String& name) {
      return name.isNotEmpty() && !used.contains(name) && session.audioFolder().getChildFile(name).existsAsFile();
    };
    if (!log.passes.empty() && std::any_of(log.entries.begin(), log.entries.end(), [&](const auto& e) { return waiting(e.di) || waiting(e.wet); }))
      found.add(file);
  }
  return found;
}

juce::Result Recorder::recover(Session& session, const juce::File& file, juce::StringArray* clipIds) {
  RecordingLog log;
  if (const auto r = RecordingLog::read(file, log); r.failed()) return r;
  juce::StringArray problems;
  for (auto& e : log.entries) {
    const auto repair = [&](const juce::String& name, int channels) {
      if (name.isEmpty()) return;
      std::int64_t frames = 0;
      const auto r = rec::repairWav(session.audioFolder().getChildFile(name), log.sampleRate, channels, frames);
      if (r.failed()) problems.add(r.getErrorMessage());
      e.frames = std::max(e.frames, frames);
    };
    repair(e.di, e.track.diChannels);
    repair(e.wet, e.track.wetChannels);
  }
  if (!session.perform("Recover recording", [&](SessionData& d) { return log.place(d, clipIds); }))
    problems.add("There was nothing to recover.");
  else if (const auto r = settle(session, file); r.failed())
    problems.add(r.getErrorMessage());
  return problems.isEmpty() ? juce::Result::ok() : juce::Result::fail(problems.joinIntoString(" "));
}

}  // namespace resoniq
