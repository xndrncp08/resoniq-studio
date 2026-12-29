#include "studio/recording/Player.h"

#include <map>

#include "TrackStream.h"
#include "studio/recording/MixPlan.h"

namespace resoniq {

using rec::AudioFiles;
using rec::ClipLayer;
using rec::MixPlan;
using rec::TrackStream;

namespace {

using Vector = juce::FloatVectorOperations;

// What has to outlive a change of plan so that the change can glide. One per
// track and one for the master. Audio thread, apart from the peaks.
struct StripState {
  explicit StripState(int edgeLength) : edge(edgeLength), tail(2, edgeLength), grabbed(2, edgeLength) { tail.clear(); }

  const int edge;
  std::atomic<float> peaks[2]{};

  // ---- playing ----
  TrackStream* stream{nullptr};
  bool rolling{false};     // the stream is being heard
  std::int64_t next{-1};   // where the stream stands or was asked to go; -1: not known
  std::int64_t missed{0};  // samples waited for in a row
  bool starved{false};     // waiting because the disk fell behind, not because of a jump
  int joinLeft{0};         // samples of ramp still to come after joining a stream midway
  float last[2]{};
  juce::AudioBuffer<float> tail, grabbed;  // what was cut off, fading out
  int tailLeft{0};

  void adopt(TrackStream* fresh) noexcept {
    if (fresh == stream) return;
    leave();
    stream = fresh;
    next = -1;
    missed = 0;
  }

  // Stops hearing the stream: its next few milliseconds become the tail.
  void leave() noexcept {
    if (!rolling) return;
    rolling = false;
    next = -1;
    auto *l = grabbed.getWritePointer(0), *r = grabbed.getWritePointer(1);
    const int n = stream->read(-1, l, r, edge);
    Vector::clear(l + n, edge - n);
    Vector::clear(r + n, edge - n);
    join(l, r, n);
    fadeOut();
  }

  // Ramps `grabbed` down and adds it to what is left of an earlier tail.
  void fadeOut() noexcept {
    for (int c = 0; c < 2; ++c) {
      auto* old = tail.getWritePointer(c);
      const auto* fresh = grabbed.getReadPointer(c);
      const int gone = edge - tailLeft;
      for (int i = 0; i < edge; ++i)
        old[i] = (i < tailLeft ? old[gone + i] : 0.0f) + fresh[i] * (1.0f - static_cast<float>(i) / static_cast<float>(edge));
    }
    tailLeft = edge;
  }

  void join(float* l, float* r, int n) noexcept {
    for (int i = 0; i < n && joinLeft > 0; ++i, --joinLeft) {
      const float gain = static_cast<float>(edge - joinLeft) / static_cast<float>(edge);
      l[i] *= gain;
      r[i] *= gain;
    }
  }

  bool addTail(float* l, float* r, int n) noexcept {
    const int count = std::min(n, tailLeft);
    if (count == 0) return false;
    Vector::add(l, tail.getReadPointer(0, edge - tailLeft), count);
    Vector::add(r, tail.getReadPointer(1, edge - tailLeft), count);
    tailLeft -= count;
    return true;
  }

  // Fills the buffers with [at, at + n). Returns how many samples the disk still owes.
  int pull(std::int64_t at, bool playing, float* l, float* r, int n, bool& silent) noexcept {
    int got = 0;
    if (stream != nullptr) {
      if (rolling && (!playing || at != next)) leave();
      if (next != at) {
        const bool there = stream->find(at) == TrackStream::Found::yes;
        // While parked, wait at the exact spot, so that playing can start there without a ramp.
        if (!there || (!playing && !stream->atStart())) stream->request(at);
        next = at;
        missed = 0;
      }
      if (playing) {
        if (const auto found = stream->find(at); found == TrackStream::Found::yes) {
          if (!rolling) joinLeft = stream->atStart() ? 0 : edge;
          rolling = true;
          got = stream->read(at, l, r, n);
          join(l, r, got);
          if (got > 0) {
            last[0] = l[got - 1];
            last[1] = r[got - 1];
          }
          missed = 0;
          starved = false;
        } else if (found == TrackStream::Found::elsewhere || missed > edge * 100) {  // half a second
          stream->request(at);
          missed = 0;
        }
        next = stream->after(at, n);
      } else {
        stream->makeRoom();
      }
    }
    Vector::clear(l + got, n - got);
    Vector::clear(r + got, n - got);
    bool sounding = addTail(l, r, got) || got > 0;
    if (playing && stream != nullptr && got < n) {
      missed += n - got;
      if (rolling) {  // ran dry: let the last sample sink rather than drop
        rolling = false;
        starved = true;
        for (int c = 0; c < 2; ++c) Vector::fill(grabbed.getWritePointer(c), last[c], edge);
        fadeOut();
      }
    }
    if (!playing) starved = false;
    sounding = addTail(l + got, r + got, n - got) || sounding;
    silent = !sounding;
    return starved ? n - got : 0;
  }

