#include "FxEngine.h"

#include "fx/FxEngines.h"
#include "fx/FxParts.h"

namespace {

constexpr std::array<FxSpec, kNumFxKinds> kSpecs{{
    {FxKind::Compressor, "compressor", "Compressor", 1.0f, 5,
     {{{"threshold", "Threshold", "dB", -60.0f, 0.0f, -24.0f},
       {"ratio", "Ratio", ":1", 1.0f, 20.0f, 4.0f, 4.0f},
       {"attack", "Attack", "ms", 0.1f, 100.0f, 10.0f, 10.0f},
       {"release", "Release", "ms", 20.0f, 1000.0f, 120.0f, 150.0f},
       {"makeup", "Makeup", "dB", 0.0f, 24.0f, 6.0f}}}},
    {FxKind::Boost, "boost", "Boost", 1.0f, 3,
     {{{"gain", "Gain", "dB", 0.0f, 30.0f, 6.0f},
       {"tight", "Tight", "Hz", 20.0f, 500.0f, 20.0f, 100.0f},
       {"bright", "Bright", "dB", -12.0f, 12.0f, 0.0f}}}},
    {FxKind::Overdrive, "overdrive", "Overdrive", 1.0f, 3,
     {{{"drive", "Drive", "", 0.0f, 10.0f, 4.0f},
       {"tone", "Tone", "", 0.0f, 10.0f, 5.0f},
       {"level", "Level", "dB", -24.0f, 12.0f, 0.0f}}}},
    {FxKind::Distortion, "distortion", "Distortion", 1.0f, 3,
     {{{"drive", "Drive", "", 0.0f, 10.0f, 5.0f},
       {"tone", "Tone", "", 0.0f, 10.0f, 5.0f},
       {"level", "Level", "dB", -24.0f, 12.0f, 0.0f}}}},
    {FxKind::Wah, "wah", "Wah", 1.0f, 3,
     {{{"position", "Pedal", "%", 0.0f, 100.0f, 50.0f},
       {"resonance", "Resonance", "", 1.0f, 10.0f, 4.0f},
       {"sensitivity", "Auto", "%", 0.0f, 100.0f, 0.0f}}}},
    {FxKind::Phaser, "phaser", "Phaser", 0.5f, 4,
     {{{"rate", "Rate", "Hz", 0.03f, 8.0f, 0.5f, 0.7f},
       {"depth", "Depth", "%", 0.0f, 100.0f, 70.0f},
       {"feedback", "Feedback", "%", 0.0f, 90.0f, 30.0f},
       {"centre", "Centre", "Hz", 200.0f, 3000.0f, 800.0f, 800.0f}}}},
    {FxKind::Chorus, "chorus", "Chorus", 0.5f, 3,
     {{{"rate", "Rate", "Hz", 0.05f, 6.0f, 0.8f, 0.9f},
       {"depth", "Depth", "%", 0.0f, 100.0f, 45.0f},
       {"width", "Width", "%", 0.0f, 100.0f, 100.0f}}}},
    {FxKind::Flanger, "flanger", "Flanger", 0.5f, 4,
     {{{"rate", "Rate", "Hz", 0.03f, 5.0f, 0.25f, 0.5f},
       {"depth", "Depth", "%", 0.0f, 100.0f, 70.0f},
       {"manual", "Manual", "ms", 0.3f, 8.0f, 2.0f, 2.0f},
       {"feedback", "Feedback", "%", -90.0f, 90.0f, 45.0f}}}},
    {FxKind::Delay, "delay", "Delay", 0.35f, 4,
     {{{"time", "Time", "ms", 20.0f, 2000.0f, 380.0f, 400.0f},
       {"feedback", "Feedback", "%", 0.0f, 95.0f, 35.0f},
       {"tone", "Tone", "Hz", 800.0f, 14000.0f, 5000.0f, 3500.0f},
       {"pingpong", "Ping-Pong", "", 0.0f, 1.0f, 0.0f, 0.0f, true}}}},
    {FxKind::Reverb, "reverb", "Reverb", 0.3f, 5,
     {{{"decay", "Decay", "s", 0.2f, 12.0f, 2.0f, 2.2f},
       {"size", "Size", "%", 0.0f, 100.0f, 60.0f},
       {"damping", "Damping", "Hz", 1000.0f, 16000.0f, 6000.0f, 4500.0f},
       {"predelay", "Pre-delay", "ms", 0.0f, 150.0f, 15.0f, 35.0f},
       {"lowcut", "Low Cut", "Hz", 20.0f, 500.0f, 120.0f, 120.0f}}}},
    {FxKind::Fuzz, "fuzz", "Fuzz", 1.0f, 4,
     {{{"fuzz", "Fuzz", "", 0.0f, 10.0f, 6.0f},
       {"tone", "Tone", "", 0.0f, 10.0f, 5.0f},
       {"bias", "Bias", "%", 0.0f, 100.0f, 30.0f},
       {"level", "Level", "dB", -24.0f, 12.0f, 0.0f}}}},
    {FxKind::BassDrive, "bassdrive", "Bass Drive", 1.0f, 5,
     {{{"drive", "Drive", "", 0.0f, 10.0f, 4.0f},
       {"tone", "Tone", "", 0.0f, 10.0f, 5.0f},
       {"crossover", "Crossover", "Hz", 60.0f, 1000.0f, 220.0f, 250.0f},
       {"blend", "Blend", "%", 0.0f, 100.0f, 60.0f},
       {"level", "Level", "dB", -24.0f, 12.0f, 0.0f}}}},
    {FxKind::Limiter, "limiter", "Limiter", 1.0f, 3,
     {{{"gain", "Gain", "dB", 0.0f, 24.0f, 3.0f},
       {"ceiling", "Ceiling", "dB", -24.0f, 0.0f, -12.0f},
       {"release", "Release", "ms", 10.0f, 1000.0f, 100.0f, 120.0f}}}},
    {FxKind::Tremolo, "tremolo", "Tremolo", 1.0f, 4,
     {{{"rate", "Rate", "Hz", 0.1f, 15.0f, 5.0f, 4.0f},
       {"depth", "Depth", "%", 0.0f, 100.0f, 55.0f},
       {"shape", "Shape", "%", 0.0f, 100.0f, 20.0f},
       {"harmonic", "Harmonic", "", 0.0f, 1.0f, 0.0f, 0.0f, true}}}},
    {FxKind::Vibe, "vibe", "Vibe", 1.0f, 4,
     {{{"rate", "Rate", "Hz", 0.1f, 10.0f, 1.2f, 1.6f},
       {"depth", "Depth", "%", 0.0f, 100.0f, 70.0f},
       {"colour", "Colour", "%", 0.0f, 100.0f, 50.0f},
       {"vibrato", "Vibrato", "", 0.0f, 1.0f, 0.0f, 0.0f, true}}}},
    {FxKind::Rotary, "rotary", "Rotary", 1.0f, 4,
     {{{"speed", "Speed", "", 0.0f, 1.0f, 0.0f, 0.0f, true},
       {"drive", "Drive", "", 0.0f, 10.0f, 2.0f},
       {"balance", "Balance", "%", 0.0f, 100.0f, 50.0f},
       {"distance", "Distance", "%", 0.0f, 100.0f, 40.0f}}}},
    {FxKind::Octaver, "octaver", "Octaver", 0.5f, 3,
     {{{"sub1", "Sub 1", "%", 0.0f, 100.0f, 70.0f},
       {"sub2", "Sub 2", "%", 0.0f, 100.0f, 0.0f},
       {"up", "Up", "%", 0.0f, 100.0f, 0.0f}}}},
    {FxKind::TapeEcho, "tapeecho", "Tape Echo", 0.35f, 4,
     {{{"time", "Time", "ms", 40.0f, 1200.0f, 340.0f, 350.0f},
       {"repeats", "Repeats", "%", 0.0f, 110.0f, 40.0f},
       {"wear", "Wear", "%", 0.0f, 100.0f, 35.0f},
       {"tone", "Tone", "Hz", 1000.0f, 10000.0f, 4500.0f, 3500.0f}}}},
    {FxKind::Spring, "spring", "Spring", 0.3f, 3,
     {{{"dwell", "Dwell", "", 0.0f, 10.0f, 4.0f},
       {"decay", "Decay", "s", 0.5f, 6.0f, 2.2f, 2.2f},
       {"tone", "Tone", "", 0.0f, 10.0f, 6.0f}}}},
    {FxKind::Shimmer, "shimmer", "Shimmer", 0.35f, 4,
     {{{"decay", "Decay", "s", 0.5f, 8.0f, 4.0f, 3.0f},
       {"shimmer", "Shimmer", "%", 0.0f, 100.0f, 45.0f},
       {"interval", "Interval", "st", -12.0f, 12.0f, 12.0f, 0.0f, false, 3, {-12.0f, 7.0f, 12.0f}},
       {"damping", "Damping", "Hz", 1000.0f, 16000.0f, 5500.0f, 4500.0f}}}},
}};

using namespace fx;

// ---------------------------------------------------------------- Dynamics

class Compressor final : public FxEngine {
  static constexpr float kKneeDb = 6.0f;

