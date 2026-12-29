#include "FxEngine.h"

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include "ChainDomain.h"

namespace {

constexpr float kRate = static_cast<float>(kChainBaseSampleRate);
constexpr float kPi = juce::MathConstants<float>::pi;
constexpr float kTwoPi = juce::MathConstants<float>::twoPi;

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
}};

float onePole(float hz, float rate = kRate) noexcept {
  return 1.0f - std::exp(-kTwoPi * hz / rate);
}
float smoothingForMs(float ms) noexcept { return 1.0f - std::exp(-1000.0f / (ms * kRate)); }
float dbToGain(float db) noexcept { return std::pow(10.0f, db * 0.05f); }

// Bounded, unity slope at zero: keeps every feedback loop below from running
// away whatever its gain.
float softLimit(float x) noexcept { return x / std::sqrt(1.0f + x * x); }

// A value ramping linearly across one control block.
struct Ramp {
  float value;
  float step;
  float next() noexcept {
    const float v = value;
    value += step;
    return v;
  }
};

// Glides towards its target (15 ms) from one control block to the next. The
// first value after a reset lands at once.
class Glide {
public:
  Ramp towards(float target, int numSamples) noexcept {
    if (!primed) {
      current = target;
      primed = true;
    }
    const float start = current;
    current += (target - current) *
               (1.0f - std::exp(-static_cast<float>(numSamples) / (0.015f * kRate)));
    return {start, (current - start) / static_cast<float>(numSamples)};
  }
  float block(float target, int numSamples) noexcept {
    towards(target, numSamples);
    return current;
  }
  void reset() noexcept { primed = false; }

private:
  float current = 0.0f;
  bool primed = false;
};

struct LowPass {
  float z = 0.0f;
  float process(float x, float coefficient) noexcept { return z += coefficient * (x - z); }
};

// Circular buffer. `filled` makes a reset constant time: anything not written
// since reads as silence, so a long buffer never has to be cleared.
class DelayLine {
public:
  explicit DelayLine(int minSamples)
      : data(static_cast<size_t>(juce::nextPowerOfTwo(minSamples + 4)), 0.0f),
        mask(static_cast<int>(data.size()) - 1) {}

  void reset() noexcept { filled = 0; }
  void push(float x) noexcept {
    data[static_cast<size_t>(write)] = x;
    write = (write + 1) & mask;
    filled = std::min(filled + 1, mask + 1);
  }
  // The sample pushed `delay` pushes ago (1 = the latest).
  float at(int delay) const noexcept {
    return delay <= filled ? data[static_cast<size_t>((write - delay) & mask)] : 0.0f;
  }
  // Fractional delay (>= 2), four-point Hermite.
  float read(float delay) const noexcept {
    const int whole = static_cast<int>(delay);
    const float t = delay - static_cast<float>(whole);
    const float a = at(whole - 1), b = at(whole), c = at(whole + 1), d = at(whole + 2);
    const float c1 = 0.5f * (c - a);
    const float c2 = a - 2.5f * b + 2.0f * c - 0.5f * d;
    const float c3 = 0.5f * (d - a) + 1.5f * (b - c);
    return ((c3 * t + c2) * t + c1) * t + b;
  }

private:
  std::vector<float> data;
  int mask;
  int write = 0;
  int filled = 0;
};

class Lfo {
public:
  void advance(float hz, int numSamples) noexcept {
    phase += hz * static_cast<float>(numSamples) / kRate;
    phase -= std::floor(phase);
  }
  float sine(float offset) const noexcept { return std::sin(kTwoPi * (phase + offset)); }
  void reset() noexcept { phase = 0.0f; }

private:
  float phase = 0.0f;
};

// ---------------------------------------------------------------- Dynamics

class Compressor final : public FxEngine {
public:
  void reset() noexcept override {
    reduction = {};
    makeup.reset();
    gainReduction.store(0.0f, std::memory_order_relaxed);
  }

private:
  static constexpr float kKneeDb = 6.0f;