  // ---- gain ----
  bool settled{false};
  float lastGain[2]{}, offset[2]{};
  int offsetLeft{0};

  // After a jump or a new plan the gains start from where they were.
  void glide(float* l, float* r, int n, bool mayHaveJumped) noexcept {
    if (settled && mayHaveJumped) {
      offset[0] = lastGain[0] - l[0];
      offset[1] = lastGain[1] - r[0];
      offsetLeft = juce::exactlyEqual(offset[0], 0.0f) && juce::exactlyEqual(offset[1], 0.0f) ? 0 : edge;
    }
    settled = true;
    for (int i = 0; i < n && offsetLeft > 0; ++i, --offsetLeft) {
      const float share = static_cast<float>(offsetLeft) / static_cast<float>(edge);
      l[i] += offset[0] * share;
      r[i] += offset[1] * share;
    }
    lastGain[0] = l[n - 1];
    lastGain[1] = r[n - 1];
  }

  // ---- routing ----
  const StripState* bus{nullptr};  // where it goes; null for the master
  static constexpr int kNone = -2;
  int oldBus{kNone};  // the number, in the current plan, of the bus it is leaving

  void meter(const float* l, const float* r, int n) noexcept {
    int c = 0;
    for (const auto* side : {l, r}) {
      const auto range = Vector::findMinAndMax(side, n);
      const float peak = std::max(-range.getStart(), range.getEnd());
      if (peak > peaks[c].load(std::memory_order_relaxed)) peaks[c].store(peak, std::memory_order_relaxed);
      ++c;
    }
  }
};

struct RigLane {
  int handle{0};
  AutomationLane lane;
};

// Everything the audio thread needs for one version of the session. Built and
// freed on the message thread, and never changed once handed over, apart from
// the scratch buffers and the streams, which have their own rules.
struct Plan {
  struct Slot {
    juce::String id, busId;
    std::shared_ptr<StripState> state;
    std::shared_ptr<TrackStream> stream;  // null: no clips
    int live{-1};  // the rig's handle for it
    bool gone{false};  // its track was removed; stays for one more plan so it can fade out
  };
  MixPlan mix;
  rec::MixBuffers buffers;
  std::vector<Slot> slots;  // one per strip of the mix
  std::vector<RigLane> rigLanes;
  std::shared_ptr<AudioFiles> files;  // streaming thread
  std::int64_t loopStart{0}, loopEnd{0};
  std::atomic<bool> ready{false};

  Plan(MixPlan m, int maxBlock) : mix(std::move(m)), buffers(mix.numBuses, maxBlock) {}
};

}  // namespace

struct Player::Impl : juce::Thread, rec::MixSource {
  Impl() : juce::Thread("Studio player") { startThread(Priority::high); }
  ~Impl() override {
    signalThreadShouldExit();
    notify();
    stopThread(-1);
  }

  // ---- message thread ----

  double rate{0.0};
  int maxBlock{0}, edge{240};
  std::shared_ptr<const SessionData> session;
  juce::File folder;
  std::vector<LiveTrack> liveTracks;
  std::map<juce::String, std::shared_ptr<StripState>> states;
  std::shared_ptr<StripState> master;
  std::shared_ptr<AudioFiles> files;
  juce::File filesFolder;