  void clear() noexcept override {
    reduction = {};
    knee.reset();
    ratio.reset();
    makeup.reset();
    gainReduction.store(0.0f, std::memory_order_relaxed);
  }

  void update(const FxValues& v, int numCh, bool independent) noexcept override {
    threshold = knee.towards(v[0]);
    slope = ratio.towards(1.0f - 1.0f / v[1]);
    attack = smoothingForMs(v[2]);
    release = smoothingForMs(v[3]);
    gain = makeup.towards(dbToGain(v[4]));
    linked = numCh > 1 && !independent;
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    for (int i = 0; i < n; ++i) {
      const float g = gain.next(), t = threshold.next(), s = slope.next();
      if (linked) {
        const float r = follow(0, std::max(std::abs(ch[0][i]), std::abs(ch[1][i])), t, s);
        ch[0][i] *= r * g;
        ch[1][i] *= r * g;
      } else {
        for (int c = 0; c < numCh; ++c)
          ch[c][i] *= follow(c, std::abs(ch[c][i]), t, s) * g;
      }
    }
    gainReduction.store(linked || numCh < 2 ? reduction[0] : std::max(reduction[0], reduction[1]),
                        std::memory_order_relaxed);
  }

  float follow(int c, float level, float from, float steepness) noexcept {
    const float over = 20.0f * std::log10(level + 1.0e-6f) - from;
    float wanted = 0.0f;
    if (over >= 0.5f * kKneeDb)
      wanted = steepness * over;
    else if (over > -0.5f * kKneeDb)
      wanted = steepness * juce::square(over + 0.5f * kKneeDb) / (2.0f * kKneeDb);
    float& r = reduction[static_cast<size_t>(c)];
    r += (wanted > r ? attack : release) * (wanted - r);
    return dbToGain(-r);
  }