  void render(float* const* ch, int numCh, int n, const FxValues& v,
              bool independent) noexcept override {
    const float slope = 1.0f - 1.0f / v[1];
    const float attack = smoothingForMs(v[2]);
    const float release = smoothingForMs(v[3]);
    Ramp gain = makeup.towards(dbToGain(v[4]), n);
    const bool linked = numCh > 1 && !independent;
    for (int i = 0; i < n; ++i) {
      const float g = gain.next();
      if (linked) {
        const float r =
            follow(0, std::max(std::abs(ch[0][i]), std::abs(ch[1][i])), v[0], slope, attack, release);
        ch[0][i] *= r * g;
        ch[1][i] *= r * g;
      } else {
        for (int c = 0; c < numCh; ++c)
          ch[c][i] *= follow(c, std::abs(ch[c][i]), v[0], slope, attack, release) * g;
      }
    }
    gainReduction.store(linked || numCh < 2 ? reduction[0] : std::max(reduction[0], reduction[1]),
                        std::memory_order_relaxed);
  }

  float follow(int c, float level, float threshold, float slope, float attack,
               float release) noexcept {
    const float over = 20.0f * std::log10(level + 1.0e-6f) - threshold;
    float wanted = 0.0f;
    if (over >= 0.5f * kKneeDb)
      wanted = slope * over;
    else if (over > -0.5f * kKneeDb)
      wanted = slope * juce::square(over + 0.5f * kKneeDb) / (2.0f * kKneeDb);
    float& r = reduction[static_cast<size_t>(c)];
    r += (wanted > r ? attack : release) * (wanted - r);
    return dbToGain(-r);
  }

  std::array<float, 2> reduction{};  // dB
  Glide makeup;
};

class Boost final : public FxEngine {
public:
  void reset() noexcept override {
    low = {};
    high = {};
    gain.reset();
    tight.reset();
    bright.reset();
  }

private:
  void render(float* const* ch, int numCh, int n, const FxValues& v, bool) noexcept override {
    const Ramp g = gain.towards(dbToGain(v[0]), n);
    // At the bottom of its travel the low cut is out of the circuit.
    const float cut = onePole(tight.block(v[1], n));
    const float cutAmount = juce::jlimit(0.0f, 1.0f, (v[1] - 20.0f) / 10.0f);
    const float split = onePole(2500.0f);
    const float shelf = dbToGain(bright.block(v[2], n));
    for (int c = 0; c < numCh; ++c) {
      Ramp ramp = g;
      auto& lowFilter = low[static_cast<size_t>(c)];
      auto& highFilter = high[static_cast<size_t>(c)];
      for (int i = 0; i < n; ++i) {
        const float x = ch[c][i] - cutAmount * lowFilter.process(ch[c][i], cut);
        const float body = highFilter.process(x, split);
        ch[c][i] = (body + (x - body) * shelf) * ramp.next();
      }
    }
  }

  std::array<LowPass, 2> low, high;
  Glide gain, tight, bright;
};

// ---------------------------------------------------------------- Clipping

// First-order antiderivative anti-aliasing: the mean of a curve between two
// consecutive samples instead of its value at one. A hard-driven clipper
// makes harmonics far past any affordable oversampling rate; this nulls the
// ones around multiples of that rate, which are the ones that would fold back
// into the audible band. `f` is the curve, `F` its integral.
template <typename Curve, typename Integral>
float antialiased(double x, double& last, Curve f, Integral F) noexcept {
  const double dx = x - last;
  const double y = std::abs(dx) > 1.0e-4 ? (F(x) - F(last)) / dx : f(0.5 * (x + last));
  last = x;
  return static_cast<float>(y);
}

// Both clipping pedals: the shaping runs at 4x in `shape`, the tone control
// and level at the base rate after it.
class Clipper : public FxEngine {
public:
  Clipper() { oversampler.initProcessing(kControlBlock); }

  void reset() noexcept override {
    oversampler.reset();
    shapers = {};
    toneA = {};
    toneB = {};
    dc = {};
    drive.reset();
    tone.reset();
    level.reset();
  }

protected:
  static constexpr int kOversampling = 4;
  static constexpr float kShapeRate = kRate * kOversampling;

  struct Shaper {
    LowPass filter;
    double last = 0.0;
  };

