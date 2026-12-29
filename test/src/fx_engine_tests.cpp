// The effect pedals (FxEngine): each one's audible contract, and the safety
// rules all of them share (bounded, finite, silent on silence, no allocation
// while processing).
#include <gtest/gtest.h>
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <new>
#include <utility>
#include <vector>
#include "FxEngine.h"

namespace {
thread_local bool countAllocations = false;
std::atomic<int> allocations{0};
}  // namespace

void* operator new(std::size_t size) {
  if (countAllocations)
    allocations.fetch_add(1);
  if (void* p = std::malloc(size > 0 ? size : 1))
    return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

constexpr double kRate = 48000.0;

struct Stereo {
  std::vector<float> left, right;
  explicit Stereo(int n) : left(static_cast<size_t>(n)), right(static_cast<size_t>(n)) {}
  int size() const { return static_cast<int>(left.size()); }
};

void run(FxEngine& fx, Stereo& audio, const FxValues& values, int blockSize = 64,
         bool independent = false) {
  for (int start = 0; start < audio.size(); start += blockSize) {
    float* channels[2]{audio.left.data() + start, audio.right.data() + start};
    fx.process(channels, 2, std::min(blockSize, audio.size() - start), values, independent);
  }
}

Stereo sine(double hz, float amplitude, int n) {
  Stereo s(n);
  for (int i = 0; i < n; ++i)
    s.left[static_cast<size_t>(i)] = s.right[static_cast<size_t>(i)] =
        amplitude * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hz * i / kRate));
  return s;
}

Stereo noise(float amplitude, int n, int seed = 7) {
  Stereo s(n);
  juce::Random random(seed);
  for (int i = 0; i < n; ++i) {
    s.left[static_cast<size_t>(i)] = amplitude * (2.0f * random.nextFloat() - 1.0f);
    s.right[static_cast<size_t>(i)] = amplitude * (2.0f * random.nextFloat() - 1.0f);
  }
  return s;
}

// A plucked low string: decaying harmonics, the same in both channels.
Stereo pluck(double hz, float amplitude, int n, double seconds = 3.0) {
  Stereo s(n);
  for (int h = 1; h <= 24 && hz * h < 12000.0; ++h) {
    const double level = std::sin(0.5 * h) / std::pow(h, 0.8);
    const double decay = std::log(0.001) * (1.0 + 0.1 * h) / (seconds * kRate);
    for (int i = 0; i < n; ++i)
      s.left[static_cast<size_t>(i)] += static_cast<float>(
          level * std::exp(decay * i) *
          std::sin(juce::MathConstants<double>::twoPi * hz * h * i / kRate + 0.7 * h * h));
  }
  float top = 0.0f;
  for (const float x : s.left)
    top = std::max(top, std::abs(x));
  for (float& x : s.left)
    x *= amplitude / top;
  s.right = s.left;
  return s;
}

double rms(const std::vector<float>& x, int from, int to) {
  double sum = 0.0;
  for (int i = from; i < to; ++i)
    sum += static_cast<double>(x[static_cast<size_t>(i)]) * x[static_cast<size_t>(i)];
  return std::sqrt(sum / (to - from));
}

double db(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }

float peak(const std::vector<float>& x) {
  float p = 0.0f;
  for (const float v : x)
    p = std::max(p, std::abs(v));
  return p;
}

// Amplitude of one frequency over the last second (whole cycles for integer Hz).
double toneLevel(const std::vector<float>& x, double hz) {
  const int n = static_cast<int>(kRate);
  const int from = static_cast<int>(x.size()) - n;
  double re = 0.0, im = 0.0;
  for (int i = 0; i < n; ++i) {
    const double phase = juce::MathConstants<double>::twoPi * hz * i / kRate;
    re += x[static_cast<size_t>(from + i)] * std::cos(phase);
    im += x[static_cast<size_t>(from + i)] * std::sin(phase);
  }
  return 2.0 * std::sqrt(re * re + im * im) / n;
}

FxValues with(FxKind kind, std::initializer_list<std::pair<const char*, float>> changes) {
  const FxSpec& spec = fxSpec(kind);
  FxValues v = spec.defaults();
  for (const auto& [id, value] : changes) {
    const int index = spec.indexOf(id);
    EXPECT_GE(index, 0) << id;
    if (index >= 0)
      v[static_cast<size_t>(index)] = value;
  }
  return v;
}

constexpr int kFftSize = 1 << 16;
constexpr double kBinHz = kRate / kFftSize;

// Amplitudes per bin of the last kFftSize samples, Blackman-Harris window.
std::vector<double> spectrum(const std::vector<float>& x) {
  std::vector<float> data(2 * kFftSize);
  const size_t from = x.size() - kFftSize;
  for (size_t i = 0; i < kFftSize; ++i) {
    const double p = juce::MathConstants<double>::twoPi * static_cast<double>(i) / kFftSize;
    const double w =
        0.35875 - 0.48829 * std::cos(p) + 0.14128 * std::cos(2 * p) - 0.01168 * std::cos(3 * p);
    data[i] = static_cast<float>(w * x[from + i]);
  }
  juce::dsp::FFT(16).performFrequencyOnlyForwardTransform(data.data());
  std::vector<double> out(kFftSize / 2);
  for (size_t i = 0; i < out.size(); ++i)
    out[i] = data[i] * 2.0 / (0.35875 * kFftSize);
  return out;
}

double loudest(const std::vector<double>& spectrum, double fromHz, double toHz) {
  double top = 0.0;
  for (auto i = static_cast<size_t>(fromHz / kBinHz); i < static_cast<size_t>(toHz / kBinHz); ++i)
    top = std::max(top, spectrum[i]);
  return top;
}

// The loudest thing below 20 kHz that is not a harmonic of the note, in dB
// against the note. `spread` is the share of its own frequency a harmonic may
// wander, for a pedal that bends the pitch.
double worstAlias(FxKind kind, const FxValues& v, float amplitude, double spread = 0.0) {
  constexpr int kNote = 6827;  // a prime number of bins, 5 kHz
  auto fx = FxEngine::create(kind);
  Stereo audio = sine(kNote * kBinHz, amplitude, 48000 + kFftSize);
  run(*fx, audio, v);
  const auto bins = spectrum(audio.left);
  double alias = 0.0;
  for (int i = static_cast<int>(20.0 / kBinHz); i < static_cast<int>(20000.0 / kBinHz); ++i) {
    const int away = std::min(i % kNote, kNote - i % kNote);
    if (away > 10.0 / kBinHz + spread * i)
      alias = std::max(alias, bins[static_cast<size_t>(i)]);
  }
  const double guard = 10.0 + spread * kNote * kBinHz;
  return db(alias / loudest(bins, kNote * kBinHz - guard, kNote * kBinHz + guard));
}

// Level per millisecond. Exact for a carrier with whole cycles per window.
std::vector<double> envelope(const std::vector<float>& x) {
  std::vector<double> out;
  for (int i = 0; i + 48 <= static_cast<int>(x.size()); i += 48)
    out.push_back(rms(x, i, i + 48));
  return out;
}

// Frequency of a steady carrier around `hz`, per millisecond. Averaging over
// two of them cancels the image exactly when `hz` is a multiple of 250.
std::vector<double> pitch(const std::vector<float>& x, double hz) {
  std::vector<double> out;
  std::complex<double> sum = 0.0, previous = 0.0;
  double last = 0.0;
  for (size_t i = 0; i < x.size(); ++i) {
    sum += static_cast<double>(x[i]) *
           std::polar(1.0, -juce::MathConstants<double>::twoPi * hz * static_cast<double>(i) / kRate);
    if (i % 48 == 47) {
      const double phase = std::arg(sum + previous);
      out.push_back(hz + std::remainder(phase - last, juce::MathConstants<double>::twoPi) *
                             1000.0 / juce::MathConstants<double>::twoPi);
      last = phase;
      previous = std::exchange(sum, 0.0);
    }
  }
  return out;
}