  std::array<float, 2> reduction{};  // dB
  float attack = 0.0f, release = 0.0f;
  bool linked = false;
  Glide knee, ratio, makeup;
  Ramp threshold, slope, gain;
};

class Boost final : public FxEngine {
  void clear() noexcept override {
    low = {};
    high = {};
    gain.reset();
    tight.reset();
    engaged.reset();
    bright.reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    out = gain.towards(dbToGain(v[0]));
    cut = tight.towards(onePole(v[1]));
    // At the bottom of its travel the low cut is out of the circuit.
    cutAmount = engaged.towards(juce::jlimit(0.0f, 1.0f, (v[1] - 20.0f) / 10.0f));
    shelf = bright.towards(dbToGain(v[2]));
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    const float split = onePole(2500.0f);
    Ramp ramp, cutNow, amountNow, shelfNow;
    for (int c = 0; c < numCh; ++c) {
      ramp = out;
      cutNow = cut;
      amountNow = cutAmount;
      shelfNow = shelf;
      auto& lowFilter = low[static_cast<size_t>(c)];
      auto& highFilter = high[static_cast<size_t>(c)];
      for (int i = 0; i < n; ++i) {
        const float x = ch[c][i] - amountNow.next() * lowFilter.process(ch[c][i], cutNow.next());
        const float body = highFilter.process(x, split);
        ch[c][i] = (body + (x - body) * shelfNow.next()) * ramp.next();
      }
    }
    out = ramp;
    cut = cutNow;
    cutAmount = amountNow;
    shelf = shelfNow;
  }

