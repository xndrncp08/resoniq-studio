#include "studio/practice/BackingPlayer.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <mutex>

#include "TimeStretch.h"

namespace resoniq {
using namespace practice;

// --- Where things are -------------------------------------------------------

double BackingPlayer::Map::songAt(double frames) const noexcept {
  const double seconds = source + (static_cast<double>(locked ? timeline : 0) + frames) * speed / rate;
  // A free player started beyond the loop plays on, as the transport does.
  const bool loops = loopEnd > loopStart && (locked || source < loopEnd);
  return loops && seconds >= loopEnd ? loopStart + std::fmod(seconds - loopEnd, loopEnd - loopStart) : seconds;
}

std::int64_t BackingPlayer::Map::after(std::int64_t from, std::int64_t frames) const noexcept {
  const auto to = from + frames;
  const bool wraps = timelineLoopEnd > timelineLoopStart && from < timelineLoopEnd && to >= timelineLoopEnd;
  return wraps ? timelineLoopStart + (to - timelineLoopEnd) % (timelineLoopEnd - timelineLoopStart) : to;
}

std::int64_t BackingPlayer::Map::distance(std::int64_t from, std::int64_t to) const noexcept {
  const bool loops = timelineLoopEnd > timelineLoopStart && from < timelineLoopEnd;
  if (to >= from) return loops && to >= timelineLoopEnd ? -1 : to - from;
  return loops && to >= timelineLoopStart ? timelineLoopEnd - from + to - timelineLoopStart : -1;
}

// --- The worker -------------------------------------------------------------

class BackingPlayer::Worker : private juce::Thread {
public:
  explicit Worker(BackingPlayer& p) : juce::Thread("Resoniq backing track"), player(p) {
    formats.registerBasicFormats();
    startThread();
  }
  ~Worker() override {
    signalThreadShouldExit();
    notify();
    stopThread(10000);
  }

  void prepare(double newRate, int maxBlock) {
    const Hold hold(*this);
    rate = newRate;
    // Well over a second, so that a busy disk is not heard.
    const auto size = static_cast<size_t>(juce::nextPowerOfTwo(std::max(static_cast<int>(1.5 * rate), 8 * maxBlock)));
    for (auto& d : player.decks) {
      d.left.assign(size, 0.0f);
      d.right.assign(size, 0.0f);
      d.busy.store(false);
    }
    player.offered.store(-1);
    filling = -1;
    // Enough for the first block to be complete, however large.
    prefill = 2 * maxBlock + 2 * fadeLength(rate) + 1024;
    stretch.prepare(rate, [this](std::int64_t start, int count, float* l, float* r) { read(*song, start, count, l, r); });
  }

  juce::Result load(const juce::File& file) {
    if (!file.existsAsFile()) return clear(juce::Result::fail("Could not find " + file.getFullPathName()));
    std::unique_ptr<juce::AudioFormatReader> first(formats.createReaderFor(file)), second(formats.createReaderFor(file));
    if (first == nullptr || second == nullptr)
      return clear(juce::Result::fail(file.getFileName() + " is damaged or not a kind of audio file Studio can read."));
    if (first->lengthInSamples <= 0 || first->numChannels == 0 || !(first->sampleRate >= 1000.0 && first->sampleRate <= 1.0e6))
      return clear(juce::Result::fail(file.getFileName() + " has no audio in it."));
    clear(juce::Result::ok());
    const Hold hold(*this);
    song = std::move(first);
    drawing = std::move(second);
    player.fileSeconds.store(static_cast<double>(song->lengthInSamples) / song->sampleRate);
    fresh = true;
    notify();
    return juce::Result::ok();
  }

  juce::Result clear(juce::Result result) {
    const Hold hold(*this);
    song.reset();
    drawing.reset();
    peaksRead = 0;
    fresh = true;  // whatever the decks hold is out of date
    player.fileSeconds.store(0.0);
    player.failed.store(false);
    player.peaksDone.store(0.0f);
    player.missed.store(0);
    const std::lock_guard<std::mutex> lock(peaksMutex);
    peaks.clear();
    return result;
  }