// How often a per-millisecond curve swings through its own middle, in Hz.
double swingRate(const std::vector<double>& curve, size_t from, size_t to) {
  const auto [low, high] = std::minmax_element(curve.begin() + static_cast<long>(from),
                                               curve.begin() + static_cast<long>(to));
  const double middle = 0.5 * (*low + *high), margin = 0.2 * (*high - *low);
  bool armed = false;
  int count = 0;
  size_t first = 0, last = 0;
  for (size_t i = from; i < to; ++i) {
    if (curve[i] < middle - margin)
      armed = true;
    if (armed && curve[i] > middle) {
      armed = false;
      (count++ == 0 ? first : last) = i;
    }
  }
  return count < 2 ? 0.0 : 1000.0 * (count - 1) / static_cast<double>(last - first);
}

double swingDb(const std::vector<double>& curve, size_t from) {
  const auto [low, high] =
      std::minmax_element(curve.begin() + static_cast<long>(from), curve.end());
  return db(*high / *low);
}

double cents(double ratio) { return 1200.0 * std::log2(ratio); }

// Total harmonic distortion of a steady note, as a ratio.
double distortion(FxKind kind, const FxValues& v, double hz, float amplitude) {
  auto fx = FxEngine::create(kind);
  Stereo audio = sine(hz, amplitude, 96000);
  run(*fx, audio, v);
  double sum = 0.0;
  for (int h = 2; h <= 20 && hz * h < 20000.0; ++h)
    sum += juce::square(toneLevel(audio.left, hz * h));
  return std::sqrt(sum) / toneLevel(audio.left, hz);
}

double gainAt(FxKind kind, const FxValues& v, double hz, float amplitude) {
  auto fx = FxEngine::create(kind);
  Stereo audio = sine(hz, amplitude, 96000);
  run(*fx, audio, v);
  return db(toneLevel(audio.left, hz) / amplitude);
}

class EveryFx : public ::testing::TestWithParam<int> {
protected:
  FxKind kind() const { return static_cast<FxKind>(GetParam()); }
  std::unique_ptr<FxEngine> fx = FxEngine::create(kind());
};

}  // namespace

TEST(FxSpecTest, IdsRoundTripAndDefaultsAreInRange) {
  for (int i = 0; i < kNumFxKinds; ++i) {
    const FxSpec& spec = fxSpec(static_cast<FxKind>(i));
    EXPECT_EQ(static_cast<int>(spec.kind), i);
    EXPECT_EQ(fxKindFromId(spec.id), spec.kind);
    for (int p = 0; p < spec.numParams; ++p) {
      const auto& param = spec.params[static_cast<size_t>(p)];
      EXPECT_EQ(spec.sanitize(p, param.def), param.def) << spec.id << "." << param.id;
      EXPECT_EQ(spec.sanitize(p, 1.0e9f), param.max);
      EXPECT_EQ(spec.sanitize(p, std::nanf("")), param.def);
    }
  }
  EXPECT_FALSE(fxKindFromId("nonsense").has_value());
}

TEST_P(EveryFx, SilenceInSilenceOut) {
  Stereo audio(48000);
  run(*fx, audio, fxSpec(kind()).defaults());
  EXPECT_LT(peak(audio.left), 1.0e-6f);
  EXPECT_LT(peak(audio.right), 1.0e-6f);
}

// Every knob at both ends, fed far hotter than a real signal.
TEST_P(EveryFx, StaysBoundedAtTheExtremes) {
  const FxSpec& spec = fxSpec(kind());
  for (int mask = 0; mask < (1 << spec.numParams); ++mask) {
    FxValues v{};
    for (int p = 0; p < spec.numParams; ++p) {
      const auto& param = spec.params[static_cast<size_t>(p)];
      v[static_cast<size_t>(p)] = (mask >> p & 1) != 0 ? param.max : param.min;
    }
    fx->reset();
    Stereo audio = noise(2.0f, 48000);
    run(*fx, audio, v);
    for (const auto* channel : {&audio.left, &audio.right}) {
      const float p = peak(*channel);
      ASSERT_TRUE(std::isfinite(p)) << spec.id << " mask " << mask;
      ASSERT_LT(p, 400.0f) << spec.id << " mask " << mask;  // +30 dB boost, +12 dB shelf
    }
  }
}

// A note rather than noise from here on: an octaver has nothing to say to noise.
TEST_P(EveryFx, RecoversFromABadSample) {
  Stereo audio = pluck(110.0, 0.2f, 48000);
  audio.left[1000] = std::numeric_limits<float>::infinity();
  audio.right[2000] = std::nanf("");
  run(*fx, audio, fxSpec(kind()).defaults());
  for (const auto* channel : {&audio.left, &audio.right})
    for (const float x : *channel)
      ASSERT_TRUE(std::isfinite(x));
  EXPECT_GT(rms(audio.left, 40000, 48000), 1.0e-4);
}

TEST_P(EveryFx, ResetForgetsTheTail) {
  Stereo loud = noise(0.5f, 48000);
  const FxValues v = fxSpec(kind()).defaults();
  run(*fx, loud, v);
  fx->reset();
  Stereo quiet(48000);
  run(*fx, quiet, v);
  EXPECT_LT(peak(quiet.left), 1.0e-6f);
}

TEST_P(EveryFx, NeverAllocatesWhileProcessing) {
  Stereo audio = noise(0.5f, 9600);
  const FxSpec& spec = fxSpec(kind());
  FxValues v = spec.defaults();
  allocations.store(0);
  countAllocations = true;
  run(*fx, audio, v);
  for (int p = 0; p < spec.numParams; ++p)
    v[static_cast<size_t>(p)] = spec.params[static_cast<size_t>(p)].max;
  run(*fx, audio, v);
  fx->reset();
  countAllocations = false;
  EXPECT_EQ(allocations.load(), 0);
}

TEST_P(EveryFx, RunsOnOneChannel) {
  Stereo audio = pluck(110.0, 0.3f, 24000);
  float* channel[1]{audio.left.data()};
  fx->process(channel, 1, audio.size(), fxSpec(kind()).defaults());
  EXPECT_TRUE(std::isfinite(peak(audio.left)));
  EXPECT_GT(rms(audio.left, 12000, 24000), 1.0e-4);
}

// Bit for bit: hosts change their buffer size, and a pedal must not care.
TEST_P(EveryFx, SoundsTheSameAtAnyBlockSize) {
  const FxSpec& spec = fxSpec(kind());
  FxValues v = spec.defaults();
  for (int p = 0; p < spec.numParams; ++p)
    v[static_cast<size_t>(p)] = 0.5f * (v[static_cast<size_t>(p)] + spec.params[static_cast<size_t>(p)].max);
  const Stereo note = pluck(110.0, 0.4f, 48000);
  Stereo reference = note;
  run(*fx, reference, v, 512);
  for (const int blockSize : {1, 17, 100, 441}) {
    fx->reset();
    Stereo audio = note;
    run(*fx, audio, v, blockSize);
    ASSERT_EQ(audio.left, reference.left) << blockSize;
    ASSERT_EQ(audio.right, reference.right) << blockSize;
  }
}

// Two takes at once: neither may be heard in the other.
TEST_P(EveryFx, IndependentChannelsStayApart) {
  const FxValues v = fxSpec(kind()).defaults();
  Stereo together = pluck(110.0, 0.4f, 48000);
  const std::vector<float> note = together.left;
  std::fill(together.right.begin(), together.right.end(), 0.0f);
  run(*fx, together, v, 64, true);
  EXPECT_LT(peak(together.right), 1.0e-6f);
  EXPECT_GT(rms(together.left, 12000, 48000), 1.0e-4);
}