  std::array<LowPass, 2> low, high;
  Glide gain, tight, engaged, bright;
  Ramp out, cut, cutAmount, shelf;
};

// ---------------------------------------------------------------- Clipping

struct Shaper {
  LowPass filter;
  double last = 0.0;
};

// Soft, slightly asymmetric clipping of the mids and highs with the clean
// signal kept underneath, so low strings stay defined.
class Overdrive final : public Clipper {
  void clear() noexcept override {
    Clipper::clear();
    shapers = {};
  }
  float driveGain(float knob) const noexcept override { return dbToGain(6.0f + 3.6f * knob); }
  float toneHz(float knob) const noexcept override {
    return 1200.0f * std::pow(10.0f, knob * 0.1f);
  }
  void shape(float* x, int n, Ramp& gain, size_t c) noexcept override {
    constexpr double kBias = 0.2;
    const auto integral = [](double v) { return softIntegral(v + kBias); };
    const auto curve = [](double v) { return softCurve(v + kBias); };
    const auto rest = static_cast<float>(curve(0.0));
    const float cut = onePole(600.0f, kShapeRate);
    Shaper& state = shapers[c];
    for (int i = 0; i < n; ++i) {
      const float driven = (x[i] - state.filter.process(x[i], cut)) * gain.next();
      x[i] = 0.7f * x[i] + 0.3f * (antialiased(driven, state.last, curve, integral) - rest);
    }
  }

  std::array<Shaper, 2> shapers;
};

// High gain into a hard knee, nothing clean left.
class Distortion final : public Clipper {
  void clear() noexcept override {
    Clipper::clear();
    shapers = {};
  }
  float driveGain(float knob) const noexcept override { return dbToGain(14.0f + 4.4f * knob); }
  float toneHz(float knob) const noexcept override {
    return 1500.0f * std::pow(8.0f, knob * 0.1f);
  }
  void shape(float* x, int n, Ramp& gain, size_t c) noexcept override {
    const float cut = onePole(140.0f, kShapeRate);
    Shaper& state = shapers[c];
    for (int i = 0; i < n; ++i) {
      const float driven = (x[i] - state.filter.process(x[i], cut)) * gain.next();
      x[i] = 0.3f * antialiased(driven * (2.0f / 3.0f), state.last, kneeCurve, kneeIntegral);
    }
  }

  std::array<Shaper, 2> shapers;
};

// ------------------------------------------------------------------ Filter

class Wah final : public FxEngine {
  struct State {
    float ic1 = 0.0f, ic2 = 0.0f;
  };

  void clear() noexcept override {
    state = {};
    envelope = {};
    position = {};
    resonance.reset();
  }