  virtual float driveGain(float knob) const noexcept = 0;
  virtual float toneHz(float knob) const noexcept = 0;
  virtual void shape(float* x, int n, Ramp gain, Shaper& state) const noexcept = 0;

private:
  // shortcut: the oversampler delays the wet path by a few samples, so Mix
  // below 100% combs the top octave slightly; delay the dry path if it matters.
  void render(float* const* ch, int numCh, int n, const FxValues& v, bool) noexcept override {
    juce::dsp::AudioBlock<float> block(scratch, 2, static_cast<size_t>(n));
    for (int c = 0; c < 2; ++c) {
      if (c < numCh)
        std::copy_n(ch[c], n, scratch[c]);
      else
        std::fill_n(scratch[c], n, 0.0f);
    }
    auto up = oversampler.processSamplesUp(block);
    Ramp gain = drive.towards(driveGain(v[0]), n);
    gain.step /= static_cast<float>(kOversampling);
    for (int c = 0; c < numCh; ++c)
      shape(up.getChannelPointer(static_cast<size_t>(c)), n * kOversampling, gain,
            shapers[static_cast<size_t>(c)]);
    oversampler.processSamplesDown(block);

    const float cutoff = onePole(tone.block(toneHz(v[1]), n));
    const float dcCut = onePole(12.0f);
    const Ramp out = level.towards(dbToGain(v[2]), n);
    for (int c = 0; c < numCh; ++c) {
      const auto k = static_cast<size_t>(c);
      Ramp ramp = out;
      for (int i = 0; i < n; ++i) {
        float x = scratch[c][i];
        x -= dc[k].process(x, dcCut);
        ch[c][i] = toneB[k].process(toneA[k].process(x, cutoff), cutoff) * ramp.next();
      }
    }
  }

  juce::dsp::Oversampling<float> oversampler{
      2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true};
  float left[kControlBlock]{}, right[kControlBlock]{};
  float* scratch[2]{left, right};
  std::array<Shaper, 2> shapers;
  std::array<LowPass, 2> toneA, toneB, dc;
  Glide drive, tone, level;
};

// Soft, slightly asymmetric clipping of the mids and highs with the clean
// signal kept underneath, so low strings stay defined.
class Overdrive final : public Clipper {
  float driveGain(float knob) const noexcept override { return dbToGain(6.0f + 3.6f * knob); }
  float toneHz(float knob) const noexcept override {
    return 1200.0f * std::pow(10.0f, knob * 0.1f);
  }
  void shape(float* x, int n, Ramp gain, Shaper& state) const noexcept override {
    constexpr double kBias = 0.2;
    const auto integral = [](double v) { return std::sqrt(1.0 + (v + kBias) * (v + kBias)); };
    const auto curve = [&](double v) { return (v + kBias) / integral(v); };
    const auto rest = static_cast<float>(curve(0.0));
    const float cut = onePole(600.0f, kShapeRate);
    for (int i = 0; i < n; ++i) {
      const float driven = (x[i] - state.filter.process(x[i], cut)) * gain.next();
      x[i] = 0.7f * x[i] + 0.3f * (antialiased(driven, state.last, curve, integral) - rest);
    }
  }
};

// High gain into a hard knee, nothing clean left.
class Distortion final : public Clipper {
  float driveGain(float knob) const noexcept override { return dbToGain(14.0f + 4.4f * knob); }
  float toneHz(float knob) const noexcept override {
    return 1500.0f * std::pow(8.0f, knob * 0.1f);
  }
  void shape(float* x, int n, Ramp gain, Shaper& state) const noexcept override {
    const auto curve = [](double v) {
      const double u = juce::jlimit(-1.0, 1.0, v);
      return 1.5 * u - 0.5 * u * u * u;
    };
    const auto integral = [](double v) {
      const double u = std::abs(v);
      return u < 1.0 ? u * u * (0.75 - 0.125 * u * u) : u - 0.375;
    };
    const float cut = onePole(140.0f, kShapeRate);
    for (int i = 0; i < n; ++i) {
      const float driven = (x[i] - state.filter.process(x[i], cut)) * gain.next();
      x[i] = 0.3f * antialiased(driven * (2.0f / 3.0f), state.last, curve, integral);
    }
  }
};

// ------------------------------------------------------------------ Filter

class Wah final : public FxEngine {
public:
  void reset() noexcept override {
    state = {};
    envelope = {};
    position = {};
    resonance.reset();
  }

private:
  struct State {
    float ic1 = 0.0f, ic2 = 0.0f;
  };