// Subnormal numbers cost many times a normal one and linger in every filter
// that decays towards zero.
TEST_P(EveryFx, LeavesNoSubnormalsBehind) {
  Stereo audio = pluck(110.0, 0.4f, 48000 * 8);
  std::fill(audio.left.begin() + 24000, audio.left.end(), 0.0f);
  std::fill(audio.right.begin() + 24000, audio.right.end(), 0.0f);
  run(*fx, audio, fxSpec(kind()).defaults());
  for (const auto* channel : {&audio.left, &audio.right})
    for (const float x : *channel)
      ASSERT_NE(std::fpclassify(x), FP_SUBNORMAL);
}

// Hosts stop processing once the reported tail is over.
TEST_P(EveryFx, TailIsOverWhenItSays) {
  const FxValues v = fxSpec(kind()).defaults();
  const int after = 24000 + static_cast<int>(kRate * fx->tailSeconds(v));
  Stereo audio = pluck(110.0, 0.4f, after + 9600);
  std::fill(audio.left.begin() + 24000, audio.left.end(), 0.0f);
  std::fill(audio.right.begin() + 24000, audio.right.end(), 0.0f);
  run(*fx, audio, v);
  EXPECT_LT(db(rms(audio.left, after + 4800, after + 9600) / rms(audio.left, 0, 24000)), -50.0);
}

// How much a moving knob steps instead of gliding. Values are worked out once
// per control block, so steps all fall on the same place of that grid: fold
// the curvature of the output onto it, and they stand out from whatever the
// pedal itself does to the note. 1 is perfectly smooth.
double stepping(FxKind kind, int param, bool jumping) {
  const auto& range = fxSpec(kind).params[static_cast<size_t>(param)];
  auto fx = FxEngine::create(kind);
  Stereo audio = sine(110.3, 0.3f, 48000 * 3);
  for (size_t i = 0; i < 4800; ++i)  // an echo would keep repeating a hard start
    audio.right[i] = audio.left[i] *=
        0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * static_cast<float>(i) / 4800.0f);
  FxValues v = fxSpec(kind).defaults();
  for (int start = 0; start < audio.size(); start += 64) {
    const float phase = static_cast<float>(start % 24000) / 24000.0f;  // there and back, twice a second
    const float place = jumping ? (phase < 0.5f ? 0.0f : 1.0f) : std::abs(2.0f * phase - 1.0f);
    v[static_cast<size_t>(param)] = range.min + place * (range.max - range.min);
    float* channels[2]{audio.left.data() + start, audio.right.data() + start};
    fx->process(channels, 2, 64, v);
  }
  std::array<double, FxEngine::kControlBlock> grid{};
  for (size_t i = 24000; i < audio.left.size(); ++i)
    grid[i % grid.size()] +=
        juce::square(static_cast<double>(audio.left[i]) - 2.0 * audio.left[i - 1] + audio.left[i - 2]);
  std::sort(grid.begin(), grid.end());
  return grid.back() / grid[grid.size() / 2];
}

// Macros and morphing move any knob at any time.
TEST_P(EveryFx, KnobsGlideWithoutZipperNoise) {
  const FxSpec& spec = fxSpec(kind());
  for (int p = 0; p < spec.numParams; ++p)
    EXPECT_LT(stepping(kind(), p, false), 1.5) << spec.id << "." << spec.params[static_cast<size_t>(p)].id;
}

INSTANTIATE_TEST_SUITE_P(FxEngine, EveryFx, ::testing::Range(0, kNumFxKinds), [](const auto& info) {
  return std::string(fxSpec(static_cast<FxKind>(info.param)).id);
});

// The harder case, from one end to the other at once, for everything that sits
// in a feedback loop or a filter.
TEST(FxKnobTest, JumpsAreSmoothedToo) {
  for (const auto& [kind, id] : std::initializer_list<std::pair<FxKind, const char*>>{
           {FxKind::Compressor, "threshold"},
           {FxKind::Boost, "tight"},
           {FxKind::Boost, "bright"},
           {FxKind::Overdrive, "tone"},
           {FxKind::Distortion, "tone"},
           {FxKind::Wah, "resonance"},
           {FxKind::Phaser, "feedback"},
           {FxKind::Flanger, "feedback"},
           {FxKind::Delay, "time"},
           {FxKind::Delay, "feedback"},
           {FxKind::Reverb, "decay"},
           {FxKind::Reverb, "size"},
           {FxKind::Reverb, "damping"},
           {FxKind::Reverb, "lowcut"},
           {FxKind::BassDrive, "drive"},
           {FxKind::Rotary, "drive"},
           {FxKind::TapeEcho, "wear"},
           {FxKind::TapeEcho, "tone"},
           {FxKind::Spring, "decay"},
           {FxKind::Spring, "tone"},
           {FxKind::Shimmer, "decay"},
           {FxKind::Shimmer, "damping"}})
    EXPECT_LT(stepping(kind, fxSpec(kind).indexOf(id), true), 1.5) << fxSpec(kind).id << "." << id;
}

TEST(FxCompressorTest, FollowsItsRatio) {
  auto fx = FxEngine::create(FxKind::Compressor);
  Stereo audio = sine(1000, juce::Decibels::decibelsToGain(-6.0f), 96000);
  run(*fx, audio,
      with(FxKind::Compressor,
           {{"threshold", -24.0f}, {"ratio", 4.0f}, {"attack", 0.1f}, {"release", 1000.0f}, {"makeup", 0.0f}}));
  // 18 dB over at 4:1 leaves 4.5 dB over: a peak of -19.5 dB.
  EXPECT_NEAR(db(toneLevel(audio.left, 1000)), -19.5, 0.7);
  EXPECT_NEAR(fx->gainReductionDb(), 13.5f, 0.7f);
}

TEST(FxCompressorTest, LeavesQuietSignalsAlone) {
  auto fx = FxEngine::create(FxKind::Compressor);
  Stereo audio = sine(1000, 0.01f, 96000);
  run(*fx, audio, with(FxKind::Compressor, {{"threshold", -20.0f}, {"makeup", 0.0f}}));
  EXPECT_NEAR(db(toneLevel(audio.left, 1000) / 0.01), 0.0, 0.05);
}

TEST(FxCompressorTest, IndependentChannelsDoNotDuckEachOther) {
  const FxValues v = with(FxKind::Compressor, {{"threshold", -40.0f}, {"makeup", 0.0f}});
  for (const bool independent : {false, true}) {
    auto fx = FxEngine::create(FxKind::Compressor);
    Stereo audio = sine(1000, 0.5f, 96000);
    for (float& x : audio.right)
      x *= 0.002f;
    run(*fx, audio, v, 64, independent);
    const double change = db(toneLevel(audio.right, 1000) / 0.001);
    if (independent)
      EXPECT_NEAR(change, 0.0, 0.1);
    else
      EXPECT_LT(change, -15.0);
  }
}

TEST(FxBoostTest, AppliesExactlyItsGain) {
  auto fx = FxEngine::create(FxKind::Boost);
  Stereo audio = sine(1000, 0.05f, 96000);
  run(*fx, audio, with(FxKind::Boost, {{"gain", 12.0f}}));
  EXPECT_NEAR(db(toneLevel(audio.left, 1000) / 0.05), 12.0, 0.05);
}

// The newer pedals sit at the level of what goes in. (The first ten predate
// the rule, and Boost and the two clippers are meant to be louder.)
TEST(FxLoudnessTest, DefaultsKeepTheLevelOfAPluckedNote) {
  for (int k = static_cast<int>(FxKind::Fuzz); k < kNumFxKinds; ++k) {
    const FxSpec& spec = fxSpec(static_cast<FxKind>(k));
    double in = 0.0, out = 0.0;
    for (const double hz : {82.4, 110.0, 196.0, 329.6}) {
      auto fx = FxEngine::create(spec.kind);
      const Stereo dry = pluck(hz, 0.3f, 72000);
      Stereo wet = dry;
      run(*fx, wet, spec.defaults());
      for (size_t i = 0; i < dry.left.size(); ++i) {
        in += juce::square(dry.left[i]);
        out += juce::square(dry.left[i] + spec.defaultMix * (wet.left[i] - dry.left[i]));
      }
    }
    EXPECT_NEAR(10.0 * std::log10(out / in), 0.0, 3.0) << spec.id;
  }
}