  std::vector<Peak> copyPeaks() const {
    const std::lock_guard<std::mutex> lock(peaksMutex);
    return peaks;
  }

private:
  // The mutex favours whoever had it last, and that would be the busy worker:
  // it steps aside while the message thread waits.
  struct Hold {
    explicit Hold(Worker& w) : worker(w) { ++worker.waiting; worker.mutex.lock(); --worker.waiting; }
    ~Hold() { worker.mutex.unlock(); }
    Worker& worker;
  };

  void run() override {
    while (!threadShouldExit()) {
      int pause = 2;
      if (waiting == 0) {
        const std::lock_guard<std::mutex> lock(mutex);
        pause = work();
      }
      if (pause != 0) wait(pause);
    }
  }

  // One small piece of work. Returns how many milliseconds there is nothing to do.
  int work() {
    if (song == nullptr) {
      if (fresh) {  // silence takes the place of the old song
        if (!startDeck()) return 2;
        fresh = false;
      }
      return -1;
    }
    const auto change = player.changes.load(), request = player.requests.load(), seek = player.seeks.load();
    if (fresh || change != servedChange || request != servedRequest || seek != servedSeek) {
      seeking = fresh || seek != servedSeek;
      if (!startDeck()) return 2;  // the audio thread still needs both decks
      fresh = false;
      servedChange = change;
      servedRequest = request;
      servedSeek = seek;
      return 0;
    }
    if (filling >= 0 && fill(4096)) return 0;
    return drawing != nullptr ? draw() : 5;
  }

  bool startDeck() {
    // A deck that was offered and never taken can be had back.
    if (const int back = player.offered.exchange(-1); back >= 0) {
      const auto& never = player.decks[static_cast<size_t>(back)].map;
      seeking = seeking || (!never.locked && !never.carriesOn);  // nor is the seek it was made for done
      player.decks[static_cast<size_t>(back)].busy.store(false);
    }
    const int free = !player.decks[0].busy.load() ? 0 : !player.decks[1].busy.load() ? 1 : -1;
    if (free < 0) return false;
    auto& d = player.decks[static_cast<size_t>(free)];
    if (d.left.empty()) return false;  // not prepared yet

    Map m;
    m.locked = player.lockedMode.load();
    m.speed = player.speed.load();
    m.rate = rate;
    m.length = player.fileSeconds.load();
    m.loopStart = player.loopStart.load();
    m.loopEnd = player.loopEnd.load();
    if (m.locked) {
      m.timeline = player.cue.load();
      m.source = player.startOffset.load();
      m.timelineLoopStart = player.timelineLoopStart.load();
      m.timelineLoopEnd = player.timelineLoopEnd.load();
    } else {
      m.source = seeking ? player.seekTo.load() : player.position.load();
      m.carriesOn = !seeking;
    }
    d.map = m;
    d.written.store(0);
    d.read.store(0);
    filling = free;
    writeTimeline = m.timeline;
    songPosition = m.songAt(0.0);
    if (song != nullptr) {
      stretch.configure(m.speed, player.semitones.load(), song->sampleRate / rate);
      stretch.start(songPosition * song->sampleRate);
    }
    if (song != nullptr)
      while (d.written.load() < prefill) fill(prefill);
    // In this order: a busy deck that is neither offered nor playing counts as done with.
    player.offered.store(free);
    d.busy.store(true);
    return true;
  }

  // Writes up to `frames` more. False if there is no room.
  bool fill(int frames) {
    auto& d = player.decks[static_cast<size_t>(filling)];
    const auto size = static_cast<std::int64_t>(d.left.size());
    auto written = d.written.load();
    if (size - (written - d.read.load()) < frames) return false;
    const auto& m = d.map;
    const bool songLoops = m.loopEnd > m.loopStart && songPosition < m.loopEnd;
    const bool timelineLoops = m.locked && m.timelineLoopEnd > m.timelineLoopStart && writeTimeline < m.timelineLoopEnd;

    // As far as the next place where the song has to jump.
    int n = std::min(frames, static_cast<int>(sizeof(left) / sizeof(float)));
    const double perFrame = m.speed / m.rate;
    if (songLoops) n = static_cast<int>(std::min<double>(n, std::max(1.0, std::ceil((m.loopEnd - songPosition) / perFrame - 1.0e-6))));
    if (timelineLoops) n = static_cast<int>(std::min<std::int64_t>(n, m.timelineLoopEnd - writeTimeline));

    stretch.render(left, right, n);
    for (int i = 0; i < n; ++i) {
      const auto at = static_cast<size_t>((written + i) & (size - 1));
      d.left[at] = safeSample(left[i]);
      d.right[at] = safeSample(right[i]);
    }
    written += n;
    d.written.store(written);

    writeTimeline += n;
    const bool turned = timelineLoops && writeTimeline == m.timelineLoopEnd;
    if (turned) writeTimeline = m.timelineLoopStart;
    // Worked out afresh every time, so it never drifts from the timeline.
    const double was = songPosition;
    if (m.locked) songPosition = m.songAt(static_cast<double>(writeTimeline - m.timeline));
    else songPosition = m.songAt(static_cast<double>(written));
    if (turned || (songLoops && songPosition < was)) stretch.jump(songPosition * song->sampleRate);
    return true;
  }

