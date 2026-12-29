// Building blocks shared by the effect pedals (see FxEngine.h). Header-only
// and inline: every one of these runs once or more per sample.
#pragma once

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include "ChainDomain.h"
#include "FxEngine.h"

namespace fx {

constexpr float kRate = static_cast<float>(kChainBaseSampleRate);
constexpr float kPi = juce::MathConstants<float>::pi;
constexpr float kTwoPi = juce::MathConstants<float>::twoPi;

inline float onePole(float hz, float rate = kRate) noexcept {
  return 1.0f - std::exp(-kTwoPi * hz / rate);
}
inline float smoothingForMs(float ms) noexcept {
  return 1.0f - std::exp(-1000.0f / (ms * kRate));
}
inline float dbToGain(float db) noexcept { return std::pow(10.0f, db * 0.05f); }

// Bounded, unity slope at zero: keeps every feedback loop from running away
// whatever its gain.
inline float softLimit(float x) noexcept { return x / std::sqrt(1.0f + x * x); }

// A value ramping linearly across one control block.
struct Ramp {
  float value = 0.0f;
  float step = 0.0f;
  float next() noexcept {
    const float v = value;
    value += step;
    return v;
  }
};

inline const float kGlideRate =
    1.0f - std::exp(-static_cast<float>(FxEngine::kControlBlock) / (0.015f * kRate));

// Glides towards its target (15 ms) from one control block to the next. The
// first value after a reset lands at once.
class Glide {
public:
  Ramp towards(float target) noexcept {
    if (!primed) {
      current = target;
      primed = true;
    }
    const float start = current;
    current += (target - current) * kGlideRate;
    return {start, (current - start) / static_cast<float>(FxEngine::kControlBlock)};
  }
  float block(float target) noexcept {
    towards(target);
    return current;
  }
  void reset() noexcept { primed = false; }

private:
  float current = 0.0f;
  bool primed = false;
};

// Reaches its target by the end of the control block: for values that already
// move smoothly, like an LFO's, which a Glide would lag and flatten.
class Line {
public:
  Ramp to(float target) noexcept {
    const float start = primed ? current : target;
    primed = true;
    current = target;
    return {start, (target - start) / static_cast<float>(FxEngine::kControlBlock)};
  }
  void reset() noexcept { primed = false; }

private:
  float current = 0.0f;
  bool primed = false;
};

// A reading position on its way to a new delay, at half a sample per sample at
// most: what is heard bends in pitch, where a jump would tear it apart.
class Slide {
public:
  // `scale` is how many samples one unit of the target stands for.
  float towards(float target, float scale = 1.0f) noexcept {
    const float fastest = 0.5f * FxEngine::kControlBlock / scale;
    if (primed)
      current += juce::jlimit(-fastest, fastest,
                              (target - current) * FxEngine::kControlBlock / (0.12f * kRate));
    else
      current = target;
    primed = true;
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

// Second-order Butterworth pair from one state-variable filter. Two in series
// make a 24 dB/octave crossover whose halves add up to a flat response.
struct Split {
  float ic1 = 0.0f, ic2 = 0.0f;

  struct Coefficients {
    float a1, a2, a3;
  };
  static Coefficients at(float hz, float rate = kRate) noexcept {
    return warped(std::tan(kPi * hz / rate));
  }
  static Coefficients warped(float g) noexcept {
    const float a1 = 1.0f / (1.0f + g * (g + kDamping));
    return {a1, g * a1, g * g * a1};
  }
  struct Bands {
    float low, high;
  };
  Bands process(float x, const Coefficients& k) noexcept {
    const float v3 = x - ic2;
    const float band = k.a1 * ic1 + k.a2 * v3;
    const float low = ic2 + k.a2 * ic1 + k.a3 * v3;
    ic1 = 2.0f * band - ic1;
    ic2 = 2.0f * low - ic2;
    return {low, x - kDamping * band - low};
  }

private:
  static constexpr float kDamping = 1.41421356f;
};

// 24 dB/octave crossover: low + high is all-pass, so an untouched signal keeps
// its level at every frequency.
struct Crossover {
  Split first, low, high;
  Split::Bands process(float x, const Split::Coefficients& k) noexcept {
    const Split::Bands bands = first.process(x, k);
    return {low.process(bands.low, k).low, high.process(bands.high, k).high};
  }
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
  // One control block forward.
  void advance(float hz) noexcept {
    phase += hz * static_cast<float>(FxEngine::kControlBlock) / kRate;
    phase -= std::floor(phase);
  }
  float sine(float offset) const noexcept { return std::sin(kTwoPi * (phase + offset)); }
  void reset() noexcept { phase = 0.0f; }

private:
  float phase = 0.0f;
};

// How long repeats take to fall by 60 dB, `gain` being one trip round the loop.
inline double echoTailSeconds(double timeMs, double gain) noexcept {
  constexpr double kLongest = 60.0;
  if (gain >= 1.0)
    return kLongest;
  const double repeats = gain < 0.01 ? 1.0 : 1.0 + std::log(0.001) / std::log(gain);
  return std::min(kLongest, 0.001 * timeMs * repeats);
}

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

// softLimit for antialiased().
inline double softCurve(double v) noexcept { return v / std::sqrt(1.0 + v * v); }
inline double softIntegral(double v) noexcept { return std::sqrt(1.0 + v * v); }

// A hard-kneed clipper for antialiased(): slope 1.5 at rest, dead flat past 1.
inline double kneeCurve(double v) noexcept {
  const double u = juce::jlimit(-1.0, 1.0, v);
  return 1.5 * u - 0.5 * u * u * u;
}
inline double kneeIntegral(double v) noexcept {
  const double u = std::abs(v);
  return u < 1.0 ? u * u * (0.75 - 0.125 * u * u) : u - 0.375;
}

// Runs a shaper at four times the base rate.
class Oversampled {
public:
  static constexpr int kFactor = 4;
  static constexpr float kShapeRate = kRate * kFactor;

  Oversampled() { oversampler.initProcessing(FxEngine::kControlBlock); }
  void reset() noexcept { oversampler.reset(); }

  // shape(channel, samples, count) works in place at kShapeRate. `out` may be
  // the input. At most kControlBlock samples.
  // shortcut: the filters delay the signal by a few samples, so a block's Mix
  // below 100% combs the top octave slightly; delay the dry path if it matters.
  template <typename Shape>
  void process(float* const* ch, int numCh, int n, Shape shape) noexcept {
    juce::dsp::AudioBlock<float> block(scratch, 2, static_cast<size_t>(n));
    for (int c = 0; c < 2; ++c) {
      if (c < numCh)
        std::copy_n(ch[c], n, scratch[c]);
      else
        std::fill_n(scratch[c], n, 0.0f);
    }
    auto up = oversampler.processSamplesUp(block);
    for (int c = 0; c < numCh; ++c)
      shape(static_cast<size_t>(c), up.getChannelPointer(static_cast<size_t>(c)), n * kFactor);
    oversampler.processSamplesDown(block);
    for (int c = 0; c < numCh; ++c)
      std::copy_n(scratch[c], n, ch[c]);
  }

  // A base-rate ramp stepped once per oversampled sample.
  static Ramp stretched(Ramp r) noexcept { return {r.value, r.step / kFactor}; }

private:
  juce::dsp::Oversampling<float> oversampler{
      2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true};
  float left[FxEngine::kControlBlock]{}, right[FxEngine::kControlBlock]{};
  float* scratch[2]{left, right};
};

// Base of the pedals that clip: shape() runs oversampled, the tone control and
// level at the base rate after it.
class Clipper : public FxEngine {
protected:
  static constexpr float kShapeRate = Oversampled::kShapeRate;

  explicit Clipper(size_t levelParam = 2) : levelIndex(levelParam) {}

  void clear() noexcept override {
    oversampled.reset();
    toneA = {};
    toneB = {};
    dc = {};
    drive.reset();
    tone.reset();
    level.reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    gain = Oversampled::stretched(drive.towards(driveGain(v[0])));
    cutoff = tone.towards(onePole(toneHz(v[1])));
    out = level.towards(dbToGain(v[levelIndex]));
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    oversampled.process(ch, numCh, n, [this](size_t c, float* x, int count) {
      Ramp ramp = gain;
      shape(x, count, ramp, c);
      if (c == 0)
        nextGain = ramp;
    });
    gain = nextGain;
    const float dcCut = onePole(12.0f);
    Ramp ramp, dull;
    for (int c = 0; c < numCh; ++c) {
      const auto k = static_cast<size_t>(c);
      ramp = out;
      dull = cutoff;
      for (int i = 0; i < n; ++i) {
        float x = ch[c][i];
        x -= dc[k].process(x, dcCut);
        const float f = dull.next();
        ch[c][i] = toneB[k].process(toneA[k].process(x, f), f) * ramp.next();
      }
    }
    out = ramp;
    cutoff = dull;
  }

  virtual float driveGain(float knob) const noexcept = 0;
  virtual float toneHz(float knob) const noexcept = 0;
  virtual void shape(float* x, int n, Ramp& gain, size_t channel) noexcept = 0;

private:
  size_t levelIndex;
  Oversampled oversampled;
  std::array<LowPass, 2> toneA, toneB, dc;
  Glide drive, tone, level;
  Ramp gain, nextGain, out, cutoff;
};

// Eight-line feedback delay network with a Householder matrix, fed through
// four diffusers per side.
class Tank {
public:
  static constexpr size_t kLines = 8;

  Tank() {
    for (size_t i = 0; i < kLines; ++i)
      lines.emplace_back(static_cast<int>(kLengths[i] * kMaxSize) + 32);
    for (const int length : kDiffusion)
      diffusers.emplace_back(length);
  }

  void reset() noexcept {
    for (auto& line : lines)
      line.reset();
    for (auto& line : diffusers)
      line.reset();
    damp = {};
    length = strength = {};
    damper.reset();
    feed.reset();
    spread.reset();
    lfo.reset();
  }

  // Once per control block. `decay` in seconds, `size` 0..1. No damping leaves
  // it to the caller's inLoop.
  void update(float decay, float size, float dampingHz = 0.0f) noexcept {
    const float scale =
        spread.towards(kMinSize + (kMaxSize - kMinSize) * size, kLengths[kLines - 1]);
    damping = damper.towards(dampingHz > 0.0f ? onePole(dampingHz) : 1.0f);
    lfo.advance(0.6f);
    float energy = 0.0f;
    for (size_t l = 0; l < kLines; ++l) {
      const float samples = kLengths[l] * scale;
      const float kept = std::pow(10.0f, -3.0f * samples / (kRate * decay));
      energy += kept * kept;
      gain[l] = strength[l].towards(kept);
      const float drift = 5.0f * lfo.sine(static_cast<float>(l) / static_cast<float>(kLines));
      tap[l] = length[l].towards(samples + drift);
    }
    // Longer decays pile up more energy: scale the input so turning Decay
    // changes the length of the tail, not its loudness.
    input = feed.towards(std::sqrt(1.0f - energy / static_cast<float>(kLines)));
  }

  // The most a caller may turn up what goes round again: any more and some
  // frequency would come back louder than it left.
  float headroom() const noexcept {
    return 1.0f / (gain[0].value + std::max(0.0f, gain[0].step * FxEngine::kControlBlock));
  }

  // inLoop(out) may rework what the lines hand back before it recirculates; it
  // must not add energy, or the decay time stops meaning anything.
  template <typename InLoop>
  void tick(float left, float right, float (&wet)[2], InLoop inLoop) noexcept {
    float in[2]{left, right};
    for (size_t side = 0; side < 2; ++side)
      for (size_t k = 0; k < kDiffusers; ++k)
        in[side] = diffuse(side * kDiffusers + k, in[side]);

    std::array<float, kLines> out;
    const float dull = damping.next(), level = input.next();
    for (size_t l = 0; l < kLines; ++l)
      out[l] = damp[l].process(lines[l].read(tap[l].next()), dull) * gain[l].next();
    inLoop(out);
    float sum = 0.0f;
    for (const float x : out)
      sum += x;
    const float spread = sum * (2.0f / static_cast<float>(kLines));
    wet[0] = wet[1] = 0.0f;
    for (size_t l = 0; l < kLines; ++l) {
      const size_t side = l & 1;
      lines[l].push(level * in[side] + out[l] - spread);
      wet[side] += (l & 2) != 0 ? -out[l] : out[l];
    }
  }

  // One channel in, both sides folded into one out.
  template <typename InLoop>
  float tickMono(float x, InLoop inLoop) noexcept {
    float wet[2];
    tick(x, x, wet, inLoop);
    return 0.7071f * (wet[0] + wet[1]);
  }

private:
  static constexpr size_t kDiffusers = 4;
  static constexpr float kMinSize = 0.45f;
  static constexpr float kMaxSize = 1.5f;
  // Mutually prime, 29 to 78 ms at 48 kHz.
  static constexpr std::array<float, kLines> kLengths{1409, 1693, 1949, 2281, 2593, 2939, 3301, 3761};
  static constexpr std::array<int, 2 * kDiffusers> kDiffusion{229, 173, 613, 449, 241, 181, 641, 431};

  float diffuse(size_t index, float x) noexcept {
    constexpr float kGain = 0.62f;
    const float delayed = diffusers[index].at(kDiffusion[index]);
    const float y = x - kGain * delayed;
    diffusers[index].push(y);
    return delayed + kGain * y;
  }

  std::vector<DelayLine> lines, diffusers;
  std::array<LowPass, kLines> damp;
  std::array<Glide, kLines> length, strength;
  std::array<Ramp, kLines> tap, gain;
  Glide damper, feed;
  Slide spread;
  Ramp damping, input;
  Lfo lfo;
};

}  // namespace fx