// Everything in the audible band that is not a harmonic, at the hardest
// settings of every pedal that bends a waveform.
TEST(FxAliasingTest, StaysFiftyDbUnderTheNote) {
  const auto check = [](FxKind kind, const FxValues& v, double spread = 0.0) {
    for (const float amplitude : {0.1f, 0.5f})
      EXPECT_LT(worstAlias(kind, v, amplitude, spread), -50.0) << fxSpec(kind).id << " " << amplitude;
  };
  check(FxKind::Compressor, fxSpec(FxKind::Compressor).defaults());
  check(FxKind::Overdrive, with(FxKind::Overdrive, {{"drive", 10.0f}, {"tone", 10.0f}}));
  check(FxKind::Distortion, with(FxKind::Distortion, {{"drive", 10.0f}, {"tone", 10.0f}}));
  for (const float bias : {0.0f, 50.0f, 100.0f})
    check(FxKind::Fuzz, with(FxKind::Fuzz, {{"fuzz", 10.0f}, {"tone", 10.0f}, {"bias", bias}}));
  check(FxKind::BassDrive,
        with(FxKind::BassDrive, {{"drive", 10.0f}, {"tone", 10.0f}, {"blend", 100.0f}}));
  for (const float release : {10.0f, 100.0f})
    check(FxKind::Limiter,
          with(FxKind::Limiter, {{"gain", 24.0f}, {"ceiling", -24.0f}, {"release", release}}));
  check(FxKind::Rotary, with(FxKind::Rotary, {{"drive", 10.0f}, {"speed", 1.0f}}), 0.035);
  check(FxKind::TapeEcho,
        with(FxKind::TapeEcho,  // short echoes, so the loop has settled in time
             {{"time", 40.0f}, {"wear", 0.0f}, {"repeats", 50.0f}, {"tone", 10000.0f}}));
  check(FxKind::TapeEcho,
        with(FxKind::TapeEcho, {{"wear", 100.0f}, {"repeats", 0.0f}, {"tone", 10000.0f}}), 0.035);
  check(FxKind::Spring, with(FxKind::Spring, {{"dwell", 10.0f}, {"tone", 10.0f}}));
}

TEST(FxFuzzTest, CleansUpWhenPlayedSoftly) {
  const FxValues v = fxSpec(FxKind::Fuzz).defaults();
  EXPECT_GT(distortion(FxKind::Fuzz, v, 220, 0.3f), 0.3);
  EXPECT_LT(distortion(FxKind::Fuzz, v, 220, 0.01f), 0.08);
}

TEST(FxFuzzTest, IsLopsided) {
  auto fx = FxEngine::create(FxKind::Fuzz);
  Stereo audio = sine(220, 0.1f, 96000);
  run(*fx, audio, fxSpec(FxKind::Fuzz).defaults());
  // A symmetric clipper has no second harmonic at all.
  EXPECT_GT(db(toneLevel(audio.left, 440) / toneLevel(audio.left, 220)), -25.0);
}

TEST(FxFuzzTest, ExtremeBiasGatesQuietNotesOnly) {
  const auto level = [](float bias, float amplitude) {
    auto fx = FxEngine::create(FxKind::Fuzz);
    Stereo audio = sine(220, amplitude, 96000);
    run(*fx, audio, with(FxKind::Fuzz, {{"bias", bias}}));
    return rms(audio.left, 48000, 96000);
  };
  EXPECT_LT(level(100.0f, 0.008f), 1.0e-6);  // shut, not just quiet
  EXPECT_GT(level(30.0f, 0.008f), 1.0e-3);
  EXPECT_GT(level(100.0f, 0.3f), 0.05);
}

TEST(FxBassDriveTest, IsFlatAtMinimumDrive) {
  for (const float crossover : {60.0f, 220.0f, 1000.0f}) {
    const FxValues v = with(FxKind::BassDrive, {{"drive", 0.0f}, {"blend", 100.0f}, {"tone", 0.0f},
                                               {"crossover", crossover}});
    for (const double hz : {31.0, 60.0, 220.0, 500.0, 1000.0, 4000.0, 12000.0, 18000.0})
      EXPECT_NEAR(gainAt(FxKind::BassDrive, v, hz, 0.3f), 0.0, 0.05) << crossover << " " << hz;
  }
}

TEST(FxBassDriveTest, DrivesOnlyWhatIsAboveTheCrossover) {
  const FxValues v = with(FxKind::BassDrive, {{"drive", 10.0f}, {"blend", 100.0f}});
  EXPECT_LT(distortion(FxKind::BassDrive, v, 41, 0.3f), 0.005);
  EXPECT_NEAR(gainAt(FxKind::BassDrive, v, 41, 0.3f), 0.0, 0.5);
  EXPECT_GT(distortion(FxKind::BassDrive, v, 1000, 0.3f), 0.15);
}

TEST(FxLimiterTest, NeverExceedsTheCeiling) {
  for (const float ceiling : {-24.0f, -6.0f, 0.0f}) {
    for (const float release : {10.0f, 1000.0f}) {
      auto fx = FxEngine::create(FxKind::Limiter);
      Stereo audio = noise(1.0f, 96000);
      // From silence to full scale and back, the attack a limiter gets wrong.
      for (size_t i = 0; i < audio.left.size(); ++i)
        if ((i / 2400) % 2 == 0)
          audio.left[i] = audio.right[i] = 0.0f;
      run(*fx, audio,
          with(FxKind::Limiter, {{"gain", 24.0f}, {"ceiling", ceiling}, {"release", release}}));
      const float limit = std::pow(10.0f, ceiling / 20.0f);
      EXPECT_LE(peak(audio.left), limit);
      EXPECT_LE(peak(audio.right), limit);
      EXPECT_GT(peak(audio.left), 0.99f * limit);
    }
  }
}

TEST(FxLimiterTest, IsTransparentAndOnTimeBelowTheCeiling) {
  auto fx = FxEngine::create(FxKind::Limiter);
  Stereo audio = noise(0.2f, 9600);
  const std::vector<float> dry = audio.left;
  run(*fx, audio, with(FxKind::Limiter, {{"gain", 0.0f}, {"ceiling", -6.0f}}));
  EXPECT_EQ(audio.left, dry);
  EXPECT_FLOAT_EQ(fx->gainReductionDb(), 0.0f);
}

TEST(FxLimiterTest, ReportsItsReductionAndReleasesOnTime) {
  auto fx = FxEngine::create(FxKind::Limiter);
  const FxValues v = with(FxKind::Limiter, {{"gain", 12.0f}, {"ceiling", -12.0f}, {"release", 200.0f}});
  Stereo loud = sine(1000, 0.5f, 48000);
  run(*fx, loud, v);
  EXPECT_NEAR(fx->gainReductionDb(), 18.0f, 0.1f);

  // The envelope falls by 63% in the release time, after the 12 ms hold.
  Stereo quiet(static_cast<int>(kRate * 0.212));
  run(*fx, quiet, v);
  EXPECT_NEAR(fx->gainReductionDb(), 18.0f - 8.69f, 0.6f);
}

TEST(FxLimiterTest, IndependentChannelsDoNotDuckEachOther) {
  for (const bool independent : {false, true}) {
    auto fx = FxEngine::create(FxKind::Limiter);
    Stereo audio = sine(1000, 0.5f, 96000);
    for (float& x : audio.right)
      x *= 0.02f;
    run(*fx, audio, with(FxKind::Limiter, {{"gain", 0.0f}, {"ceiling", -20.0f}}), 64, independent);
    EXPECT_NEAR(db(toneLevel(audio.right, 1000) / 0.01), independent ? 0.0 : -14.0, 0.1);
  }
}