  // Reads frames that may lie partly or wholly outside the song.
  void read(juce::AudioFormatReader& reader, std::int64_t start, int count, float* l, float* r) {
    std::fill_n(l, count, 0.0f);
    std::fill_n(r, count, 0.0f);
    const auto from = std::max<std::int64_t>(start, 0), to = std::min(start + count, reader.lengthInSamples);
    if (from >= to) return;
    const auto skip = from - start;
    float* channels[2] = {l + skip, r + skip};
    const bool stereo = reader.numChannels > 1;
    const auto n = static_cast<int>(to - from);
    if (!reader.read(channels, stereo ? 2 : 1, from, n)) {
      std::fill_n(channels[0], n, 0.0f);
      std::fill_n(channels[1], n, 0.0f);
      player.failed.store(true);
    } else if (!stereo) {
      std::copy_n(channels[0], n, channels[1]);
    }
    for (int i = 0; i < n; ++i) {
      channels[0][i] = safeSample(channels[0][i]);
      channels[1][i] = safeSample(channels[1][i]);
    }
  }

  // Works out half a second of the drawing.
  int draw() {
    const double perPeak = drawing->sampleRate / kPeaksPerSecond;
    std::array<Peak, kPeaksPerSecond / 2> some;
    size_t count = 0;
    std::vector<float> l(static_cast<size_t>(perPeak) + 2), r(l.size());
    for (; count < some.size(); ++count, ++peaksRead) {
      const auto from = std::llround(static_cast<double>(peaksRead) * perPeak);
      const auto to = std::llround(static_cast<double>(peaksRead + 1) * perPeak);
      if (from >= drawing->lengthInSamples) break;
      const auto n = static_cast<int>(to - from);
      read(*drawing, from, n, l.data(), r.data());
      const auto [lowL, highL] = std::minmax_element(l.begin(), l.begin() + n);
      const auto [lowR, highR] = std::minmax_element(r.begin(), r.begin() + n);
      some[count] = {std::min(*lowL, *lowR), std::max(*highL, *highR)};
    }
    {
      const std::lock_guard<std::mutex> lock(peaksMutex);
      peaks.insert(peaks.end(), some.begin(), some.begin() + static_cast<std::ptrdiff_t>(count));
    }
    const bool finished = count < some.size();
    player.peaksDone.store(finished ? 1.0f : static_cast<float>(static_cast<double>(peaksRead) * perPeak / static_cast<double>(drawing->lengthInSamples)));
    if (finished) drawing.reset();
    return 0;
  }