  void render(float* const* ch, int numCh, int n, const FxValues& v,
              bool independent) noexcept override {
    const float k = 1.0f / resonance.block(v[1], n);
    const float attack = smoothingForMs(6.0f), release = smoothingForMs(140.0f);
    const bool linked = numCh > 1 && !independent;

    std::array<float, 2> level = envelope;
    for (int c = 0; c < numCh; ++c)
      for (int i = 0; i < n; ++i) {
        const float x = std::abs(ch[c][i]);
        float& e = level[static_cast<size_t>(c)];
        e += (x > e ? attack : release) * (x - e);
      }
    envelope = level;
    if (linked)
      level[0] = level[1] = std::max(level[0], level[1]);

    for (int c = 0; c < numCh; ++c) {
      const auto s = static_cast<size_t>(c);
      const float open = juce::jlimit(0.0f, 1.0f, 0.01f * v[0] + 0.05f * v[2] * level[s]);
      // Warped so the ramp across the block runs on the filter's own scale.
      Ramp g = position[s].towards(std::tan(kPi * 350.0f * std::pow(6.5f, open) / kRate), n);
      State& z = state[s];
      for (int i = 0; i < n; ++i) {
        const float gi = g.next();
        const float a1 = 1.0f / (1.0f + gi * (gi + k));
        const float a2 = gi * a1;
        const float v3 = ch[c][i] - z.ic2;
        const float band = a1 * z.ic1 + a2 * v3;
        const float low = z.ic2 + a2 * z.ic1 + gi * a2 * v3;
        z.ic1 = 2.0f * band - z.ic1;
        z.ic2 = 2.0f * low - z.ic2;
        ch[c][i] = 2.0f * k * band;  // +6 dB at the peak, whatever the resonance
      }
    }
  }

  std::array<State, 2> state;
  std::array<float, 2> envelope{};
  std::array<Glide, 2> position;
  Glide resonance;
};

// -------------------------------------------------------------- Modulation

class Phaser final : public FxEngine {
public:
  void reset() noexcept override {
    for (auto& s : stages)
      s.fill(0.0f);
    last = {};
    coefficient = {};
    lfo.reset();
    feedback.reset();
  }

private:
  static constexpr int kStages = 6;

  void render(float* const* ch, int numCh, int n, const FxValues& v, bool) noexcept override {
    const float fb = feedback.block(0.01f * v[2], n);
    lfo.advance(v[0], n);
    for (int c = 0; c < numCh; ++c) {
      const auto s = static_cast<size_t>(c);
      const float octaves = 0.018f * v[1] * lfo.sine(0.25f * static_cast<float>(c));
      const float hz = juce::jlimit(60.0f, 12000.0f, v[3] * std::exp2(octaves));
      const float t = std::tan(kPi * hz / kRate);
      Ramp a = coefficient[s].towards((t - 1.0f) / (t + 1.0f), n);
      for (int i = 0; i < n; ++i) {
        const float ai = a.next();
        float x = ch[c][i] + softLimit(fb * last[s]);
        for (float& z : stages[s]) {
          const float y = ai * x + z;
          z = x - ai * y;
          x = y;
        }
        last[s] = x;
        ch[c][i] = x;
      }
    }
  }

  std::array<std::array<float, kStages>, 2> stages{};
  std::array<float, 2> last{};
  std::array<Glide, 2> coefficient;
  Lfo lfo;
  Glide feedback;
};

class Chorus final : public FxEngine {
public:
  void reset() noexcept override {
    for (auto& line : lines)
      line.reset();
    for (auto& pair : delay)
      for (auto& d : pair)
        d.reset();
    lfo.reset();
  }

private:
  static constexpr float kCentreMs = 11.0f;
  static constexpr float kDepthMs = 5.0f;

  void render(float* const* ch, int numCh, int n, const FxValues& v, bool) noexcept override {
    lfo.advance(v[0], n);
    for (int c = 0; c < numCh; ++c) {
      const auto s = static_cast<size_t>(c);
      const float side = 0.0025f * v[2] * static_cast<float>(c);
      Ramp a = voice(s, 0, side, v[1], n);
      Ramp b = voice(s, 1, side + 0.37f, v[1], n);
      for (int i = 0; i < n; ++i) {
        lines[s].push(ch[c][i]);
        ch[c][i] = 0.7f * (lines[s].read(a.next()) + lines[s].read(b.next()));
      }
    }
  }

  Ramp voice(size_t channel, size_t index, float phase, float depth, int n) noexcept {
    const float ms = kCentreMs + 0.01f * depth * kDepthMs * lfo.sine(phase);
    return delay[channel][index].towards(ms * 0.001f * kRate, n);
  }

  std::array<DelayLine, 2> lines{DelayLine(1024), DelayLine(1024)};
  std::array<std::array<Glide, 2>, 2> delay;
  Lfo lfo;
};