TEST(FxTremoloTest, RunsAtItsRateAndDepth) {
  for (const float hz : {0.5f, 5.0f, 15.0f}) {
    auto fx = FxEngine::create(FxKind::Tremolo);
    Stereo audio = sine(1000, 0.3f, 48000 * 10);
    run(*fx, audio, with(FxKind::Tremolo, {{"rate", hz}, {"depth", 50.0f}, {"shape", 0.0f}}));
    const auto level = envelope(audio.left);
    EXPECT_NEAR(swingRate(level, 500, level.size()), hz, 0.01 * hz);
    EXPECT_NEAR(swingDb(level, 500), 6.02, 0.2);
  }
}

TEST(FxTremoloTest, ShapeSquaresTheSwing) {
  const auto timeAtTheEnds = [](float shape) {
    auto fx = FxEngine::create(FxKind::Tremolo);
    Stereo audio = sine(1000, 0.3f, 96000);
    run(*fx, audio,
        with(FxKind::Tremolo, {{"rate", 2.0f}, {"depth", 100.0f}, {"shape", shape}}));
    const auto level = envelope(audio.left);
    const double top = *std::max_element(level.begin(), level.end());
    return static_cast<double>(std::count_if(level.begin(), level.end(), [&](double x) {
             return x < 0.1 * top || x > 0.9 * top;
           })) / static_cast<double>(level.size());
  };
  EXPECT_NEAR(timeAtTheEnds(0.0f), 0.41, 0.05);
  EXPECT_GT(timeAtTheEnds(100.0f), 0.9);
}

TEST(FxTremoloTest, HarmonicModeSwingsTheBandsAgainstEachOther) {
  const auto level = [](float harmonic, double hz) {
    auto fx = FxEngine::create(FxKind::Tremolo);
    Stereo audio = sine(hz, 0.3f, 96000);
    run(*fx, audio, with(FxKind::Tremolo, {{"rate", 2.0f}, {"depth", 100.0f}, {"harmonic", harmonic}}));
    // At 1.125 s the sine is a quarter turn past the start of a cycle.
    return std::pair{rms(audio.left, 53760, 54240), rms(audio.left, 65760, 66240)};
  };
  const auto [lowUp, lowDown] = level(1.0f, 100);
  const auto [highUp, highDown] = level(1.0f, 6000);
  EXPECT_GT(lowUp, 3.0 * lowDown);
  EXPECT_LT(highUp, highDown / 3.0);
  const auto [plainUp, plainDown] = level(0.0f, 6000);
  EXPECT_GT(plainUp, 3.0 * plainDown);
}

TEST(FxVibeTest, VibratoBendsThePitchAtItsRateAndHoldsTheLevel) {
  for (const float hz : {1.0f, 6.0f}) {
    auto fx = FxEngine::create(FxKind::Vibe);
    Stereo audio = sine(1000, 0.3f, 48000 * 8);
    run(*fx, audio, with(FxKind::Vibe, {{"rate", hz}, {"depth", 100.0f}, {"vibrato", 1.0f}}));
    const auto bend = pitch(audio.left, 1000);
    EXPECT_NEAR(swingRate(bend, 1000, bend.size()), hz, 0.02 * hz);
    EXPECT_LT(swingDb(envelope(audio.left), 1000), 1.0);
    const auto [low, high] = std::minmax_element(bend.begin() + 1000, bend.end());
    EXPECT_GT(cents(*high / *low), 10.0);
  }
}

TEST(FxVibeTest, TheLampLightsFasterThanItCools) {
  auto fx = FxEngine::create(FxKind::Vibe);
  Stereo audio = sine(1000, 0.3f, 48000 * 6);
  run(*fx, audio, with(FxKind::Vibe, {{"rate", 4.0f}, {"depth", 100.0f}, {"vibrato", 1.0f}}));
  const auto bend = pitch(audio.left, 1000);
  const auto [low, high] = std::minmax_element(bend.begin() + 1000, bend.end());
  EXPECT_GT(cents(*high / 1000.0), 1.2 * -cents(*low / 1000.0));
}

TEST(FxVibeTest, ThrobsWithTheDrySignalInIt) {
  auto fx = FxEngine::create(FxKind::Vibe);
  Stereo audio = sine(1000, 0.3f, 48000 * 4);
  run(*fx, audio, with(FxKind::Vibe, {{"depth", 100.0f}}));
  EXPECT_GT(swingDb(envelope(audio.left), 1000), 10.0);
}

TEST(FxRotaryTest, HornAndDrumTurnAtTheirOwnSpeeds) {
  const auto rate = [](float speed, double hz) {
    auto fx = FxEngine::create(FxKind::Rotary);
    Stereo audio = sine(hz, 0.2f, 48000 * 12);
    run(*fx, audio, with(FxKind::Rotary, {{"speed", speed}, {"drive", 0.0f}}));
    const auto bend = pitch(audio.left, hz);
    return swingRate(bend, 1000, bend.size());
  };
  EXPECT_NEAR(rate(0.0f, 4000), 0.8, 0.02);
  EXPECT_NEAR(rate(1.0f, 4000), 6.7, 0.07);
  EXPECT_NEAR(rate(0.0f, 250), 0.67, 0.02);
  EXPECT_NEAR(rate(1.0f, 250), 5.7, 0.06);
}

TEST(FxRotaryTest, TheHornSpinsUpLongBeforeTheDrum) {
  const auto rateSoonAfter = [](double hz) {
    auto fx = FxEngine::create(FxKind::Rotary);
    Stereo audio = sine(hz, 0.2f, 48000 * 6);
    FxValues v = with(FxKind::Rotary, {{"drive", 0.0f}});
    for (int start = 0; start < audio.size(); start += 64) {
      v[0] = start < 96000 ? 0.0f : 1.0f;
      float* channels[2]{audio.left.data() + start, audio.right.data() + start};
      fx->process(channels, 2, 64, v);
    }
    return swingRate(pitch(audio.left, hz), 3000, 4000);  // the second second after the switch
  };
  EXPECT_GT(rateSoonAfter(4000), 0.9 * 6.7);
  EXPECT_LT(rateSoonAfter(250), 0.75 * 5.7);
  EXPECT_GT(rateSoonAfter(250), 0.35 * 5.7);
}

TEST(FxRotaryTest, BendsPitchAndLevelAndSpreadsTheSides) {
  auto fx = FxEngine::create(FxKind::Rotary);
  Stereo audio = sine(4000, 0.2f, 96000);
  run(*fx, audio, with(FxKind::Rotary, {{"speed", 1.0f}, {"drive", 0.0f}}));
  const auto bend = pitch(audio.left, 4000);
  // A mouth on an 18 cm arm at 6.7 turns a second moves at 7.6 m/s: 2.2%.
  EXPECT_NEAR(cents(*std::max_element(bend.begin() + 500, bend.end()) / 4000.0), 38.0, 6.0);
  EXPECT_GT(swingDb(envelope(audio.left), 500), 6.0);
  std::vector<float> side(audio.left.size());
  for (size_t i = 0; i < side.size(); ++i)
    side[i] = audio.left[i] - audio.right[i];
  EXPECT_GT(rms(side, 48000, 96000), 0.3 * rms(audio.left, 48000, 96000));
}

// How well a stretch matches itself `lag` samples earlier: 1 is a repeat.
double likeness(const std::vector<float>& x, size_t from, size_t count, size_t lag) {
  double product = 0.0, energy = 0.0;
  for (size_t i = from; i < from + count; ++i) {
    product += static_cast<double>(x[i]) * x[i - lag];
    energy += juce::square<double>(x[i]) + juce::square<double>(x[i - lag]);
  }
  return 2.0 * product / energy;
}

FxValues octaves(float sub1, float sub2, float up) {
  return with(FxKind::Octaver, {{"sub1", sub1}, {"sub2", sub2}, {"up", up}});
}