  void publish(const std::function<int(const juce::String&, const juce::String&)>& handleOf) {
    if (session == nullptr || maxBlock == 0) return;
    if (files == nullptr || filesFolder != folder) {
      files = std::make_shared<AudioFiles>(folder, rate);
      filesFolder = folder;
    }
    std::shared_ptr<Plan> previous;
    {
      const juce::ScopedLock lock(plansLock);
      if (!plans.empty()) previous = plans.back();
    }
    MixPlan mix(*session);
    std::vector<Plan::Slot> slots;
    std::vector<RigLane> rigLanes;
    const auto loopStart = session->loop.on ? session->loop.start : 0;
    const auto loopEnd = session->loop.on ? session->loop.end : 0;
    for (const auto& track : session->tracks) {
      auto& slot = slots.emplace_back();
      slot.id = track.id;
      slot.busId = track.output;
      if (handleOf)
        for (const auto& lane : track.lanes)
          if (lane.target != AutomationLane::kLevel && lane.target != AutomationLane::kPan)
            if (const int handle = handleOf(track.id, lane.target); handle >= 0) rigLanes.push_back({handle, lane});
      const auto live = std::find_if(liveTracks.begin(), liveTracks.end(), [&](const auto& l) { return l.trackId == track.id; });
      const bool isLive = live != liveTracks.end();
      if (isLive) slot.live = live->handle;
      auto& state = states[stateName(track.id, isLive)];
      if (state == nullptr) state = std::make_shared<StripState>(edge);
      slot.state = state;
      const auto lead = isLive ? std::max(0, live->latencySamples) : 0;
      auto layer = ClipLayer::of(track, isLive, rate);
      if (layer.parts.empty()) continue;
      const auto old = previous == nullptr ? nullptr : streamOf(*previous, track.id);
      slot.stream = old != nullptr && old->isFor(layer, lead, loopStart, loopEnd)
                        ? old
                        : std::make_shared<TrackStream>(std::move(layer), lead, loopStart, loopEnd, rate);
    }
    // Tracks that are gone stay, silent, until the audio thread has seen a
    // plan that says so.
    const bool seen = previous != nullptr && previous.get() == current.load();
    if (previous != nullptr) {
      for (std::size_t i = 0; i < previous->slots.size(); ++i) {
        auto slot = previous->slots[i];
        const bool stillThere = std::any_of(slots.begin(), slots.end(), [&](const auto& s) { return s.state == slot.state; });
        if (stillThere || (slot.gone && seen)) continue;
        slot.gone = true;
        slot.stream = nullptr;
        auto strip = previous->mix.strips[i];
        if (strip.isBus) strip.number = mix.numBuses++;
        mix.strips.push_back(std::move(strip));
        slots.push_back(std::move(slot));
      }
      for (std::size_t i = 0; i < slots.size(); ++i) {
        if (!slots[i].gone || mix.strips[i].isBus) continue;
        mix.strips[i].bus = -1;
        for (std::size_t b = 0; b < slots.size(); ++b)
          if (mix.strips[b].isBus && slots[b].id == slots[i].busId) mix.strips[i].bus = mix.strips[b].number;
      }
    }
    const auto plan = std::make_shared<Plan>(std::move(mix), maxBlock);
    plan->slots = std::move(slots);
    plan->rigLanes = std::move(rigLanes);
    plan->files = files;
    plan->loopStart = loopStart;
    plan->loopEnd = loopEnd;
    {
      const juce::ScopedLock lock(plansLock);
      plans.push_back(plan);
    }
    pending.store(plan.get());
    notify();
    collect();
    for (auto it = states.begin(); it != states.end();) it = it->second.use_count() == 1 ? states.erase(it) : std::next(it);
  }

  static std::shared_ptr<TrackStream> streamOf(const Plan& plan, const juce::String& id) {
    for (const auto& slot : plan.slots)
      if (slot.id == id && !slot.gone) return slot.stream;
    return nullptr;
  }

  // Playing through the rig counts as another strip, so switching to it and
  // back fades from one to the other like any change of tracks.
  static juce::String stateName(const juce::String& id, bool live) { return live ? id + " live" : id; }

  // Frees the plans the audio thread can no longer be looking at. The order of
  // the reads matters: it goes from `pending` to `candidate` to `current`.
  void collect() {
    std::vector<std::shared_ptr<Plan>> unused;  // freed after the lock is released
    const juce::ScopedLock lock(plansLock);
    const auto* waiting = pending.load();
    const auto* taken = candidate.load();
    const auto* playing = current.load();
    std::erase_if(plans, [&](auto& plan) {
      if (plan.get() == waiting || plan.get() == taken || plan.get() == playing || plan.use_count() > 1) return false;
      unused.push_back(std::move(plan));
      return true;
    });
  }

  // ---- streaming thread ----