class Flanger final : public FxEngine {
public:
  void reset() noexcept override {
    for (auto& line : lines)
      line.reset();
    delay = {};
    lfo.reset();
    feedback.reset();
  }

private:
  void render(float* const* ch, int numCh, int n, const FxValues& v, bool) noexcept override {
    const float fb = feedback.block(0.01f * v[3], n);
    lfo.advance(v[0], n);
    for (int c = 0; c < numCh; ++c) {
      const auto s = static_cast<size_t>(c);
      const float sweep = 1.0f + 0.0095f * v[1] * lfo.sine(0.25f * static_cast<float>(c));
      Ramp d = delay[s].towards(std::max(2.0f, v[2] * sweep * 0.001f * kRate), n);
      for (int i = 0; i < n; ++i) {
        // Read before the push, so the loop's delay is one sample longer
        // than the tap: the shortest one it can close.
        const float wet = lines[s].read(d.next());
        lines[s].push(ch[c][i] + softLimit(fb * wet));
        ch[c][i] = wet;
      }
    }
  }

  std::array<DelayLine, 2> lines{DelayLine(1024), DelayLine(1024)};
  std::array<Glide, 2> delay;
  Lfo lfo;
  Glide feedback;
};

// ------------------------------------------------------------------- Space

class Delay final : public FxEngine {
public:
  void reset() noexcept override {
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

  double tailSeconds(const FxValues& v) const noexcept override {
    const double gain = 0.01 * v[1];
    const double repeats = gain < 0.01 ? 1.0 : 1.0 + std::log(0.001) / std::log(gain);
    return std::min(60.0, 0.001 * v[0] * repeats);
  }

private:
  static constexpr int kFadeSamples = 1440;  // 30 ms

  void render(float* const* ch, int numCh, int n, const FxValues& v,
              bool independent) noexcept override {
    const float fb = feedback.block(0.01f * v[1], n);
    const float damp = onePole(tone.block(v[2], n));
    const float rumble = onePole(70.0f);
    // 0 = straight repeats, 1 = repeats alternating sides.
    Ramp bounce = cross.towards(numCh > 1 && !independent && v[3] >= 0.5f ? 1.0f : 0.0f, n);

    // A new time crossfades to its own tap instead of sliding there, so
    // turning the knob neither clicks nor bends the pitch.
    const int wanted = juce::roundToInt(v[0] * 0.001f * kRate);
    if (tap == 0)
      tap = wanted;
    if (fade == 0 && wanted != tap) {
      next = wanted;
      fade = kFadeSamples;
    }

    for (int i = 0; i < n; ++i) {
      const float mix = fade > 0 ? static_cast<float>(fade) / kFadeSamples : 1.0f;
      float wet[2]{}, back[2]{};
      for (int c = 0; c < numCh; ++c) {
        const auto s = static_cast<size_t>(c);
        wet[c] = lines[s].at(tap);
        if (fade > 0)
          wet[c] = mix * wet[c] + (1.0f - mix) * lines[s].at(next);
        float x = low[s].process(wet[c], damp);
        x -= high[s].process(x, rumble);
        back[c] = softLimit(fb * x);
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
};

// Eight-line feedback delay network with a Householder matrix, fed through
// four diffusers per side.
class Reverb final : public FxEngine {
public:
  Reverb() {
    for (int i = 0; i < kLines; ++i)
      tank.emplace_back(static_cast<int>(kLengths[static_cast<size_t>(i)] * kMaxSize) + 32);
    for (int i = 0; i < 2 * kDiffusers; ++i)
      diffusers.emplace_back(kDiffusion[static_cast<size_t>(i)]);
  }

  void reset() noexcept override {
    for (auto& line : tank)
      line.reset();
    for (auto& line : diffusers)
      line.reset();
    for (auto& line : pre)
      line.reset();
    damp = {};
    cut = {};
    length = {};
    preDelay.reset();
    lfo.reset();
  }

  double tailSeconds(const FxValues& v) const noexcept override {
    return static_cast<double>(v[0]) + 0.001 * v[3];
  }

private:
  static constexpr int kLines = 8;
  static constexpr int kDiffusers = 4;
  static constexpr float kMinSize = 0.45f;
  static constexpr float kMaxSize = 1.5f;
  // Mutually prime, 29 to 78 ms at 48 kHz.
  static constexpr std::array<float, kLines> kLengths{1409, 1693, 1949, 2281, 2593, 2939, 3301, 3761};
  static constexpr std::array<int, 2 * kDiffusers> kDiffusion{229, 173, 613, 449, 241, 181, 641, 431};

  void render(float* const* ch, int numCh, int n, const FxValues& v, bool) noexcept override {
    const float size = kMinSize + (kMaxSize - kMinSize) * 0.01f * v[1];
    const float damping = onePole(v[2]);
    const float lowCut = onePole(v[4]);
    Ramp predelay = preDelay.towards(2.0f + v[3] * 0.001f * kRate, n);
    lfo.advance(0.6f, n);

    std::array<Ramp, kLines> read;
    std::array<float, kLines> gain;
    float energy = 0.0f;
    for (size_t l = 0; l < kLines; ++l) {
      const float samples = kLengths[l] * size;
      gain[l] = std::pow(10.0f, -3.0f * samples / (kRate * v[0]));
      energy += gain[l] * gain[l];
      const float drift = 5.0f * lfo.sine(static_cast<float>(l) / kLines);
      read[l] = length[l].towards(samples + drift, n);
    }
    // Longer decays pile up more energy: scale the input so turning Decay
    // changes the length of the tail, not its loudness.
    const float input = std::sqrt(1.0f - energy / kLines);

    for (int i = 0; i < n; ++i) {
      const float d = predelay.next();
      float in[2]{};
      for (int c = 0; c < numCh; ++c) {
        const auto s = static_cast<size_t>(c);
        pre[s].push(ch[c][i] - cut[s].process(ch[c][i], lowCut));
        in[c] = pre[s].read(d);
      }
      if (numCh < 2)
        in[1] = in[0];
      for (int side = 0; side < 2; ++side)
        for (int k = 0; k < kDiffusers; ++k)
          in[side] = diffuse(side * kDiffusers + k, in[side]);

      std::array<float, kLines> out;
      float sum = 0.0f;
      for (size_t l = 0; l < kLines; ++l) {
        out[l] = damp[l].process(tank[l].read(read[l].next()), damping) * gain[l];
        sum += out[l];
      }
      const float spread = sum * (2.0f / kLines);
      float wet[2]{};
      for (size_t l = 0; l < kLines; ++l) {
        const size_t side = l & 1;
        tank[l].push(input * in[side] + out[l] - spread);
        wet[side] += (l & 2) != 0 ? -out[l] : out[l];
      }
      if (numCh > 1) {
        ch[0][i] = wet[0];
        ch[1][i] = wet[1];
      } else {
        ch[0][i] = 0.7071f * (wet[0] + wet[1]);
      }
    }
  }

  float diffuse(int index, float x) noexcept {
    constexpr float kGain = 0.62f;
    const auto s = static_cast<size_t>(index);
    const float delayed = diffusers[s].at(kDiffusion[s]);
    const float y = x - kGain * delayed;
    diffusers[s].push(y);
    return delayed + kGain * y;
  }

  std::vector<DelayLine> tank, diffusers;
  std::array<DelayLine, 2> pre{DelayLine(static_cast<int>(0.16f * kRate)),
                               DelayLine(static_cast<int>(0.16f * kRate))};
  std::array<LowPass, kLines> damp;
  std::array<LowPass, 2> cut;
  std::array<Glide, kLines> length;
  Glide preDelay;
  Lfo lfo;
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
  return std::isfinite(value) ? juce::jlimit(p.min, p.max, value) : p.def;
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
  }
  return nullptr;
}

void FxEngine::process(float* const* channels, int numChannels, int numSamples,
                       const FxValues& values, bool independent) noexcept {
  numChannels = std::min(numChannels, 2);
  for (int start = 0; start < numSamples; start += kControlBlock) {
    const int n = std::min(kControlBlock, numSamples - start);
    float* chunk[2]{};
    for (int c = 0; c < numChannels; ++c)
      chunk[c] = channels[c] + start;
    render(chunk, numChannels, n, values, independent);

    // A bad sample from upstream would circulate in a feedback loop forever:
    // drop the chunk and start clean.
    float sum = 0.0f;
    for (int c = 0; c < numChannels; ++c)
      for (int i = 0; i < n; ++i)
        sum += chunk[c][i];
    if (!std::isfinite(sum)) {
      for (int c = 0; c < numChannels; ++c)
        std::fill_n(chunk[c], n, 0.0f);
      reset();
    }
  }
}