  void update(const FxValues& v, int numCh, bool independent) noexcept override {
    damping = resonance.towards(1.0f / v[1]);
    std::array<float, 2> level = envelope;
    if (numCh > 1 && !independent)
      level[0] = level[1] = std::max(level[0], level[1]);
    for (size_t s = 0; s < 2; ++s) {
      const float open = juce::jlimit(0.0f, 1.0f, 0.01f * v[0] + 0.05f * v[2] * level[s]);
      // Warped so the ramp across the block runs on the filter's own scale.
      cutoff[s] = position[s].towards(std::tan(kPi * 350.0f * std::pow(6.5f, open) / kRate));
    }
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    const float attack = smoothingForMs(6.0f), release = smoothingForMs(140.0f);
    Ramp next;
    for (int c = 0; c < numCh; ++c) {
      next = damping;
      const auto s = static_cast<size_t>(c);
      State& z = state[s];
      float& e = envelope[s];
      for (int i = 0; i < n; ++i) {
        const float x = std::abs(ch[c][i]);
        e += (x > e ? attack : release) * (x - e);
        const float g = cutoff[s].next(), k = next.next();
        const float a1 = 1.0f / (1.0f + g * (g + k));
        const float a2 = g * a1;
        const float v3 = ch[c][i] - z.ic2;
        const float band = a1 * z.ic1 + a2 * v3;
        const float low = z.ic2 + a2 * z.ic1 + g * a2 * v3;
        z.ic1 = 2.0f * band - z.ic1;
        z.ic2 = 2.0f * low - z.ic2;
        ch[c][i] = 2.0f * k * band;  // +6 dB at the peak, whatever the resonance
      }
    }
    damping = next;
  }

  std::array<State, 2> state;
  std::array<float, 2> envelope{};
  std::array<Glide, 2> position;
  std::array<Ramp, 2> cutoff;
  Glide resonance;
  Ramp damping;
};

// -------------------------------------------------------------- Modulation

class Phaser final : public FxEngine {
  static constexpr int kStages = 6;

  void clear() noexcept override {
    for (auto& s : stages)
      s.fill(0.0f);
    last = {};
    coefficient = {};
    lfo.reset();
    feedback.reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    fb = feedback.towards(0.01f * v[2]);
    lfo.advance(v[0]);
    for (size_t s = 0; s < 2; ++s) {
      const float octaves = 0.018f * v[1] * lfo.sine(0.25f * static_cast<float>(s));
      const float hz = juce::jlimit(60.0f, 12000.0f, v[3] * std::exp2(octaves));
      const float t = std::tan(kPi * hz / kRate);
      a[s] = coefficient[s].towards((t - 1.0f) / (t + 1.0f));
    }
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    Ramp next;
    for (int c = 0; c < numCh; ++c) {
      const auto s = static_cast<size_t>(c);
      next = fb;
      for (int i = 0; i < n; ++i) {
        const float ai = a[s].next();
        float x = ch[c][i] + softLimit(next.next() * last[s]);
        for (float& z : stages[s]) {
          const float y = ai * x + z;
          z = x - ai * y;
          x = y;
        }
        last[s] = x;
        ch[c][i] = x;
      }
    }
    fb = next;
  }

  std::array<std::array<float, kStages>, 2> stages{};
  std::array<float, 2> last{};
  std::array<Glide, 2> coefficient;
  std::array<Ramp, 2> a;
  Lfo lfo;
  Glide feedback;
  Ramp fb;
};

class Chorus final : public FxEngine {
  static constexpr float kCentreMs = 11.0f;
  static constexpr float kDepthMs = 5.0f;

  void clear() noexcept override {
    for (auto& line : lines)
      line.reset();
    delay = {};
    lfo.reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    lfo.advance(v[0]);
    for (size_t s = 0; s < 2; ++s) {
      const float side = 0.0025f * v[2] * static_cast<float>(s);
      for (size_t voice = 0; voice < 2; ++voice) {
        const float ms = kCentreMs + 0.01f * v[1] * kDepthMs *
                                         lfo.sine(voice == 0 ? side : side + 0.37f);
        tap[s][voice] = delay[s][voice].towards(ms * 0.001f * kRate);
      }
    }
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    for (int c = 0; c < numCh; ++c) {
      const auto s = static_cast<size_t>(c);
      for (int i = 0; i < n; ++i) {
        lines[s].push(ch[c][i]);
        ch[c][i] = 0.7f * (lines[s].read(tap[s][0].next()) + lines[s].read(tap[s][1].next()));
      }
    }
  }

