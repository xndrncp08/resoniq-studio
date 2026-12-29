#include <gtest/gtest.h>

#include "RealtimeGuard.h"
#include "Signals.h"
#include "studio/analysis/Loudness.h"

using namespace signals;
using resoniq::LoudnessMeter;
using resoniq::TruePeak;

namespace {
LoudnessMeter measure(const Samples& left, const Samples* right, double rate) {
  LoudnessMeter meter;
  meter.prepare(rate);
  const float* in[]{left.data(), right ? right->data() : nullptr};
  meter.process(in, right ? 2 : 1, static_cast<int>(left.size()));
  return meter;
}
}  // namespace

TEST(Loudness, FullScaleSineOnOneChannelReadsMinus3Point01) {
  for (const double rate : kRates) {
    const auto meter = measure(sine(997.0, 1.0, rate, 4.0), nullptr, rate);
    EXPECT_NEAR(*meter.momentary(), -3.01f, 0.02f) << rate;
    EXPECT_NEAR(*meter.shortTerm(), -3.01f, 0.02f) << rate;
    EXPECT_NEAR(*meter.integrated(), -3.01f, 0.02f) << rate;
  }
}

TEST(Loudness, TwoChannelsAddThreeLu) {
  const auto x = sine(997.0, 0.1, 48000.0, 1.0);
  EXPECT_NEAR(*measure(x, &x, 48000.0).momentary(), -20.0f, 0.02f);
}

// EBU Tech 3341 cases 3 and 4: quiet passages must not drag the result down.
TEST(Loudness, GatesLeaveQuietPassagesOut) {
  const double rate = 48000.0;
  const auto tone = [&](double dbfs, double seconds) { return sine(1000.0, std::pow(10.0, dbfs / 20.0), rate, seconds); };
  const auto relative = join(join(tone(-36, 10), tone(-23, 60)), tone(-36, 10));
  EXPECT_NEAR(*measure(relative, &relative, rate).integrated(), -23.0f, 0.1f);
  const auto absolute = join(join(join(join(tone(-72, 10), tone(-36, 10)), tone(-23, 60)), tone(-36, 10)), tone(-72, 10));
  EXPECT_NEAR(*measure(absolute, &absolute, rate).integrated(), -23.0f, 0.1f);
}

TEST(Loudness, SilenceAndShortInputReadNothing) {
  const auto quiet = measure(silence(48000.0, 5.0), nullptr, 48000.0);
  EXPECT_FALSE(quiet.momentary() || quiet.shortTerm() || quiet.integrated());
  EXPECT_FALSE(measure(sine(997, 1, 48000, 0.3), nullptr, 48000.0).momentary());
  const auto dc = measure(Samples(48000 * 4, 0.5f), nullptr, 48000.0);
  EXPECT_FALSE(dc.momentary());
}

TEST(Loudness, SurvivesANaN) {
  auto x = sine(997.0, 1.0, 48000.0, 2.0);
  x[100] = std::nanf("");
  EXPECT_NEAR(*measure(x, nullptr, 48000.0).momentary(), -3.01f, 0.02f);
}

TEST(TruePeak, FindsThePeakBetweenSamples) {
  for (const double rate : kRates) {
    // A quarter of the sample rate, 45 degrees off: every sample is at -3 dB.
    const auto x = sine(rate / 4.0, 1.0, rate, 0.1, juce::MathConstants<double>::pi / 4.0);
    EXPECT_NEAR(*std::max_element(x.begin(), x.end()), 0.7071f, 0.001f);
    TruePeak peak;
    peak.process(x.data(), 100);  // the tone's hard start overshoots, as it should
    EXPECT_NEAR(20.0 * std::log10(peak.process(x.data() + 100, 1000)), 0.0, 0.1) << rate;
  }
}

TEST(Loudness, NeverTouchesTheHeapAndIgnoresTheBlockSize) {
  const auto x = noise(0.1, 48000.0, 1.0);
  for (const int block : kBlocks) {
    LoudnessMeter meter;
    TruePeak peak;
    meter.prepare(48000.0);
    float highest = 0.0f;
    {
      RealtimeGuard guard;
      for (int i = 0; i < 48000; i += block) {
        const float* in[]{x.data() + i};
        const int n = std::min(block, 48000 - i);
        meter.process(in, 1, n);
        highest = std::max(highest, peak.process(in[0], n));
      }
      EXPECT_EQ(guard.count(), 0) << block;
    }
    EXPECT_FLOAT_EQ(*meter.momentary(), *measure(x, nullptr, 48000.0).momentary()) << block;
    EXPECT_FLOAT_EQ(highest, TruePeak().process(x.data(), 48000)) << block;
  }
}
