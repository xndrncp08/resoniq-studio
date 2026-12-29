// Fuzz, Bass Drive and Limiter.
#include "fx/FxEngines.h"
#include "fx/FxParts.h"

namespace fx {
namespace {

// One gain stage biased off centre. Its two rails are uneven, and flat beyond
// their knees: push the bias past one and anything quieter than the gap makes
// no sound at all, which is the gated splutter of a starved transistor.
class Fuzz final : public Clipper {
public:
  Fuzz() : Clipper(3) {}

private:
  static constexpr double kFarRail = 1.6;  // the soft side, relative to the hard one

  struct State {
    LowPass coupling;
    double last = 0.0;
    float envelope = 0.0f;
    float charge = 0.0f;
    bool primed = false;
  };

  void clear() noexcept override {
    Clipper::clear();
    states = {};
    for (Glide* g : {&bias, &charging, &loudness})
      g->reset();
  }

  void update(const FxValues& v, int numCh, bool independent) noexcept override {
    Clipper::update(v, numCh, independent);
    // 0.15 keeps some even harmonics at the bottom of the knob; from about 80%
    // the resting point sits past the rail and the gate closes.
    offset = Oversampled::stretched(bias.towards(0.15f + 0.0118f * v[2]));
    starve = Oversampled::stretched(charging.towards(0.004f * v[2]));
    // Turning Fuzz up should thicken the note, not just raise it.
    volume = Oversampled::stretched(loudness.towards(0.085f * dbToGain(3.0f - 0.5f * v[0])));
  }

  float driveGain(float knob) const noexcept override { return dbToGain(14.0f + 3.6f * knob); }
  float toneHz(float knob) const noexcept override {
    return 900.0f * std::pow(10.0f, knob * 0.1f);
  }

  static double curve(double v) noexcept {
    return v > 0.0 ? kneeCurve(v) : kFarRail * kneeCurve(v / kFarRail);
  }
  static double integral(double v) noexcept {
    return v > 0.0 ? kneeIntegral(v) : kFarRail * kFarRail * kneeIntegral(v / kFarRail);
  }

  void shape(float* x, int n, Ramp& gain, size_t c) noexcept override {
    const float cut = onePole(70.0f, kShapeRate);
    const float attack = onePole(120.0f, kShapeRate), release = onePole(2.0f, kShapeRate);
    const float recharge = onePole(5.0f, kShapeRate);
    State& s = states[c];
    Ramp rest = offset, drag = starve, out = volume;
    if (!s.primed) {  // start settled, or the bias itself would thump
      s.last = rest.value;
      s.primed = true;
    }
    for (int i = 0; i < n; ++i) {
      const float in = x[i] - s.coupling.process(x[i], cut);
      const float level = std::abs(in);
      s.envelope += (level > s.envelope ? attack : release) * (level - s.envelope);
      // A quiet signal loads the input down, so rolling the guitar back cleans
      // up faster than the gain alone would.
      const float loading = s.envelope / (s.envelope + 0.025f);
      // Loud notes charge the coupling capacitor and drag the bias with them.
      const float b = rest.next() + drag.next() * s.charge;
      const float y = antialiased(in * gain.next() * loading + b, s.last, curve, integral) -
                      static_cast<float>(curve(b));
      s.charge += recharge * (std::min(1.0f, std::abs(y)) - s.charge);
      x[i] = out.next() * y;
    }
    if (c == 0)
      after = {rest, drag, out};
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    Clipper::render(ch, numCh, n);
    offset = after[0];
    starve = after[1];
    volume = after[2];
  }

  std::array<State, 2> states;
  Glide bias, charging, loudness;
  Ramp offset, starve, volume;
  std::array<Ramp, 3> after;  // where channel 0 left them, for the next stretch
};

// Everything below the crossover stays clean; only what is above it is driven.
// Split and sum both happen at the shaper's rate, so the halves stay in phase.
class BassDrive final : public FxEngine {
  static constexpr float kRateUp = Oversampled::kShapeRate;
  static constexpr float kCeiling = 0.25f;
  static constexpr double kBias = 0.15;

  struct State {
    Crossover crossover;
    LowPass toneA, toneB, dc;
    double last = 0.0;
  };