  std::array<DelayLine, 2> lines{DelayLine(1024), DelayLine(1024)};
  std::array<std::array<Glide, 2>, 2> delay;
  std::array<std::array<Ramp, 2>, 2> tap;
  Lfo lfo;
};

class Flanger final : public FxEngine {
  void clear() noexcept override {
    for (auto& line : lines)
      line.reset();
    delay = {};
    lfo.reset();
    feedback.reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    fb = feedback.towards(0.01f * v[3]);
    lfo.advance(v[0]);
    for (size_t s = 0; s < 2; ++s) {
      const float sweep = 1.0f + 0.0095f * v[1] * lfo.sine(0.25f * static_cast<float>(s));
      tap[s] = delay[s].towards(std::max(2.0f, v[2] * sweep * 0.001f * kRate));
    }
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    Ramp next;
    for (int c = 0; c < numCh; ++c) {
      const auto s = static_cast<size_t>(c);
      next = fb;
      for (int i = 0; i < n; ++i) {
        // Read before the push, so the loop's delay is one sample longer
        // than the tap: the shortest one it can close.
        const float wet = lines[s].read(tap[s].next());
        lines[s].push(ch[c][i] + softLimit(next.next() * wet));
        ch[c][i] = wet;
      }
    }
    fb = next;
  }

  std::array<DelayLine, 2> lines{DelayLine(1024), DelayLine(1024)};
  std::array<Glide, 2> delay;
  std::array<Ramp, 2> tap;
  Lfo lfo;
  Glide feedback;
  Ramp fb;
};

// ------------------------------------------------------------------- Space

class Delay final : public FxEngine {
public:
  double tailSeconds(const FxValues& v) const noexcept override {
    return echoTailSeconds(v[0], 0.01 * v[1]);
  }

private:
  static constexpr int kFadeSamples = 1440;  // 30 ms

  void clear() noexcept override {
    for (auto& line : lines)
      line.reset();
    low = {};
    high = {};
    tap = next = 0;
    fade = 0;
    feedback.reset();
    tone.reset();
    cross.reset();
  }

  void update(const FxValues& v, int numCh, bool independent) noexcept override {
    fb = feedback.towards(0.01f * v[1]);
    damp = tone.towards(onePole(v[2]));
    // 0 = straight repeats, 1 = repeats alternating sides.
    bounce = cross.towards(numCh > 1 && !independent && v[3] >= 0.5f ? 1.0f : 0.0f);

    // A new time crossfades to its own tap instead of sliding there, so
    // turning the knob neither clicks nor bends the pitch.
    const int wanted = juce::roundToInt(v[0] * 0.001f * kRate);
    if (tap == 0)
      tap = wanted;
    if (fade == 0 && wanted != tap) {
      next = wanted;
      fade = kFadeSamples;
    }
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    const float rumble = onePole(70.0f);
    for (int i = 0; i < n; ++i) {
      const float gain = fb.next(), dull = damp.next();
      const float left = fade > 0 ? static_cast<float>(fade) / kFadeSamples : 1.0f;
      const float mix = left * left * (3.0f - 2.0f * left);  // no corners at either end
      float wet[2]{}, back[2]{};
      for (int c = 0; c < numCh; ++c) {
        const auto s = static_cast<size_t>(c);
        wet[c] = lines[s].at(tap);
        if (fade > 0)
          wet[c] = mix * wet[c] + (1.0f - mix) * lines[s].at(next);
        float x = low[s].process(wet[c], dull);
        x -= high[s].process(x, rumble);
        back[c] = softLimit(gain * x);
      }
      if (numCh > 1) {
        const float b = bounce.next();
        const float mono = 0.5f * (ch[0][i] + ch[1][i]);
        lines[0].push(ch[0][i] + b * (mono - ch[0][i]) + back[0] + b * (back[1] - back[0]));
        lines[1].push((1.0f - b) * ch[1][i] + back[1] + b * (back[0] - back[1]));
      } else {
        lines[0].push(ch[0][i] + back[0]);
      }
      for (int c = 0; c < numCh; ++c)
        ch[c][i] = wet[c];
      if (fade > 0 && --fade == 0)
        tap = next;
    }
  }