  void run() override {
    std::vector<std::shared_ptr<Plan>> work;
    while (!threadShouldExit()) {
      {
        const juce::ScopedLock lock(plansLock);
        work = plans;
      }
      bool busy = false;
      for (const auto& plan : work) {
        bool started = true;
        for (const auto& slot : plan->slots) {
          if (slot.stream == nullptr) continue;
          // A little for each in turn, so after a seek all of them are soon back.
          busy = slot.stream->fill(*plan->files, playhead.load(), 16) > 0 || busy;
          started = started && slot.stream->hasStarted();
        }
        if (started) plan->ready.store(true);
        if (const auto& found = plan->files->problems(); found.size() > 0) {
          const juce::ScopedLock lock(plansLock);
          for (const auto& p : found) problems.addIfNotAlreadyThere(p);
        }
      }
      work.clear();
      if (!busy) wait(3);
    }
  }

  // ---- audio thread ----

  void adoptPending() noexcept {
    auto* now = current.load(std::memory_order_relaxed);
    auto* fresh = pending.load();
    if (fresh == now || fresh == nullptr || changeLeft > 0) return;
    candidate.store(fresh);
    if (pending.load() == fresh && fresh->ready.load()) {
      for (std::size_t i = 0; i < fresh->slots.size(); ++i) {
        auto& state = *fresh->slots[i].state;
        state.adopt(fresh->slots[i].stream.get());
        const auto numberOf = [&](const StripState* bus) {
          for (std::size_t b = 0; b < fresh->slots.size(); ++b)
            if (fresh->mix.strips[b].isBus && fresh->slots[b].state.get() == bus) return fresh->mix.strips[b].number;
          return -1;
        };
        const StripState* bus = nullptr;
        for (std::size_t b = 0; b < fresh->slots.size(); ++b)
          if (fresh->mix.strips[b].isBus && fresh->mix.strips[b].number == fresh->mix.strips[i].bus) bus = fresh->slots[b].state.get();
        state.oldBus = state.settled && bus != state.bus ? numberOf(state.bus) : StripState::kNone;
        state.bus = bus;
      }
      if (now != nullptr) changeLeft = edge;
      gainsMayJump = true;
      current.store(fresh);
    }
    candidate.store(nullptr);
  }

  void process(const Segment& s, float* left, float* right, LiveRig* liveRig) noexcept {
    adoptPending();
    auto* plan = current.load(std::memory_order_relaxed);
    if (plan == nullptr || s.length <= 0) return;
    rig = liveRig;
    segmentPlaying = s.playing;
    gainsMayJump = gainsMayJump || s.jumped || s.playing != wasPlaying;
    wasPlaying = s.playing;
    for (int done = 0; done < s.length;) {
      const int n = std::min(maxBlock, s.length - done);
      const auto at = s.position + (s.playing ? done : 0);
      position = at;
      if (rig != nullptr)
        for (const auto& lane : plan->rigLanes) rig->setParameter(lane.handle, lane.lane.valueAt(at));
      mixBlock(plan->mix, plan->buffers, *this, at, s.playing, left + done, right + done, n);
      gainsMayJump = false;
      changeLeft = std::max(0, changeLeft - n);
      done += n;
    }
    auto end = s.position + (s.playing ? s.length : 0);
    if (s.playing && s.position < plan->loopEnd && end == plan->loopEnd) end = plan->loopStart;
    playhead.store(end);
  }

  StripState& stateOf(int strip) noexcept {
    return strip < 0 ? *master : *current.load(std::memory_order_relaxed)->slots[static_cast<std::size_t>(strip)].state;
  }

  bool pull(int strip, float* l, float* r, int n) noexcept override {
    const auto& slot = current.load(std::memory_order_relaxed)->slots[static_cast<std::size_t>(strip)];
    bool silent = true;
    missed.fetch_add(slot.state->pull(position, segmentPlaying, l, r, n, silent), std::memory_order_relaxed);
    if (slot.live < 0 || rig == nullptr || (slot.gone && changeLeft == 0)) return !silent;
    rig->process(slot.live, l, r, n);
    if (slot.gone) {
      Vector::multiply(l, oldShare(n), n);
      Vector::multiply(r, share.data(), n);
    }
    return true;
  }
  void adjustGains(int strip, float* l, float* r, int n) noexcept override { stateOf(strip).glide(l, r, n, gainsMayJump); }
  OldRoute oldRoute(int strip, int n) noexcept override {
    const auto& state = stateOf(strip);
    if (state.oldBus == StripState::kNone || changeLeft == 0) return {};
    return {oldShare(n), state.oldBus};
  }
  // How much of what the last plan did differently is still heard.
  const float* oldShare(int n) noexcept {
    for (int i = 0; i < n; ++i) share[static_cast<std::size_t>(i)] = static_cast<float>(std::max(0, changeLeft - i)) / static_cast<float>(edge);
    return share.data();
  }
  void meter(int strip, const float* l, const float* r, int n) noexcept override { stateOf(strip).meter(l, r, n); }