  void clear() noexcept override {
    oversampled.reset();
    states = {};
    for (Glide* g : {&drive, &tone, &crossover, &blend, &loudness, &level})
      g->reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    const float db = 4.0f * v[0];
    gain = Oversampled::stretched(drive.towards(dbToGain(db) / kCeiling));
    cutoff = Oversampled::stretched(
        tone.towards(onePole(900.0f * std::pow(10.0f, 0.1f * v[1]), kRateUp)));
    split = Oversampled::stretched(crossover.towards(std::tan(kPi * v[2] / kRateUp)));
    // The first notch of Drive brings the driven path in; at the bottom only
    // the clean halves are left, and they add up flat.
    wet = Oversampled::stretched(blend.towards(0.01f * v[3] * std::min(1.0f, v[0])));
    makeup = Oversampled::stretched(loudness.towards(kCeiling * dbToGain(-0.22f * db)));
    out = level.towards(dbToGain(v[4]));
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    const auto rest = static_cast<float>(softCurve(kBias));
    const float dcCut = onePole(20.0f, kRateUp);
    const auto curve = [](double v) { return softCurve(v + kBias); };
    const auto integral = [](double v) { return softIntegral(v + kBias); };
    Ramp nextGain, nextWet, nextCutoff, nextSplit, nextMakeup;
    oversampled.process(ch, numCh, n, [&](size_t c, float* x, int count) {
      State& s = states[c];
      nextGain = gain;
      nextWet = wet;
      nextCutoff = cutoff;
      nextSplit = split;
      nextMakeup = makeup;
      Split::Coefficients k{};
      for (int i = 0; i < count; ++i) {
        // Once per base-rate sample is smooth enough for a crossover.
        const float g = nextSplit.next();
        if (i % Oversampled::kFactor == 0)
          k = Split::warped(g);
        const auto [low, high] = s.crossover.process(x[i], k);
        float y = antialiased(high * nextGain.next(), s.last, curve, integral) - rest;
        y -= s.dc.process(y, dcCut);
        const float f = nextCutoff.next();
        y = nextMakeup.next() * s.toneB.process(s.toneA.process(y, f), f);
        x[i] = low + high + nextWet.next() * (y - high);
      }
    });
    gain = nextGain;
    wet = nextWet;
    cutoff = nextCutoff;
    split = nextSplit;
    makeup = nextMakeup;
    Ramp ramp;
    for (int c = 0; c < numCh; ++c) {
      ramp = out;
      for (int i = 0; i < n; ++i)
        ch[c][i] *= ramp.next();
    }
    out = ramp;
  }

  Oversampled oversampled;
  std::array<State, 2> states;
  Glide drive, tone, crossover, blend, loudness, level;
  Ramp gain, wet, cutoff, split, makeup, out;
};

// The envelope never sits below the sample it is about to divide by, so the
// ceiling holds from the first one without looking ahead.
class Limiter final : public FxEngine {
  // Holding the peak this long before letting go keeps the gain still between
  // the crests of a low note, where a plain release would distort it.
  static constexpr int kHoldSamples = 576;  // 12 ms

  struct State {
    float envelope = 0.0f;
    int hold = 0;
  };

  void clear() noexcept override {
    states = {};
    gain.reset();
    ceiling.reset();
    gainReduction.store(0.0f, std::memory_order_relaxed);
  }

  void update(const FxValues& v, int numCh, bool independent) noexcept override {
    input = gain.towards(dbToGain(v[0]));
    top = ceiling.towards(dbToGain(v[1]));
    release = smoothingForMs(v[2]);
    linked = numCh > 1 && !independent;
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    float deepest = 1.0f;
    for (int i = 0; i < n; ++i) {
      const float g = input.next(), limit = top.next();
      for (int c = 0; c < numCh; ++c)
        ch[c][i] *= g;
      if (linked) {
        const float r = follow(states[0], std::max(std::abs(ch[0][i]), std::abs(ch[1][i])), limit);
        for (int c = 0; c < 2; ++c)
          ch[c][i] = juce::jlimit(-limit, limit, ch[c][i] * r);
        deepest = std::min(deepest, r);
      } else {
        for (int c = 0; c < numCh; ++c) {
          const float r = follow(states[static_cast<size_t>(c)], std::abs(ch[c][i]), limit);
          ch[c][i] = juce::jlimit(-limit, limit, ch[c][i] * r);
          deepest = std::min(deepest, r);
        }
      }
    }
    gainReduction.store(-20.0f * std::log10(deepest), std::memory_order_relaxed);
  }

  float follow(State& s, float level, float limit) noexcept {
    if (level >= s.envelope) {
      s.envelope = level;
      s.hold = kHoldSamples;
    } else if (s.hold > 0) {
      --s.hold;
    } else {
      s.envelope += release * (level - s.envelope);
    }
    return s.envelope > limit ? limit / s.envelope : 1.0f;
  }

  std::array<State, 2> states;
  Glide gain, ceiling;
  Ramp input, top;
  float release = 0.0f;
  bool linked = false;
};

}  // namespace

std::unique_ptr<FxEngine> makeFuzz() { return std::make_unique<Fuzz>(); }
std::unique_ptr<FxEngine> makeBassDrive() { return std::make_unique<BassDrive>(); }
std::unique_ptr<FxEngine> makeLimiter() { return std::make_unique<Limiter>(); }

}  // namespace fx