  std::array<DelayLine, 2> lines{DelayLine(2 * static_cast<int>(kRate)),
                                 DelayLine(2 * static_cast<int>(kRate))};
  std::array<LowPass, 2> low, high;
  int tap = 0, next = 0, fade = 0;
  Glide feedback, tone, cross;
  Ramp fb, damp, bounce;
};

class Reverb final : public FxEngine {
public:
  double tailSeconds(const FxValues& v) const noexcept override {
    return static_cast<double>(v[0]) + 0.001 * v[3];
  }

private:
  void clear() noexcept override {
    for (auto& tank : tanks)
      tank.reset();
    for (auto& line : pre)
      line.reset();
    cut = {};
    distance.reset();
    preDelay.reset();
    bottom.reset();
    apart = false;
  }

  void update(const FxValues& v, int numCh, bool independent) noexcept override {
    // One tank mixes its two sides, so separate takes need one each.
    const bool wanted = numCh > 1 && independent;
    if (wanted && !apart)
      tanks[1].reset();
    apart = wanted;
    for (size_t t = 0; t < (apart ? 2 : 1); ++t)
      tanks[t].update(v[0], 0.01f * v[1], v[2]);
    predelay = preDelay.to(distance.towards(2.0f + v[3] * 0.001f * kRate));
    lowCut = bottom.towards(onePole(v[4]));
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    const auto untouched = [](auto&) {};
    for (int i = 0; i < n; ++i) {
      const float d = predelay.next(), low = lowCut.next();
      float in[2]{};
      for (int c = 0; c < numCh; ++c) {
        const auto s = static_cast<size_t>(c);
        pre[s].push(ch[c][i] - cut[s].process(ch[c][i], low));
        in[c] = pre[s].read(d);
      }
      if (numCh > 1 && !apart) {
        float wet[2];
        tanks[0].tick(in[0], in[1], wet, untouched);
        ch[0][i] = wet[0];
        ch[1][i] = wet[1];
      } else {
        for (int c = 0; c < numCh; ++c)
          ch[c][i] = tanks[static_cast<size_t>(c)].tickMono(in[c], untouched);
      }
    }
  }

  std::array<Tank, 2> tanks;
  bool apart = false;
  std::array<DelayLine, 2> pre{DelayLine(static_cast<int>(0.16f * kRate)),
                               DelayLine(static_cast<int>(0.16f * kRate))};
  std::array<LowPass, 2> cut;
  Slide distance;
  Line preDelay;
  Glide bottom;
  Ramp predelay, lowCut;
};

}  // namespace

int FxSpec::indexOf(const juce::String& paramId) const noexcept {
  for (int i = 0; i < numParams; ++i)
    if (paramId == params[static_cast<size_t>(i)].id)
      return i;
  return -1;
}

FxValues FxSpec::defaults() const noexcept {
  FxValues values{};
  for (size_t i = 0; i < static_cast<size_t>(numParams); ++i)
    values[i] = params[i].def;
  return values;
}