TEST(FxOctaverTest, EveryVoiceLandsExactlyOnItsOctave) {
  const std::array<std::pair<FxValues, double>, 3> voices{
      {{octaves(50, 0, 0), 0.5}, {octaves(0, 50, 0), 0.25}, {octaves(0, 0, 50), 2.0}}};
  for (const double hz : {32.0, 80.0, 112.0, 440.0, 1000.0}) {
    for (const auto& [values, ratio] : voices) {
      auto fx = FxEngine::create(FxKind::Octaver);
      Stereo audio = sine(hz, 0.3f, 48000 * 4);
      run(*fx, audio, values);
      // Three seconds at once: a third of a hertz off would already cancel.
      double re = 0.0, im = 0.0;
      for (int i = 0; i < 144000; ++i) {
        const double phase = juce::MathConstants<double>::twoPi * hz * ratio * i / kRate;
        re += audio.left[static_cast<size_t>(48000 + i)] * std::cos(phase);
        im += audio.left[static_cast<size_t>(48000 + i)] * std::sin(phase);
      }
      const double level = 2.0 * std::hypot(re, im) / 144000;
      EXPECT_NEAR(db(level / 0.3), 0.0, 1.5) << hz << " x " << ratio;
      const double total = rms(audio.left, 48000, 192000);
      EXPECT_LT(total * total - 0.5 * level * level, 1.0e-3 * total * total) << hz << " x " << ratio;
    }
  }
}

TEST(FxOctaverTest, FollowsPluckedStringsFromLowBUp) {
  for (const double hz : {30.87, 41.2, 55.0, 82.41, 110.0, 196.0, 329.63, 659.26}) {
    auto fx = FxEngine::create(FxKind::Octaver);
    Stereo audio = pluck(hz, 0.3f, 72000);
    const auto firstAt = [](const std::vector<float>& x) {
      const float quarter = 0.25f * peak(x);
      return std::find_if(x.begin(), x.end(), [&](float v) { return std::abs(v) > quarter; }) - x.begin();
    };
    const auto played = firstAt(audio.left);
    run(*fx, audio, octaves(50, 0, 0));
    EXPECT_LT(firstAt(audio.left) - played, 480) << hz;  // speaks within 10 ms
    // Repeats every two periods of the string, and not every one.
    const double period = kRate / hz;
    const auto twice = static_cast<size_t>(std::lround(2.0 * period));
    const auto once = static_cast<size_t>(std::lround(period));
    for (const size_t from : {9600u, 28800u, 52800u}) {
      EXPECT_GT(likeness(audio.left, from, 9600, twice), 0.93) << hz << " at " << from;
      EXPECT_LT(likeness(audio.left, from, 9600, once), 0.8) << hz << " at " << from;
    }
  }
}

TEST(FxOctaverTest, FallsSilentWhenItLosesTheNote) {
  const Stereo note = pluck(110.0, 0.3f, 24000);
  const Stereo hiss = noise(0.1f, 96000);
  const auto chord = [](size_t i) {
    return 0.07f * static_cast<float>(std::sin(0.01440 * static_cast<double>(i)) +
                                      std::sin(0.01815 * static_cast<double>(i)) +
                                      std::sin(0.02283 * static_cast<double>(i)));
  };
  for (const bool noisy : {true, false}) {
    auto fx = FxEngine::create(FxKind::Octaver);
    Stereo audio(120000);
    for (size_t i = 0; i < audio.left.size(); ++i) {
      const float x = i < 24000 ? note.left[i] : noisy ? hiss.left[i - 24000] : chord(i);
      audio.left[i] = audio.right[i] = x;
    }
    run(*fx, audio, octaves(50, 50, 50));
    EXPECT_GT(rms(audio.left, 19200, 24000), 0.01);
    // Gone within 150 ms, and not one flicker after that.
    EXPECT_LT(peak({audio.left.begin() + 31200, audio.left.end()}), 1.0e-6f) << noisy;
  }
}

FxValues tape(float time, float repeats, float wear, float tone) {
  return with(FxKind::TapeEcho,
              {{"time", time}, {"repeats", repeats}, {"wear", wear}, {"tone", tone}});
}

TEST(FxTapeEchoTest, EchoesLandOnTheSample) {
  for (const int ms : {40, 350, 1200}) {
    auto fx = FxEngine::create(FxKind::TapeEcho);
    Stereo audio(ms * 48 * 5 / 2);
    audio.left[0] = audio.right[0] = 0.5f;
    run(*fx, audio, tape(static_cast<float>(ms), 60.0f, 0.0f, 10000.0f));
    for (const int echo : {1, 2}) {
      const auto from = audio.left.begin() + ms * 48 * echo - ms * 24;
      const auto top = std::max_element(from, from + ms * 48, [](float a, float b) {
        return std::abs(a) < std::abs(b);
      });
      EXPECT_EQ(top - audio.left.begin(), ms * 48 * echo) << ms << " ms, echo " << echo;
    }
  }
}

TEST(FxTapeEchoTest, EveryRepeatIsDarkerThanTheLast) {
  // What the third echo has kept of the first, in dB.
  const auto kept = [](double hz) {
    auto fx = FxEngine::create(FxKind::TapeEcho);
    Stereo audio = sine(hz, 0.1f, 72000);
    std::fill(audio.left.begin() + 9600, audio.left.end(), 0.0f);
    std::fill(audio.right.begin() + 9600, audio.right.end(), 0.0f);
    run(*fx, audio, tape(400.0f, 80.0f, 0.0f, 3000.0f));
    return db(rms(audio.left, 19200 * 3 + 2400, 19200 * 3 + 9600) /
              rms(audio.left, 19200 + 2400, 19200 + 9600));
  };
  EXPECT_NEAR(kept(400), 2.0 * db(0.8), 1.0);
  EXPECT_LT(kept(3000), kept(400) - 5.0);
}

TEST(FxTapeEchoTest, WearMakesTheTapeWander) {
  const auto wander = [](float wear) {
    auto fx = FxEngine::create(FxKind::TapeEcho);
    Stereo audio = sine(1000, 0.2f, 48000 * 8);
    run(*fx, audio, tape(300.0f, 0.0f, wear, 10000.0f));
    const auto curve = pitch(audio.left, 1000);
    const auto [low, high] = std::minmax_element(curve.begin() + 1000, curve.end());
    return std::pair(cents(*low / 1000), cents(*high / 1000));
  };
  EXPECT_NEAR(wander(0.0f).second - wander(0.0f).first, 0.0, 0.01);
  const auto [flat, sharp] = wander(100.0f);
  EXPECT_NEAR(sharp, 30.0, 8.0);
  EXPECT_NEAR(flat, -30.0, 8.0);
}

TEST(FxTapeEchoTest, ChangingTimeBendsWithoutAClick) {
  auto fx = FxEngine::create(FxKind::TapeEcho);
  Stereo audio = sine(200, 0.3f, 96000);
  for (int start = 0; start < audio.size(); start += 64) {
    float* channels[2]{audio.left.data() + start, audio.right.data() + start};
    fx->process(channels, 2, 64, tape(start < 48000 ? 300.0f : 517.0f, 0.0f, 0.0f, 10000.0f));
  }
  // 200 Hz at 0.3 moves at most 0.0079 per sample, and here only slows down.
  float step = 0.0f;
  for (size_t i = 30000; i < audio.left.size(); ++i)
    step = std::max(step, std::abs(audio.left[i] - audio.left[i - 1]));
  EXPECT_LT(step, 0.0085f);
  // It is still bending 50 ms later, an octave down at most, and then settles.
  const auto curve = pitch(audio.left, 250);
  EXPECT_LT(*std::min_element(curve.begin() + 1050, curve.begin() + 1300), 150.0);
  EXPECT_NEAR(rms(audio.left, 86400, 96000), 0.3 / std::sqrt(2.0), 0.02);
}

