#include <gtest/gtest.h>

#include "Signals.h"
#include "studio/analysis/CaptureFeatures.h"
#include "studio/analysis/EqModel.h"

using namespace signals;
using namespace resoniq;

namespace {
CaptureFeatures shape(double rate, const std::function<float(float)>& f) {
  return measureCapture([&](float* x, int n) { for (int i = 0; i < n; ++i) x[i] = f(x[i]); }, rate);
}

Samples impulseOf(const EqBands& eq, double rate) {
  Samples x = silence(rate, 0.2);
  x[0] = 1.0f;
  auto b = buffer(x);
  applyEq(eq, b, rate);
  return Samples(b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples());
}

EqBands cabinet() {
  auto eq = defaultEq();
  eq[0] = {EqBand::Type::lowCut, 90.0f, 0.0f, 0.71f};
  eq[1].gainDb = 4.0f;
  eq[4].gainDb = 5.0f;
  eq[5] = {EqBand::Type::highCut, 5000.0f, 0.0f, 0.71f};
  return eq;
}
}  // namespace

TEST(CaptureFeatures, AWireReadsFlatCleanAndSilent) {
  for (const double rate : kRates) {
    const auto f = shape(rate, [](float x) { return x; });
    ASSERT_TRUE(f.valid) << f.problem;
    for (int b = thirdAt(25.0); b <= thirdAt(16000.0); ++b)
      EXPECT_NEAR(f.responseDb[static_cast<std::size_t>(b)], 0.0f, 0.1f) << thirdHz(b) << " at " << rate;
    EXPECT_NEAR(f.tiltDbPerOctave, 0.0f, 0.02f);
    EXPECT_EQ(f.onsetDb, 0.0f);
    EXPECT_NEAR(f.compressionDb, 0.0f, 0.01f);
    EXPECT_NEAR(f.attackDb, 0.0f, 0.01f);
    EXPECT_LT(f.harmonicDb[0], -100.0f);
    EXPECT_EQ(f.noiseDb, -120.0f);
  }
}

TEST(CaptureFeatures, HarmonicsOfAKnownWaveshaper) {
  // y = x + 0.4 x^2 + 0.3 x^3 at -12 dBFS
  const double a = dbToGain(-12.0), h1 = a + 0.3 * 0.75 * a * a * a, h2 = 0.4 * a * a / 2.0, h3 = 0.3 * a * a * a / 4.0;
  for (const double rate : kRates) {
    const auto f = shape(rate, [](float x) { return x + 0.4f * x * x + 0.3f * x * x * x; });
    EXPECT_NEAR(f.harmonicDb[0], 20.0 * std::log10(h2 / h1), 0.05) << rate;
    EXPECT_NEAR(f.harmonicDb[1], 20.0 * std::log10(h3 / h1), 0.05) << rate;
    EXPECT_LT(f.harmonicDb[2], -90.0f);
  }
}

TEST(CaptureFeatures, OnsetFollowsTheDrive) {
  // The fundamental of tanh(g a sin t) has lost 1 dB at g a = 0.746, from
  // integrating it over a period.
  double drive = 0.0;
  for (double low = 0.1, high = 2.0; high - low > 1e-6;) {
    drive = 0.5 * (low + high);
    double sum = 0.0;
    for (int i = 0; i < 2000; ++i) {
      const double s = std::sin(juce::MathConstants<double>::twoPi * i / 2000.0);
      sum += std::tanh(drive * s) * s / 1000.0;
    }
    (gainToDb(sum / drive) > -1.0f ? low : high) = drive;
  }
  for (const double gainDb : {6.0, 20.0, 40.0}) {
    const auto f = shape(48000.0, [g = dbToGain(gainDb)](float x) { return std::tanh(g * x); });
    EXPECT_NEAR(f.onsetDb, gainToDb(drive) - gainDb, 0.5) << gainDb;
  }
  const auto clean = shape(48000.0, [](float x) { return std::tanh(2.0f * x); });
  const auto hot = shape(48000.0, [](float x) { return std::tanh(50.0f * x); });
  EXPECT_GT(hot.compressionDb, clean.compressionDb + 8.0f);
  EXPECT_GT(hot.attackDb, clean.attackDb + 3.0f);
  EXPECT_GT(clean.attackDb, 0.0f);
}