float FxSpec::sanitize(int index, float value) const noexcept {
  const auto& p = params[static_cast<size_t>(index)];
  if (!std::isfinite(value))
    return p.def;
  value = juce::jlimit(p.min, p.max, value);
  if (p.numChoices == 0)
    return value;
  return *std::min_element(p.choices.begin(), p.choices.begin() + p.numChoices, [&](float a, float b) {
    return std::abs(a - value) < std::abs(b - value);
  });
}

const FxSpec& fxSpec(FxKind kind) noexcept { return kSpecs[static_cast<size_t>(kind)]; }

std::optional<FxKind> fxKindFromId(const juce::String& id) noexcept {
  for (const auto& spec : kSpecs)
    if (id == spec.id)
      return spec.kind;
  return std::nullopt;
}

std::unique_ptr<FxEngine> FxEngine::create(FxKind kind) {
  switch (kind) {
    case FxKind::Compressor: return std::make_unique<Compressor>();
    case FxKind::Boost: return std::make_unique<Boost>();
    case FxKind::Overdrive: return std::make_unique<Overdrive>();
    case FxKind::Distortion: return std::make_unique<Distortion>();
    case FxKind::Wah: return std::make_unique<Wah>();
    case FxKind::Phaser: return std::make_unique<Phaser>();
    case FxKind::Chorus: return std::make_unique<Chorus>();
    case FxKind::Flanger: return std::make_unique<Flanger>();
    case FxKind::Delay: return std::make_unique<Delay>();
    case FxKind::Reverb: return std::make_unique<Reverb>();
    case FxKind::Fuzz: return fx::makeFuzz();
    case FxKind::BassDrive: return fx::makeBassDrive();
    case FxKind::Limiter: return fx::makeLimiter();
    case FxKind::Tremolo: return fx::makeTremolo();
    case FxKind::Vibe: return fx::makeVibe();
    case FxKind::Rotary: return fx::makeRotary();
    case FxKind::Octaver: return fx::makeOctaver();
    case FxKind::TapeEcho: return fx::makeTapeEcho();
    case FxKind::Spring: return fx::makeSpring();
    case FxKind::Shimmer: return fx::makeShimmer();
  }
  return nullptr;
}

void FxEngine::reset() noexcept {
  untilUpdate = 0;
  clear();
}

void FxEngine::process(float* const* channels, int numChannels, int numSamples,
                       const FxValues& values, bool independent) noexcept {
  // Decaying filters and feedback loops end in subnormal numbers, many times
  // slower to compute. Set here because not every caller is the audio thread.
  const juce::ScopedNoDenormals noDenormals;
  numChannels = std::min(numChannels, 2);
  if (numChannels != layoutChannels || independent != layoutIndependent) {
    layoutChannels = numChannels;
    layoutIndependent = independent;
    untilUpdate = 0;
  }
  const auto isFinite = [numChannels](float* const* chunk, int n) {
    float sum = 0.0f;
    for (int c = 0; c < numChannels; ++c)
      for (int i = 0; i < n; ++i)
        sum += chunk[c][i];
    return std::isfinite(sum);
  };
  const auto silence = [numChannels](float* const* chunk, int n) {
    for (int c = 0; c < numChannels; ++c)
      std::fill_n(chunk[c], n, 0.0f);
  };

  for (int start = 0, n = 0; start < numSamples; start += n) {
    if (untilUpdate == 0) {
      update(values, numChannels, independent);
      untilUpdate = kControlBlock;
    }
    n = std::min(untilUpdate, numSamples - start);
    float* chunk[2]{};
    for (int c = 0; c < numChannels; ++c)
      chunk[c] = channels[c] + start;

    // A bad sample from upstream would circulate in a feedback loop forever,
    // or sit in a detector's memory without ever reaching the output.
    if (!isFinite(chunk, n))
      silence(chunk, n);
    render(chunk, numChannels, n);
    untilUpdate -= n;
    // Finite but absurd input can still overflow inside: start clean.
    if (!isFinite(chunk, n)) {
      silence(chunk, n);
      reset();
    }
  }
}