TEST(FxTapeEchoTest, SustainsItselfAtFullRepeatsAndStaysBounded) {
  for (const float wear : {0.0f, 100.0f}) {
    for (const float tone : {1000.0f, 10000.0f}) {
      auto fx = FxEngine::create(FxKind::TapeEcho);
      Stereo audio = pluck(110.0, 0.3f, 48000 * 60);
      std::fill(audio.left.begin() + 24000, audio.left.end(), 0.0f);
      std::fill(audio.right.begin() + 24000, audio.right.end(), 0.0f);
      run(*fx, audio, tape(300.0f, 110.0f, wear, tone));
      EXPECT_GT(rms(audio.left, 48000 * 50, 48000 * 60), 0.05) << wear << " " << tone;
      EXPECT_LT(peak(audio.left), 1.0f) << wear << " " << tone;
    }
  }
}

// Fall in dB between a quarter and three quarters of the decay time, after a
// burst of noise. 30 when the knob tells the truth.
double halfTheDecay(FxKind kind, const FxValues& v, float seconds) {
  auto fx = FxEngine::create(kind);
  Stereo audio(static_cast<int>(kRate * (seconds + 1.0f)));
  const Stereo burst = noise(0.3f, 4800);
  std::copy(burst.left.begin(), burst.left.end(), audio.left.begin());
  std::copy(burst.right.begin(), burst.right.end(), audio.right.begin());
  run(*fx, audio, v);
  const auto at = [&](float fraction) {
    const int centre = 4800 + static_cast<int>(kRate * seconds * fraction);
    return db(rms(audio.left, centre - 2400, centre + 2400));
  };
  return at(0.25f) - at(0.75f);
}

TEST(FxSpringTest, DecayTimeIsHonest) {
  for (const float seconds : {0.8f, 2.2f, 6.0f})
    EXPECT_NEAR(halfTheDecay(FxKind::Spring,
                             with(FxKind::Spring, {{"decay", seconds}, {"tone", 10.0f}}), seconds),
                30.0, 6.0)
        << seconds;
}

// What makes it a spring and not a room: the first reflection comes back
// smeared, the top of the band well after the rest.
TEST(FxSpringTest, HighsTravelSlowerThanLows) {
  const auto arrival = [](double hz) {
    auto fx = FxEngine::create(FxKind::Spring);
    Stereo audio = sine(hz, 0.1f, 9600);
    for (size_t i = 0; i < audio.left.size(); ++i) {
      const float w = i < 480 ? 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi *
                                                       static_cast<float>(i) / 480.0f)
                              : 0.0f;
      audio.left[i] = audio.right[i] *= w;
    }
    run(*fx, audio, with(FxKind::Spring, {{"dwell", 0.0f}, {"tone", 10.0f}}));
    const auto curve = envelope(audio.left);
    const double top = *std::max_element(curve.begin(), curve.begin() + 80);
    return std::find_if(curve.begin(), curve.end(), [&](double x) { return x > 0.25 * top; }) -
           curve.begin();
  };
  EXPECT_GE(arrival(500), 30);  // ms
  EXPECT_LE(arrival(500), 45);
  EXPECT_GE(arrival(4200), arrival(500) + 6);
}

TEST(FxSpringTest, DwellDrivesTheSpringHarderNotLouder) {
  // Over many notes, as each one meets the springs' resonances differently.
  const auto level = [](float dwell, float amplitude) {
    double sum = 0.0;
    for (double hz = 500; hz < 900; hz += 40)
      sum += std::pow(10.0, 0.1 * gainAt(FxKind::Spring,
                                         with(FxKind::Spring, {{"dwell", dwell}, {"tone", 10.0f}}),
                                         hz, amplitude));
    return 10.0 * std::log10(sum / 10.0);
  };
  EXPECT_GT(level(0.0f, 0.1f) - level(0.0f, 0.02f), -1.0);   // clean
  EXPECT_LT(level(10.0f, 0.1f) - level(10.0f, 0.02f), -5.0);  // squashed
  EXPECT_NEAR(level(10.0f, 0.1f), level(0.0f, 0.1f), 3.0);
}

FxValues shimmering(float decay, float amount, float interval, float damping = 5500.0f) {
  return with(
      FxKind::Shimmer,
      {{"decay", decay}, {"shimmer", amount}, {"interval", interval}, {"damping", damping}});
}

TEST(FxShimmerTest, DecayTimeIsHonestHoweverMuchIsShifted) {
  for (const float seconds : {1.0f, 4.0f, 8.0f})
    for (const float interval : {-12.0f, 7.0f, 12.0f})
      for (const float amount : {0.0f, 45.0f, 100.0f})
        EXPECT_NEAR(halfTheDecay(FxKind::Shimmer, shimmering(seconds, amount, interval, 16000.0f),
                                 seconds),
                    30.0, 6.0)
            << seconds << " s, " << amount << " % at " << interval;
}

TEST(FxShimmerTest, TheTailClimbsByTheInterval) {
  for (const float interval : {-12.0f, 7.0f, 12.0f}) {
    const double shifted = 440.0 * std::exp2(interval / 12.0);
    // Level at the shifted note against the note itself, half a second on.
    const auto climbed = [&](float amount) {
      auto fx = FxEngine::create(FxKind::Shimmer);
      Stereo audio = sine(440, 0.3f, 48000 + kFftSize);
      for (size_t i = 0; i < audio.left.size(); ++i) {  // in and out softly, or the edges splash
        const float phase = std::min(1.0f, static_cast<float>(i) / 24000.0f);
        audio.right[i] = audio.left[i] *=
            0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * phase);
      }
      run(*fx, audio, shimmering(4.0f, amount, interval));
      const auto bins = spectrum(audio.left);
      return db(loudest(bins, shifted * 0.95, shifted * 1.05) / loudest(bins, 418, 462));
    };
    EXPECT_LT(climbed(0.0f), -40.0) << interval;
    EXPECT_GT(climbed(60.0f), -10.0) << interval;
  }
}

TEST(FxShimmerTest, IntervalSnapsToAMusicalOne) {
  const FxSpec& spec = fxSpec(FxKind::Shimmer);
  const int interval = spec.indexOf("interval");
  for (const auto& [asked, given] : std::initializer_list<std::pair<float, float>>{
           {-20.0f, -12.0f}, {-6.0f, -12.0f}, {0.0f, 7.0f}, {8.9f, 7.0f}, {10.0f, 12.0f}, {99.0f, 12.0f}})
    EXPECT_EQ(spec.sanitize(interval, asked), given) << asked;
}

TEST(FxShimmerTest, StaysBoundedForAsLongAsItIsFed) {
  for (const float interval : {-12.0f, 7.0f, 12.0f}) {
    for (const float amount : {50.0f, 100.0f}) {
      auto fx = FxEngine::create(FxKind::Shimmer);
      Stereo audio = noise(1.0f, 48000 * 40);
      run(*fx, audio, shimmering(8.0f, amount, interval, 16000.0f));
      const double early = rms(audio.left, 48000 * 12, 48000 * 24);
      EXPECT_LT(db(rms(audio.left, 48000 * 28, 48000 * 40) / early), 1.0)
          << amount << " % at " << interval;
      EXPECT_LT(peak(audio.left), 8.0f) << amount << " % at " << interval;
    }
  }
}

// The loop may never have more than unity gain at a frequency that is not
// moved on, or a held note would slowly wake up a tone of its own.
TEST(FxShimmerTest, AHeldNoteWakesNothingElse) {
  for (const float interval : {7.0f, 12.0f}) {
    auto fx = FxEngine::create(FxKind::Shimmer);
    Stereo audio = sine(5000, 0.5f, 48000 * 30);
    run(*fx, audio, shimmering(8.0f, 100.0f, interval, 16000.0f));
    const auto bins = spectrum(audio.left);
    EXPECT_LT(db(loudest(bins, 20, 4500) / loudest(bins, 4990, 5010)), -50.0) << interval;
  }
}

