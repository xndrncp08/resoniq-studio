#include "studio/recording/MixPlan.h"

namespace resoniq::rec {

constexpr int kGrid = 256;

void panGains(double pan, float& left, float& right) noexcept {
  if (juce::exactlyEqual(pan, 0.0)) {  // exactly 1, so an untouched track passes bit for bit
    left = right = 1.0f;
    return;
  }
  const double angle = (std::clamp(pan, -1.0, 1.0) + 1.0) * juce::MathConstants<double>::pi / 4.0;
  left = static_cast<float>(juce::MathConstants<double>::sqrt2 * std::cos(angle));
  right = static_cast<float>(juce::MathConstants<double>::sqrt2 * std::sin(angle));
}

void StripGain::evaluate(std::int64_t at, float& l, float& r) const noexcept {
  const double db = level.points.empty() ? levelDb : static_cast<double>(level.valueAt(at));
  panGains(position.points.empty() ? pan : static_cast<double>(position.valueAt(at)), l, r);
  const float gain = juce::Decibels::decibelsToGain(static_cast<float>(db));
  l *= gain;
  r *= gain;
}

void StripGain::fill(std::int64_t at, bool moving, float* outLeft, float* outRight, int n) const noexcept {
  if (!audible) {
    juce::FloatVectorOperations::clear(outLeft, n);
    juce::FloatVectorOperations::clear(outRight, n);
    return;
  }
  if (level.points.empty() && position.points.empty()) {
    juce::FloatVectorOperations::fill(outLeft, left, n);
    juce::FloatVectorOperations::fill(outRight, right, n);
    return;
  }
  for (int done = 0; done < n;) {
    const auto now = at + (moving ? done : 0);
    const auto cell = now / kGrid * kGrid;
    float l0, r0, l1, r1;
    evaluate(cell, l0, r0);
    evaluate(cell + kGrid, l1, r1);
    const int count = moving ? static_cast<int>(std::min<std::int64_t>(n - done, cell + kGrid - now)) : n - done;
    for (int i = 0; i < count; ++i) {
      const float t = static_cast<float>(now - cell + (moving ? i : 0)) / kGrid;
      outLeft[done + i] = l0 + (l1 - l0) * t;
      outRight[done + i] = r0 + (r1 - r0) * t;
    }
    done += count;
  }
}

MixPlan::MixPlan(const SessionData& d) {
  const bool anySolo = std::any_of(d.tracks.begin(), d.tracks.end(), [](const Track& t) { return t.solo; });
  const auto makeGain = [](double levelDb, double pan) {
    StripGain g;
    g.levelDb = levelDb;
    g.pan = pan;
    panGains(pan, g.left, g.right);
    const float level = juce::Decibels::decibelsToGain(static_cast<float>(levelDb));
    g.left *= level;
    g.right *= level;
    return g;
  };
  master = makeGain(d.masterDb, 0.0);
  for (const auto& t : d.tracks) {
    auto& s = strips.emplace_back();
    s.isBus = t.kind == TrackKind::bus;
    if (s.isBus) s.number = numBuses++;
    s.gain = makeGain(t.levelDb, t.pan);
    if (const auto* lane = t.lane(AutomationLane::kLevel)) s.gain.level = *lane;
    if (const auto* lane = t.lane(AutomationLane::kPan)) s.gain.position = *lane;
    // Solo a track and its bus has to stay open; solo a bus and so do its tracks.
    const auto* bus = t.output.isEmpty() ? nullptr : findTrack(d, t.output);
    bool heard = t.solo || (bus != nullptr && bus->solo);
    if (s.isBus)
      for (const auto& other : d.tracks) heard = heard || (other.output == t.id && other.solo);
    s.gain.audible = !t.mute && (!anySolo || heard);
  }
  for (std::size_t i = 0; i < strips.size(); ++i)
    for (std::size_t b = 0; b < strips.size(); ++b)
      if (strips[b].isBus && d.tracks[b].id == d.tracks[i].output) strips[i].bus = strips[b].number;
}

void mixBlock(const MixPlan& plan, MixBuffers& buffers, MixSource& source, std::int64_t at, bool moving, float* outLeft,
              float* outRight, int n) noexcept {
  using Vector = juce::FloatVectorOperations;
  const juce::ScopedNoDenormals noDenormals;
  auto *gainL = buffers.gains.getWritePointer(0), *gainR = buffers.gains.getWritePointer(1);
  auto *masterL = buffers.master.getWritePointer(0), *masterR = buffers.master.getWritePointer(1);
  Vector::clear(masterL, n);
  Vector::clear(masterR, n);
  for (int c = 0; c < 2 * plan.numBuses; ++c) Vector::clear(buffers.buses.getWritePointer(c), n);

  const auto finish = [&](int strip, const StripGain& gain, float* l, float* r) {
    gain.fill(at, moving, gainL, gainR, n);
    source.adjustGains(strip, gainL, gainR, n);
    Vector::multiply(l, gainL, n);
    Vector::multiply(r, gainR, n);
    source.meter(strip, l, r, n);
  };
  // Tracks first, then the buses they feed.
  for (const bool buses : {false, true}) {
    for (std::size_t i = 0; i < plan.strips.size(); ++i) {
      const auto& strip = plan.strips[i];
      if (strip.isBus != buses) continue;
      auto *l = buffers.strip.getWritePointer(0), *r = buffers.strip.getWritePointer(1);
      if (buses) {
        l = buffers.buses.getWritePointer(2 * strip.number);
        r = buffers.buses.getWritePointer(2 * strip.number + 1);
      } else if (!source.pull(static_cast<int>(i), l, r, n)) {
        Vector::clear(l, n);
        Vector::clear(r, n);
      }
      finish(static_cast<int>(i), strip.gain, l, r);
      const auto left = [&](int bus) { return bus < 0 ? masterL : buffers.buses.getWritePointer(2 * bus); };
      const auto right = [&](int bus) { return bus < 0 ? masterR : buffers.buses.getWritePointer(2 * bus + 1); };
      if (const auto old = source.oldRoute(static_cast<int>(i), n); old.share != nullptr) {
        Vector::addWithMultiply(left(old.bus), l, old.share, n);
        Vector::addWithMultiply(right(old.bus), r, old.share, n);
        Vector::subtractWithMultiply(l, l, old.share, n);
        Vector::subtractWithMultiply(r, r, old.share, n);
      }
      Vector::add(left(strip.bus), l, n);
      Vector::add(right(strip.bus), r, n);
    }
  }
  finish(-1, plan.master, masterL, masterR);
  Vector::add(outLeft, masterL, n);
  Vector::add(outRight, masterR, n);
}

}  // namespace resoniq::rec