  bool wasPlaying{false}, segmentPlaying{false}, gainsMayJump{false};
  int changeLeft{0};  // samples until the last change of plan has faded over
  std::int64_t position{0};
  LiveRig* rig{nullptr};
  std::vector<float> share;

  // ---- shared ----

  juce::CriticalSection plansLock;  // never taken by the audio thread
  std::vector<std::shared_ptr<Plan>> plans;
  juce::StringArray problems;

  // The audio thread names a plan in `candidate` before it looks inside, and
  // in `current` before it lets go of `candidate`.
  std::atomic<Plan*> pending{nullptr}, candidate{nullptr}, current{nullptr};
  std::atomic<std::int64_t> playhead{0}, missed{0};
};

Player::Player() : impl(std::make_unique<Impl>()) {}
Player::~Player() = default;

void Player::prepare(double sampleRate, int maxBlockSize) {
  auto& p = *impl;
  p.pending.store(nullptr);
  p.current.store(nullptr);
  {
    const juce::ScopedLock lock(p.plansLock);
    p.plans.clear();
  }
  p.states.clear();
  p.files = nullptr;
  p.rate = sampleRate;
  p.maxBlock = maxBlockSize;
  p.edge = juce::roundToInt(sampleRate * 0.005);
  p.master = std::make_shared<StripState>(p.edge);
  p.share.assign(static_cast<std::size_t>(maxBlockSize), 0.0f);
  p.changeLeft = 0;
  p.wasPlaying = false;
  if (p.session != nullptr) setSession(p.session, p.folder);
}

juce::Result Player::setSession(std::shared_ptr<const SessionData> data, const juce::File& audioFolder) {
  impl->session = std::move(data);
  impl->folder = audioFolder;
  if (impl->maxBlock > 0 && std::abs(impl->session->sampleRate - impl->rate) > 0.5) {
    const auto rates = juce::String(impl->session->sampleRate) + " Hz and the audio device at " + juce::String(impl->rate) + " Hz.";
    SessionData nothing;
    nothing.sampleRate = impl->rate;
    const auto real = std::exchange(impl->session, std::make_shared<const SessionData>(std::move(nothing)));
    impl->publish(nullptr);
    impl->session = real;
    return juce::Result::fail("The session is at " + rates);
  }
  impl->publish(rigParameter);
  return juce::Result::ok();
}

void Player::setLiveTracks(std::vector<LiveTrack> tracks) {
  impl->liveTracks = std::move(tracks);
  impl->publish(rigParameter);
}

void Player::update() { impl->collect(); }

bool Player::isReady(std::int64_t position) const {
  const auto* now = impl->current.load();
  if (now == nullptr || now != impl->pending.load() || impl->playhead.load() != position) return false;
  return std::all_of(now->slots.begin(), now->slots.end(), [](const auto& s) { return s.stream == nullptr || s.stream->isPrimed(); });
}

int Player::bufferedSamples() const {
  int least = std::numeric_limits<int>::max();
  if (const auto* now = impl->current.load())
    for (const auto& s : now->slots)
      if (s.stream != nullptr) least = std::min(least, s.stream->buffered());
  return least;
}

std::pair<float, float> Player::takePeak(const juce::String& trackId) {
  std::pair<float, float> peak{0.0f, 0.0f};
  const auto add = [&peak](StripState& state) {
    peak.first = std::max(peak.first, state.peaks[0].exchange(0.0f));
    peak.second = std::max(peak.second, state.peaks[1].exchange(0.0f));
  };
  if (trackId.isEmpty() && impl->master != nullptr) add(*impl->master);
  for (const bool live : {false, true})
    if (const auto found = impl->states.find(Impl::stateName(trackId, live)); found != impl->states.end()) add(*found->second);
  return peak;
}

std::int64_t Player::missedSamples() const noexcept { return impl->missed.load(); }

juce::StringArray Player::problems() const {
  const juce::ScopedLock lock(impl->plansLock);
  return impl->problems;
}

void Player::process(const Segment& s, float* left, float* right, LiveRig* rig) noexcept { impl->process(s, left, right, rig); }

}  // namespace resoniq