TEST(FxShimmerTest, ShiftingUpDoesNotFoldBackDown) {
  for (const float interval : {7.0f, 12.0f}) {
    for (const double hz : {5000.0, 15000.0}) {
      auto fx = FxEngine::create(FxKind::Shimmer);
      Stereo audio = sine(hz, 0.5f, 48000 * 2 + kFftSize);
      run(*fx, audio, shimmering(0.5f, 100.0f, interval, 16000.0f));  // the attack dies in time
      const auto bins = spectrum(audio.left);
      const double note = loudest(bins, hz - 10, hz + 10);
      EXPECT_LT(db(loudest(bins, 20, 0.9 * hz) / note), -50.0) << hz << " at " << interval;
      if (hz > 12000.0)
        EXPECT_LT(db(loudest(bins, 1.05 * hz, 20000) / note), -50.0) << hz << " at " << interval;
    }
  }
}

// Harmonics of 5 kHz that fold back must stay far below the note itself.
TEST(FxClippingTest, KeepsAliasingDown) {
  for (const FxKind kind : {FxKind::Overdrive, FxKind::Distortion}) {
    auto fx = FxEngine::create(kind);
    Stereo audio = sine(5000, 0.5f, 96000);
    run(*fx, audio, with(kind, {{"drive", 8.0f}, {"tone", 10.0f}}));
    const double note = toneLevel(audio.left, 5000);
    EXPECT_GT(note, 0.01) << fxSpec(kind).id;
    // Where the 35th to 41st harmonics land after folding at the 4x rate.
    // 5 kHz has no true harmonic at any of them.
    for (const double alias : {13000.0, 3000.0, 7000.0, 17000.0})
      EXPECT_LT(db(toneLevel(audio.left, alias) / note), -50.0) << fxSpec(kind).id << " " << alias;
  }
}

TEST(FxClippingTest, DriveAddsHarmonics) {
  for (const FxKind kind : {FxKind::Overdrive, FxKind::Distortion}) {
    const auto third = [&](float drive) {
      auto fx = FxEngine::create(kind);
      Stereo audio = sine(1000, 0.05f, 96000);
      run(*fx, audio, with(kind, {{"drive", drive}, {"tone", 10.0f}}));
      return db(toneLevel(audio.left, 3000) / toneLevel(audio.left, 1000));
    };
    EXPECT_GT(third(10.0f), third(0.0f) + 6.0) << fxSpec(kind).id;
  }
}

TEST(FxWahTest, PedalMovesThePeak) {
  const auto level = [](float pedal, double hz) {
    auto fx = FxEngine::create(FxKind::Wah);
    Stereo audio = sine(hz, 0.1f, 96000);
    run(*fx, audio, with(FxKind::Wah, {{"position", pedal}, {"resonance", 6.0f}}));
    return toneLevel(audio.left, hz) / 0.1;
  };
  EXPECT_NEAR(level(0.0f, 350), 2.0, 0.1);
  EXPECT_NEAR(level(100.0f, 2275), 2.0, 0.1);
  EXPECT_LT(level(0.0f, 2275), 0.2);
  EXPECT_LT(level(100.0f, 350), 0.2);
}

TEST(FxWahTest, AutoOpensOnLoudNotes) {
  const auto brightness = [](float amplitude) {
    auto fx = FxEngine::create(FxKind::Wah);
    Stereo audio = sine(2000, amplitude, 96000);
    run(*fx, audio, with(FxKind::Wah, {{"position", 0.0f}, {"sensitivity", 100.0f}}));
    return toneLevel(audio.left, 2000) / amplitude;
  };
  EXPECT_GT(brightness(0.4f), 4.0 * brightness(0.005f));
}

TEST(FxDelayTest, EchoesLandOnTime) {
  auto fx = FxEngine::create(FxKind::Delay);
  Stereo audio(96000);
  audio.left[0] = audio.right[0] = 1.0f;
  run(*fx, audio,
      with(FxKind::Delay, {{"time", 250.0f}, {"feedback", 50.0f}, {"tone", 14000.0f}}));
  EXPECT_NEAR(audio.left[12000], 1.0f, 1.0e-4f);
  EXPECT_LT(peak({audio.left.begin(), audio.left.begin() + 12000}), 1.0e-6f);
  const double first = rms(audio.left, 11900, 12500), second = rms(audio.left, 23900, 24500);
  EXPECT_LT(second, 0.6 * first);
  EXPECT_GT(second, 0.2 * first);
}

TEST(FxDelayTest, PingPongAlternatesSides) {
  auto fx = FxEngine::create(FxKind::Delay);
  Stereo audio(48000);
  audio.left[0] = audio.right[0] = 1.0f;
  run(*fx, audio,
      with(FxKind::Delay, {{"time", 250.0f}, {"feedback", 60.0f}, {"pingpong", 1.0f}}));
  EXPECT_GT(rms(audio.left, 11900, 12500), 10.0 * rms(audio.right, 11900, 12500));
  EXPECT_GT(rms(audio.right, 23900, 24500), 10.0 * rms(audio.left, 23900, 24500));
}

TEST(FxDelayTest, ChangingTimeDoesNotClick) {
  auto fx = FxEngine::create(FxKind::Delay);
  FxValues v = with(FxKind::Delay, {{"time", 300.0f}, {"feedback", 0.0f}});
  Stereo audio = sine(200, 0.5f, 96000);
  for (int start = 0; start < audio.size(); start += 64) {
    v[0] = start < 48000 ? 300.0f : 517.0f;
    float* channels[2]{audio.left.data() + start, audio.right.data() + start};
    fx->process(channels, 2, 64, v);
  }
  // A 200 Hz sine at 0.5 moves at most 0.0131 per sample.
  float step = 0.0f;
  for (size_t i = 30000; i < audio.left.size(); ++i)
    step = std::max(step, std::abs(audio.left[i] - audio.left[i - 1]));
  EXPECT_LT(step, 0.016f);
}

TEST(FxReverbTest, DecayTimeIsHonest) {
  for (const float seconds : {1.0f, 3.0f}) {
    auto fx = FxEngine::create(FxKind::Reverb);
    Stereo audio(static_cast<int>(kRate * (seconds + 1.0f)));
    const Stereo burst = noise(0.5f, 4800);
    std::copy(burst.left.begin(), burst.left.end(), audio.left.begin());
    std::copy(burst.right.begin(), burst.right.end(), audio.right.begin());
    run(*fx, audio,
        with(FxKind::Reverb, {{"decay", seconds}, {"damping", 16000.0f}, {"predelay", 0.0f}, {"lowcut", 20.0f}}));
    // Fall between a quarter and three quarters of the decay time: 30 dB.
    const auto at = [&](float fraction) {
      const int centre = 4800 + static_cast<int>(kRate * seconds * fraction);
      return db(rms(audio.left, centre - 2400, centre + 2400));
    };
    EXPECT_NEAR(at(0.25f) - at(0.75f), 30.0, 6.0) << seconds << " s";
  }
}

TEST(FxReverbTest, LoudnessHoldsAcrossDecayTimes) {
  const auto level = [](float seconds) {
    auto fx = FxEngine::create(FxKind::Reverb);
    Stereo audio = noise(0.3f, 48000 * 10);
    run(*fx, audio, with(FxKind::Reverb, {{"decay", seconds}}));
    return db(rms(audio.left, 48000 * 8, 48000 * 10));
  };
  const double shortTail = level(0.8f), longTail = level(8.0f);
  EXPECT_NEAR(shortTail, longTail, 4.0);
  EXPECT_LT(longTail, db(0.3 / std::sqrt(3.0)) + 3.0);  // no hotter than the dry signal
}

TEST(FxModulationTest, ChorusWidensAndWidthZeroStaysMono) {
  for (const float width : {0.0f, 100.0f}) {
    auto fx = FxEngine::create(FxKind::Chorus);
    Stereo audio = sine(440, 0.3f, 96000);
    run(*fx, audio, with(FxKind::Chorus, {{"width", width}, {"depth", 80.0f}}));
    std::vector<float> side(audio.left.size());
    for (size_t i = 0; i < side.size(); ++i)
      side[i] = audio.left[i] - audio.right[i];
    if (width > 0.0f)
      EXPECT_GT(rms(side, 48000, 96000), 0.02);
    else
      EXPECT_LT(peak(side), 1.0e-6f);
  }
}