TEST(CaptureFeatures, ReadsAKnownResponseThroughTheProcessorAndFromTheIr) {
  for (const double rate : kRates) {
    const auto ir = impulseOf(cabinet(), rate);
    const auto direct = measureIr(ir.data(), static_cast<int>(ir.size()), rate);
    // With 3 ms of latency and some distortion on top of the same filters
    std::vector<float> delay(static_cast<std::size_t>(rate * 0.003));
    std::size_t at = 0;
    std::array<std::array<double, 2>, 6> z{};
    std::array<EqFilter, 6> filters;
    for (std::size_t i = 0; i < 6; ++i) filters[i] = EqFilter(cabinet()[i], rate);
    const auto swept = measureCapture([&](float* x, int n) {
      for (int i = 0; i < n; ++i) {
        double v = std::exchange(delay[at], x[i]);
        at = (at + 1) % delay.size();
        v += 0.2 * v * v;
        for (std::size_t b = 0; b < 6; ++b) {
          const double y = filters[b].b0 * v + z[b][0];
          z[b][0] = filters[b].b1 * v - filters[b].a1 * y + z[b][1];
          z[b][1] = filters[b].b2 * v - filters[b].a2 * y;
          v = y;
        }
        x[i] = static_cast<float>(v);
      }
    }, rate);
    ASSERT_TRUE(direct.valid && swept.valid);
    double level = 0.0;
    for (int b = thirdAt(100.0); b <= thirdAt(5000.0); ++b) level += eqGainDb(cabinet(), thirdHz(b), rate) / 18.0;
    for (int b = thirdAt(40.0); b <= thirdAt(10000.0); ++b) {
      const auto i = static_cast<std::size_t>(b);
      EXPECT_NEAR(direct.responseDb[i], eqGainDb(cabinet(), thirdHz(b), rate) - level, 0.4) << thirdHz(b) << " at " << rate;
      EXPECT_NEAR(swept.responseDb[i], direct.responseDb[i], 0.3) << thirdHz(b) << " at " << rate;
    }
    EXPECT_GT(direct.lowEdgeHz, 40.0f);
    EXPECT_LT(direct.lowEdgeHz, 70.0f);
    EXPECT_NEAR(swept.highEdgeHz / direct.highEdgeHz, 1.0f, 0.03f);
    EXPECT_NEAR(swept.centroidHz / direct.centroidHz, 1.0f, 0.03f);
    // The IR's own fields for what an IR cannot have
    EXPECT_EQ(direct.compressionDb, 0.0f);
    EXPECT_EQ(direct.harmonicDb[0], -120.0f);
  }
}

TEST(CaptureFeatures, TiltAndNoise) {
  // One pole far below the range falls 6 dB per octave.
  Samples ir(48000, 0.0f);
  float y = 1.0f;
  for (auto& x : ir) {
    x = y;
    y *= std::exp(-6.2832f * 20.0f / 48000.0f);
  }
  EXPECT_NEAR(measureIr(ir.data(), 48000, 48000.0).tiltDbPerOctave, -6.0f, 0.2f);
  std::mt19937 random(1);
  std::normal_distribution<float> hiss(0.0f, 0.001f);
  const auto f = shape(48000.0, [&](float x) { return x + hiss(random); });
  EXPECT_NEAR(f.noiseDb, -60.0f + 18.0f + 3.0f, 0.3f);
}

TEST(CaptureFeatures, SameCaptureSameNumbersInTheTimeItSays) {
  const auto amp = [](float x) { return std::tanh(8.0f * x + 0.2f) - std::tanh(0.2f); };
  EXPECT_EQ(shape(48000.0, amp).vector(), shape(48000.0, amp).vector());
  std::int64_t samples = 0;
  measureCapture([&](float*, int n) { samples += n; }, 48000.0);
  EXPECT_NEAR(static_cast<double>(samples) / 48000.0, kMeasureSeconds, 0.05);
}

TEST(CaptureFeatures, RefusesWhatCannotBeMeasured) {
  for (const auto& f : {shape(48000.0, [](float) { return 0.0f; }), shape(48000.0, [](float) { return 0.5f; }),
                        shape(48000.0, [](float) { return std::nanf(""); }), measureIr(nullptr, 0, 48000.0),
                        measureIr(Samples(20, 1.0f).data(), 20, 48000.0), measureIr(silence(48000, 1).data(), 48000, 48000.0),
                        measureIr(Samples(4800, std::nanf("")).data(), 4800, 48000.0)}) {
    EXPECT_FALSE(f.valid);
    EXPECT_TRUE(f.problem.isNotEmpty());
  }
}