  BackingPlayer& player;
  juce::AudioFormatManager formats;
  std::mutex mutex;  // everything below
  std::atomic<int> waiting{0};
  double rate{48000.0};
  std::unique_ptr<juce::AudioFormatReader> song, drawing;
  TimeStretch stretch;
  float left[4096], right[4096];
  int filling{-1}, prefill{0};
  std::int64_t writeTimeline{0};
  double songPosition{0.0};  // seconds, of the next frame to write
  std::uint32_t servedChange{0}, servedRequest{0}, servedSeek{0};
  bool fresh{false}, seeking{false};
  std::int64_t peaksRead{0};
  mutable std::mutex peaksMutex;
  std::vector<Peak> peaks;
};

// --- Controls ---------------------------------------------------------------

BackingPlayer::BackingPlayer() : worker(std::make_unique<Worker>(*this)) {}
BackingPlayer::~BackingPlayer() { worker.reset(); }  // its thread uses the other members

void BackingPlayer::prepare(double newSampleRate, int maxBlock) {
  sampleRate = newSampleRate;
  fadeFrames = fadeLength(sampleRate);
  main = {};
  fading.fill({});
  asked = starved = false;
  playingDeck.store(-1);
  loudness.value = level.load();
  worker->prepare(sampleRate, maxBlock);
  ++changes;
}

juce::Result BackingPlayer::load(const juce::File& file) {
  seekTo.store(0.0);
  position.store(0.0);
  return worker->load(file);
}
void BackingPlayer::unload() { worker->clear(juce::Result::ok()); }
std::vector<BackingPlayer::Peak> BackingPlayer::peaks() const { return worker->copyPeaks(); }

void BackingPlayer::setLocked(bool v) noexcept {
  if (lockedMode.exchange(v) != v) ++changes;
}
void BackingPlayer::play() noexcept {
  if (position.load() >= fileSeconds.load()) seek(0.0);
  freePlaying.store(true);
}
void BackingPlayer::seek(double seconds) noexcept {
  seekTo.store(bounded(seconds, 0.0, fileSeconds.load()));
  ++seeks;
}
void BackingPlayer::setSpeed(double v) noexcept { speed.store(bounded(v, 0.5, 1.5)); ++changes; }
void BackingPlayer::setTranspose(double v) noexcept { semitones.store(bounded(v, -12.0, 12.0)); ++changes; }
void BackingPlayer::setStartOffset(double v) noexcept { startOffset.store(bounded(v, -86400.0, 86400.0)); ++changes; }
void BackingPlayer::setLoop(double start, double end) noexcept {
  loopStart.store(bounded(start, 0.0, 86400.0));
  loopEnd.store(end - start >= 0.02 ? bounded(end, 0.0, 86400.0) : 0.0);
  ++changes;
}
void BackingPlayer::setTimelineLoop(std::int64_t start, std::int64_t end) noexcept {
  timelineLoopStart.store(start);
  timelineLoopEnd.store(end);
  ++changes;
}

double BackingPlayer::bufferedSeconds() const noexcept {
  const int d = playingDeck.load();
  if (d < 0) return 0.0;
  const auto& deck = decks[static_cast<size_t>(d)];
  return static_cast<double>(std::max<std::int64_t>(0, deck.written.load() - deck.read.load())) / sampleRate;
}

// --- Audio thread -----------------------------------------------------------

std::int64_t BackingPlayer::ready(const Voice& v) const noexcept {
  return v.deck < 0 ? 0 : decks[static_cast<size_t>(v.deck)].written.load() - v.at;
}

// The voice fades out on what its deck still holds.
void BackingPlayer::letGo(Voice v) noexcept {
  if (v.deck < 0 || v.gain <= 0.0f) return;
  // All four busy takes four jumps within 5 ms. The faintest gives way.
  *std::min_element(fading.begin(), fading.end(), [](const Voice& a, const Voice& b) { return a.gain < b.gain; }) = v;
}

// Locked: moves the main voice to the segment's place. False if there is
// nothing to play from yet.
bool BackingPlayer::findPlace(const Segment& s) noexcept {
  if (main.deck < 0) return false;
  const auto& d = decks[static_cast<size_t>(main.deck)];
  const auto ahead = d.map.distance(mainTimeline, s.position);
  if (ahead == 0) return true;
  if (ahead < 0 || ahead > static_cast<std::int64_t>(d.left.size()) / 2) {
    letGo(main);
    main = {};
    return false;
  }
  if (ahead + fadeFrames > ready(main)) return false;  // it will catch up
  letGo(main);
  main.gain = 0.0f;
  main.at += ahead;
  mainTimeline = s.position;
  return true;
}

void BackingPlayer::process(const Segment& s, float* const* out, int numChannels) noexcept {
  const bool locked = lockedMode.load();
  const float step = 1.0f / static_cast<float>(fadeFrames), glide = Glide::rateFor(s.sampleRate), wantedLevel = level.load();
  const auto isFading = [this] { return std::any_of(fading.begin(), fading.end(), [](const Voice& v) { return v.gain > 0.0f; }); };

  if (!isFading()) {
    if (const int next = offered.exchange(-1); next >= 0) {
      const auto& map = decks[static_cast<size_t>(next)].map;
      const double songNow = position.load();
      letGo(main);
      main = {next, 0, 0.0f};
      mainTimeline = map.timeline;
      asked = starved = false;
      if (map.carriesOn && main.deck >= 0) {  // the old deck played on while this one was made ready
        const auto late = static_cast<std::int64_t>((songNow - map.source) * map.rate / map.speed);
        if (late > 0 && late < ready(main) - fadeFrames) main.at = late;
      }
    }
  }
  // A deck made for the other mode has nothing to say about where we are.
  if (main.deck >= 0 && decks[static_cast<size_t>(main.deck)].map.locked != locked) {
    letGo(main);
    main = {};
  }

  const bool placed = locked ? findPlace(s) : main.deck >= 0;
  const auto* deck = main.deck < 0 ? nullptr : &decks[static_cast<size_t>(main.deck)];
  const bool wanted = placed && deck->map.length > 0.0 && (locked ? s.playing : freePlaying.load());
  const double songBefore = deck == nullptr ? 0.0 : deck->map.songAt(static_cast<double>(main.at));
  const auto elapsed = s.playing ? s.length : 0;
  cue.store(locked && deck != nullptr ? deck->map.after(s.position, elapsed) : s.position + elapsed);
  if (deck == nullptr && !asked) {
    asked = true;
    ++requests;
  }

  // The last few milliseconds are kept to fade out on if no more comes.
  int playable = 0;
  if (wanted) {
    const auto spare = ready(main) - fadeFrames;
    if (spare >= s.length + (starved ? 4 * fadeFrames : 0)) {
      playable = s.length;
      starved = false;
    } else if (main.gain > 0.0f) {
      playable = static_cast<int>(std::clamp<std::int64_t>(spare, 0, s.length));
      starved = true;
      ++missed;
    }
  }

  if (main.gain <= 0.0f && !isFading()) loudness.value = wantedLevel;
  for (int i = 0; i < s.length; ++i) {
    float left = 0.0f, right = 0.0f;
    if (i < playable) {
      main.gain = std::min(1.0f, main.gain + step);
      const auto at = static_cast<size_t>(main.at++) & (deck->left.size() - 1);
      const float g = fadeCurve(main.gain);
      left = deck->left[at] * g;
      right = deck->right[at] * g;
    } else if (main.gain > 0.0f) {  // stopped, or out of sound
      letGo(main);
      main.gain = 0.0f;
    }
    for (auto& v : fading) {
      if (v.gain <= 0.0f) continue;
      const auto& d = decks[static_cast<size_t>(v.deck)];
      if (v.at < d.written.load()) {
        const auto at = static_cast<size_t>(v.at++) & (d.left.size() - 1);
        const float g = fadeCurve(v.gain);
        left += d.left[at] * g;
        right += d.right[at] * g;
      }
      v.gain -= step;
    }
    const float g = loudness.next(wantedLevel, glide);
    addFrame(out, numChannels, s.offset + i, left * g, right * g);
  }
  if (playable > 0) mainTimeline = deck->map.after(mainTimeline, playable);
  publish(s, songBefore);
}

void BackingPlayer::publish(const Segment& s, double songBefore) noexcept {
  for (size_t k = 0; k < decks.size(); ++k) {
    auto& d = decks[k];
    if (!d.busy.load() || offered.load() == static_cast<int>(k)) continue;
    bool used = main.deck == static_cast<int>(k);
    auto oldest = used ? main.at : std::numeric_limits<std::int64_t>::max();
    for (const auto& v : fading)
      if (v.gain > 0.0f && v.deck == static_cast<int>(k)) {
        used = true;
        oldest = std::min(oldest, v.at);
      }
    if (used) d.read.store(oldest);
    else d.busy.store(false);
  }
  playingDeck.store(main.deck);
  sounding.store(main.gain > 0.0f);
  if (main.deck < 0) return;
  const auto& map = decks[static_cast<size_t>(main.deck)].map;
  const double song = map.songAt(static_cast<double>(map.locked ? s.position + (s.playing ? s.length : 0) - map.timeline : main.at));
  position.store(song);
  // Only on reaching the end: a play() from the end is waiting for its seek.
  if (!map.locked && songBefore < map.length && song >= map.length) freePlaying.store(false);
}

}  // namespace resoniq
