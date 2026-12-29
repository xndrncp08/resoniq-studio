#include "studio/practice/Looper.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <numeric>

namespace resoniq {
using namespace practice;

namespace {
constexpr std::int64_t kPageFrames = 1024;
// Kept back so that whatever runs out of space can still fade out.
constexpr size_t kReserve = 3 * Looper::kTracks;

size_t pageOf(std::int64_t index) noexcept { return static_cast<size_t>(index / kPageFrames); }
size_t pagesFor(std::int64_t frames) noexcept { return static_cast<size_t>((frames + kPageFrames - 1) / kPageFrames); }
double barLength(const Segment& s) noexcept { return s.tempo.samplesPerBeat(s.sampleRate) * s.tempo.beatsPerBar; }
}  // namespace

bool Looper::Commands::push(Command c) noexcept {
  auto mine = head.load();
  for (;;) {
    auto& slot = slots[mine % kSize];
    const auto turn = slot.turn.load();
    if (turn == mine) {
      if (!head.compare_exchange_weak(mine, mine + 1)) continue;
      slot.command = c;
      slot.turn.store(mine + 1);
      return true;
    }
    if (static_cast<std::int32_t>(turn - mine) < 0) return false;  // full
    mine = head.load();
  }
}

bool Looper::Commands::pop(Command& c) noexcept {
  auto& slot = slots[tail % kSize];
  if (slot.turn.load() != tail + 1) return false;
  c = slot.command;
  slot.turn.store(tail + kSize);
  ++tail;
  return true;
}

void Looper::prepare(double newSampleRate, int, double seconds) {
  sampleRate = newSampleRate;
  fadeFrames = fadeLength(sampleRate);
  const auto pages = pagesFor(static_cast<std::int64_t>(std::max(0.0, seconds) * sampleRate)) + kReserve;
  // Filled, not only reserved: the system hands memory out on first touch, and
  // that must not happen while recording.
  pool.assign((pages + 1) * static_cast<size_t>(kPageFrames), Frame{});
  freePages.resize(pages);
  std::iota(freePages.rbegin(), freePages.rend(), 1u);
  freeCount = pages;
  history.assign(static_cast<size_t>(fadeFrames), Frame{});
  historyNext = 0;
  for (auto& t : tracks) {
    for (auto& table : t.pages) table.assign(pages, 0u);
    t.before.assign(static_cast<size_t>(fadeFrames), Frame{});
    t.recorded = 0;
    t.length.store(0);
    t.recordNext = false;
    empty(t);
    t.writing.store(false);
    t.shownState.store(State::empty);
    t.shownLength.store(0);
    t.shownPosition.store(0);
  }
  ranOut.store(false);
  framesFree.store(static_cast<int>((freeCount - kReserve) * static_cast<size_t>(kPageFrames)));
}

size_t Looper::memoryBytes() const noexcept {
  size_t bytes = (pool.capacity() + history.capacity()) * sizeof(Frame) + freePages.capacity() * sizeof(std::uint32_t);
  for (const auto& t : tracks) {
    bytes += t.before.capacity() * sizeof(Frame);
    for (const auto& table : t.pages) bytes += table.capacity() * sizeof(std::uint32_t);
  }
  return bytes;
}

// --- Commands ---------------------------------------------------------------

bool Looper::active(const Track& t) noexcept {
  return t.state == State::waiting || t.state == State::recording || t.state == State::playing ||
         t.state == State::overdubbing || t.gate > 0.0f || t.dub > 0.0f;
}

void Looper::handle(Track& t, Action action) noexcept {
  const bool running = std::any_of(tracks.begin(), tracks.end(), active);
  const bool holdsLoop = !t.clearing && t.length > 0;
  // Out of silence a loop starts at its beginning; otherwise it joins the others.
  const auto start = [&](State next) {
    if (!running) clock = t.origin - 1;
    t.state = next;
  };
  switch (action) {
    case Action::record:
      if (t.clearing) {
        t.recordNext = true;
      } else if (t.state == State::recording) {
        askToFinish(t, State::playing);
      } else if (t.state == State::empty) {
        if (!running) clock = -1;
        t.state = State::waiting;
      }
      break;
    case Action::play:
      if (t.state == State::recording) askToFinish(t, State::playing);
      else if (holdsLoop) start(State::playing);
      break;
    case Action::overdub:
      if (t.half.load()) break;
      if (t.state == State::recording) askToFinish(t, State::overdubbing);
      else if (holdsLoop) start(State::overdubbing);
      break;
    case Action::stop:
      t.recordNext = false;
      if (t.state == State::waiting) t.state = State::empty;
      else if (t.state == State::recording) askToFinish(t, State::stopped);
      else if (holdsLoop) t.state = State::stopped;
      break;
    case Action::undo:
    case Action::redo:
      if (!holdsLoop) break;
      if (t.state == State::overdubbing) t.state = State::playing;
      (action == Action::undo ? t.wantsUndo : t.wantsRedo) = true;
      break;
    case Action::clear:
      t.recordNext = false;
      if (holdsLoop) {  // emptied once it has faded out
        t.state = State::stopped;
        t.clearing = true;
      } else if (!t.clearing) {
        empty(t);
      }
      break;
  }
}

// --- Memory -----------------------------------------------------------------

void Looper::empty(Track& t) noexcept {
  const Changing changing(t);
  auto &a = t.pages[0], &b = t.pages[1];
  for (size_t p = 0, n = std::min(a.size(), pagesFor(std::max(t.length.load(), t.recorded))); p < n; ++p) {
    release(a[p]);
    if (b[p] != a[p]) release(b[p]);
    a[p] = b[p] = 0;
  }
  t.length = 0;
  t.recorded = 0;
  t.undoable = t.redoable = false;
  t.wantsUndo = t.wantsRedo = t.clearing = false;
  t.gate = t.dub = 0.0f;
  t.fade = 0;
  t.state = t.recordNext ? State::waiting : State::empty;
  t.recordNext = false;
  // A recording under way still counts on the length it was started with.
  if (std::none_of(tracks.begin(), tracks.end(), [](const Track& o) { return o.length > 0 || o.state == State::recording; }))
    cycle = cycleBars = 0;
}

// The frame to write to. Copies its page first if the other version uses it.
Looper::Frame* Looper::writable(Track& t, std::int64_t index) noexcept {
  const auto p = pageOf(index);
  auto& mine = t.table()[p];
  if (mine == t.otherTable()[p]) {
    if (freeCount == 0) return nullptr;
    const auto fresh = freePages[--freeCount];
    std::copy_n(pool.begin() + static_cast<std::ptrdiff_t>(mine) * kPageFrames, kPageFrames,
                pool.begin() + static_cast<std::ptrdiff_t>(fresh) * kPageFrames);
    mine = fresh;
  }
  return &pool[static_cast<size_t>(mine) * static_cast<size_t>(kPageFrames) + static_cast<size_t>(index % kPageFrames)];
}

// What is there now becomes what undo goes back to.
void Looper::beginLayer(Track& t) noexcept {
  const Changing changing(t);
  t.writing = true;
  const auto& live = t.table();
  auto& other = t.otherTable();
  for (size_t p = 0, n = pagesFor(t.length); p < n; ++p)
    if (other[p] != live[p]) {
      release(other[p]);
      other[p] = live[p];
    }
  t.undoable = true;
  t.redoable = false;
}

// --- Recording --------------------------------------------------------------

void Looper::startWaiting(Track& t, const Segment& s, std::int64_t position) noexcept {
  t.quantum = 0.0;
  t.startBar = 0;
  if (cycle > 0) {
    if (floorMod(clock, cycle) != 0) return;
    t.quantum = static_cast<double>(cycle);
  } else {
    // Another track is about to say how long a loop is.
    if (std::any_of(tracks.begin(), tracks.end(), [](const Track& o) { return o.state == State::recording; })) return;
    if (barQuantise.load()) {
      t.quantum = barLength(s);
      if (s.playing) {
        t.startBar = gridLineFrom(position, t.quantum);
        if (gridSample(t.startBar, t.quantum) != position) return;
      }
    }
  }
  t.state = State::recording;
  t.after = State::playing;
  t.recorded = t.finishAt = 0;
  t.origin = clock;
  const Changing changing(t);
  t.live = 0;
  ranOut = false;
  for (size_t i = 0; i < history.size(); ++i) t.before[i] = history[(historyNext + i) % history.size()];
}

void Looper::askToFinish(Track& t, State after) noexcept {
  t.after = after;
  if (t.finishAt > 0) return;  // already waiting for the end of the bar or loop
  t.finishAt = t.quantum > 0.0
                   ? std::llround(std::max(1.0, std::round(static_cast<double>(t.recorded) / t.quantum)) * t.quantum)
                   : std::max<std::int64_t>(1, t.recorded);
  if (t.recorded >= t.finishAt) finish(t);
}

void Looper::recordFrame(Track& t, Frame in) noexcept {
  const bool full = t.recorded % kPageFrames == 0 && freeCount <= kReserve;
  if (auto* to = full ? nullptr : writable(t, t.recorded)) {
    *to = in;
    if (++t.recorded == t.finishAt) finish(t);
    return;
  }
  ranOut = true;
  const double times = t.quantum > 0.0 ? std::floor(static_cast<double>(t.recorded) / t.quantum) : 0.0;
  // Not even once round the first loop: the rest of it stays silent.
  t.finishAt = times > 0.0 ? std::llround(times * t.quantum) : cycle > 0 ? cycle : std::max<std::int64_t>(1, t.recorded);
  finish(t);
}

void Looper::finish(Track& t) noexcept {
  const Changing changing(t);
  const std::int64_t length = t.finishAt, fade = fadeFrames;
  if (t.recorded < 2 * fade) {  // a slip of the foot
    empty(t);
    return;
  }
  if (t.recorded < length) {  // cut short: fade the end out and clear the rest of its page
    for (std::int64_t i = 0; i < fade; ++i)
      if (auto* f = writable(t, t.recorded - 1 - i)) {
        const float g = fadeCurve(static_cast<float>(i) / static_cast<float>(fade));
        *f = {f->left * g, f->right * g};
      }
    for (auto i = t.recorded; i < length && i % kPageFrames != 0; ++i)
      if (auto* f = writable(t, i)) *f = {};
  }
  // The end turns into what came just before the beginning, so the loop runs
  // into its own start without a seam.
  for (std::int64_t i = 0; i < fade; ++i)
    if (auto* f = writable(t, length - fade + i)) {
      const float g = fadeCurve(static_cast<float>(i + 1) / static_cast<float>(fade + 1));
      const auto& pre = t.before[static_cast<size_t>(i)];
      *f = {f->left + (pre.left - f->left) * g, f->right + (pre.right - f->right) * g};
    }
  // The button came late: give back what is beyond the end.
  auto& table = t.table();
  for (auto p = pagesFor(length), n = pagesFor(t.recorded); p < n; ++p) {
    release(table[p]);
    table[p] = 0;
  }
  if (cycle == 0) {
    cycle = length;
    cycleBars = t.quantum > 0.0 ? std::llround(static_cast<double>(length) / t.quantum) : 0;
    if (gridSample(cycleBars, t.quantum) != length) cycleBars = 0;  // space ran out within the first bar
    cycleStartBar = t.startBar;
    t.origin = 0;
    clock = t.recorded - length - 1;  // the next frame is the first, or later if the button was late
  }
  t.length = length;
  t.state = t.after;
  t.gate = t.dub = 0.0f;
}

// --- Playing ----------------------------------------------------------------

Looper::Frame Looper::frame(const Track& t, int version, std::int64_t index) const noexcept {
  const auto page = t.pages[static_cast<size_t>(version)][pageOf(index)];
  return pool[static_cast<size_t>(page) * static_cast<size_t>(kPageFrames) + static_cast<size_t>(index % kPageFrames)];
}

// The frame of the loop a head is on.
std::int64_t Looper::place(const Track& t, const Head& h, std::int64_t time) noexcept {
  const auto length = t.length.load(), along = time + h.shift - t.origin;
  const auto i = h.half ? floorMod(along, 2 * length) / 2 : floorMod(along, length);
  return h.reverse ? length - 1 - i : i;
}

Looper::Frame Looper::read(const Track& t, const Head& h, std::int64_t time) const noexcept {
  const auto i = place(t, h, time);
  const auto here = frame(t, h.version, i);
  if (!h.half || floorMod(time + h.shift - t.origin, 2) == 0) return here;
  // Half way to the next frame: a cubic through the four around it.
  const auto near = [&](std::int64_t k) { return frame(t, h.version, floorMod(h.reverse ? i - k : i + k, t.length)); };
  const auto a = near(-1), c = near(1), d = near(2);
  return {(9.0f * (here.left + c.left) - a.left - d.left) / 16.0f, (9.0f * (here.right + c.right) - a.right - d.right) / 16.0f};
}

bool Looper::followsTimeline(const Segment& s) const noexcept {
  // At another tempo the loops no longer fit the bars and run on their own.
  return s.playing && cycleBars > 0 && std::abs(gridSample(cycleBars, barLength(s)) - cycle) <= 1;
}

std::int64_t Looper::timelineClock(const Segment& s, std::int64_t position) const noexcept {
  const double bar = barLength(s);
  const auto barNow = gridLineFrom(position + 1, bar) - 1;
  const auto times = floorDiv(barNow - cycleStartBar, cycleBars);
  const auto within = position - gridSample(cycleStartBar + times * cycleBars, bar);
  return times * cycle + std::min(within, cycle - 1);
}

void Looper::process(const Segment& s, const float* const* in, int numIn, float* const* out, int numOut) noexcept {
  for (Command c; commands.pop(c);) handle(at(c.track), c.action);

  const float glide = Glide::rateFor(s.sampleRate);
  std::array<Frame, kTracks> gains;
  for (size_t k = 0; k < gains.size(); ++k) {
    const Pan pan(tracks[k].pan.load());
    const float level = tracks[k].level.load();
    gains[k] = {level * pan.left, level * pan.right};
  }

  for (int i = s.offset; i < s.offset + s.length; ++i) {
    const auto position = s.position + (i - s.offset);
    const Frame input = numIn > 0 ? Frame{safeSample(in[0][i]), safeSample(in[numIn > 1 ? 1 : 0][i])} : Frame{};

    // While something is being recorded time only runs on, so that input is
    // never written across a jump. It catches up afterwards.
    ++clock;
    if (followsTimeline(s) && std::none_of(tracks.begin(), tracks.end(), [](const Track& t) {
          return t.state == State::recording || t.state == State::overdubbing || t.dub > 0.0f;
        })) {
      const auto jump = timelineClock(s, position) - clock;
      if (jump != 0) {
        clock += jump;
        for (auto& t : tracks) {
          t.now.shift -= jump;
          t.from.shift -= jump;
        }
      }
    }

    Frame sum;
    for (size_t k = 0; k < tracks.size(); ++k)
      if (tracks[k].state != State::empty) tick(tracks[k], position, s, input, gains[k], glide, sum);
    addFrame(out, numOut, i, sum.left, sum.right);

    history[historyNext] = input;
    historyNext = (historyNext + 1) % history.size();
  }

  for (auto& t : tracks) {
    t.writing = t.state == State::recording || t.state == State::overdubbing || t.dub > 0.0f;
    t.shownState = !t.clearing ? t.state : t.recordNext ? State::waiting : State::empty;
    t.shownLength = t.state == State::recording ? t.recorded : t.length.load();
    t.shownPosition = t.state == State::recording ? t.recorded : t.length > 0 ? place(t, t.now, clock) : 0;
  }
  framesFree = static_cast<int>((std::max(freeCount, kReserve) - kReserve) * static_cast<size_t>(kPageFrames));
}

// One sample of one track.
void Looper::tick(Track& t, std::int64_t position, const Segment& s, Frame input, Frame gains, float glide, Frame& sum) noexcept {
  if (t.state == State::waiting) startWaiting(t, s, position);
  if (t.state == State::recording) {
    recordFrame(t, input);
    return;
  }
  if (t.length == 0) return;
  if (t.clearing && t.gate <= 0.0f && t.dub <= 0.0f) {
    empty(t);
    return;
  }

  const float step = 1.0f / static_cast<float>(fadeFrames);
  if (t.dub <= 0.0f && t.fade == 0) {
    if (t.wantsUndo || t.wantsRedo) {
      const bool back = t.wantsUndo;
      (back ? t.wantsUndo : t.wantsRedo) = false;
      if (back ? t.undoable.load() : t.redoable.load()) {
        const Changing changing(t);
        t.undoable = !back;
        t.redoable = back;
        t.live = 1 - t.live;
      }
    }
    if (const Head want{0, t.reverse, t.half, t.live}; t.now != want) {
      t.from = t.now;
      t.now = want;
      t.fade = t.gate > 0.0f ? fadeFrames : 0;
    }
  }

  const bool sounds = t.state == State::playing || t.state == State::overdubbing;
  t.gate = bounded(t.gate + (sounds ? step : -step), 0.0f, 1.0f);
  if (t.gate > 0.0f) {
    auto f = read(t, t.now, clock);
    if (t.fade > 0) {
      const auto old = read(t, t.from, clock);
      const float g = fadeCurve(static_cast<float>(t.fade--) * step);
      f = {f.left + (old.left - f.left) * g, f.right + (old.right - f.right) * g};
    }
    const float g = fadeCurve(t.gate);
    sum.left += f.left * g * t.left.next(gains.left, glide);
    sum.right += f.right * g * t.right.next(gains.right, glide);
  } else {
    t.left.value = gains.left;
    t.right.value = gains.right;
  }

  const bool dubbing = t.state == State::overdubbing;
  if (dubbing && t.dub <= 0.0f) {
    if (t.fade > 0 || t.now.half) return;  // begins once the crossfade is over
    beginLayer(t);
    if (freeCount <= kReserve) {
      ranOut = true;
      t.undoable = false;
      t.state = State::playing;
      return;
    }
    ranOut = false;
  }
  t.dub = bounded(t.dub + (dubbing ? step : -step), 0.0f, 1.0f);
  if (t.dub <= 0.0f) return;
  const auto index = place(t, t.now, clock);
  if (dubbing && freeCount <= kReserve && t.table()[pageOf(index)] == t.otherTable()[pageOf(index)]) {
    ranOut = true;  // fades out on what was kept back
    t.state = State::playing;
  }
  if (auto* f = writable(t, index)) {
    const float g = fadeCurve(t.dub);
    *f = {f->left + input.left * g, f->right + input.right * g};
  }
}

// --- Export -----------------------------------------------------------------

juce::Result Looper::exportTrack(int track, const juce::File& file) const {
  if (!valid(track) || at(track).length == 0) return juce::Result::fail("There is no loop on this track.");
  const auto& t = at(track);
  const auto revision = t.revision.load();
  const int version = t.live;
  if (t.writing) return juce::Result::fail("Finish recording this loop before exporting it.");
  return write(file, t.length, [&, version](std::int64_t i) { return frame(t, version, i); }, [&] { return t.revision == revision; });
}

juce::Result Looper::exportMix(const juce::File& file) const {
  struct Source { const Track* track; Head head; Frame gains; std::uint32_t revision; };
  std::vector<Source> sources;
  std::int64_t length = 1;
  for (const auto& t : tracks) {
    const auto revision = t.revision.load();  // first, so that nothing below can change unnoticed
    if (t.length == 0) continue;
    if (t.writing) return juce::Result::fail("Finish recording before exporting the mix.");
    const Pan pan(t.pan);
    sources.push_back({&t, Head{0, t.reverse, t.half, t.live}, {t.level * pan.left, t.level * pan.right}, revision});
    length = std::lcm(length, t.length * (t.half ? 2 : 1));
    if (static_cast<double>(length) > 1800.0 * sampleRate)
      return juce::Result::fail("These loops take more than half an hour to come round together. Export them one by one.");
  }
  if (sources.empty()) return juce::Result::fail("There are no loops to export.");
  return write(
      file, length,
      [&](std::int64_t i) {
        Frame sum;
        for (const auto& source : sources) {
          const auto f = read(*source.track, source.head, i);
          sum.left += f.left * source.gains.left;
          sum.right += f.right * source.gains.right;
        }
        return sum;
      },
      [&] { return std::all_of(sources.begin(), sources.end(), [](const Source& x) { return x.track->revision == x.revision; }); });
}

juce::Result Looper::write(const juce::File& file, std::int64_t frames, const std::function<Frame(std::int64_t)>& frameAt,
                           const std::function<bool()>& unchanged) const {
  const auto failed = juce::Result::fail("Could not write " + file.getFullPathName());
  const auto changed = juce::Result::fail("A loop changed while it was being exported. Try again.");
  juce::TemporaryFile temp(file);
  std::unique_ptr<juce::OutputStream> stream = temp.getFile().createOutputStream();
  if (stream == nullptr) return failed;
  using Options = juce::AudioFormatWriterOptions;
  auto writer = juce::WavAudioFormat().createWriterFor(
      stream, Options{}.withSampleRate(sampleRate).withNumChannels(2).withBitsPerSample(32).withSampleFormat(Options::SampleFormat::floatingPoint));
  if (writer == nullptr) return failed;
  std::vector<float> left(8192), right(8192);
  for (std::int64_t done = 0; done < frames;) {
    const auto n = std::min<std::int64_t>(frames - done, 8192);
    for (std::int64_t i = 0; i < n; ++i) {
      const auto f = frameAt(done + i);
      left[static_cast<size_t>(i)] = f.left;
      right[static_cast<size_t>(i)] = f.right;
    }
    // The audio thread carries on meanwhile. If it changed a loop, what we
    // just read may be half of each.
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (!unchanged()) return changed;
    const float* channels[2] = {left.data(), right.data()};
    if (!writer->writeFromFloatArrays(channels, 2, static_cast<int>(n))) return failed;
    done += n;
  }
  if (!unchanged()) return changed;
  if (!writer->flush()) return failed;
  writer.reset();
  return temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : failed;
}

}  // namespace resoniq
