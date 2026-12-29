#include <gtest/gtest.h>

#include "Signals.h"
#include "studio/analysis/PhaseAlign.h"

using namespace signals;
using namespace resoniq;

namespace {
// A microphone some way off: a decaying, band-limited burst that peaks at
// `at` samples, exact for fractions of a sample too.
Samples microphone(double at, double gain, double rate, double hz = 600.0) {
  Samples x(static_cast<std::size_t>(rate * 0.1));
  for (std::size_t i = 0; i < x.size(); ++i) {
    const double t = (static_cast<double>(i) - at) / rate, w = t * hz * 2.0;
    x[i] = static_cast<float>(gain * std::exp(-w * w) * std::cos(juce::MathConstants<double>::twoPi * hz * t));
  }
  return x;
}
PhaseAlignment align(const Samples& a, const Samples& b, double rate) {
  return alignPhase(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), rate);
}
}  // namespace

TEST(PhaseAlign, FindsAKnownDelayAndPolarity) {
  for (const double rate : kRates)
    for (const double delay : {-40.37, -3.5, 0.0, 0.25, 17.0, 101.8})
      for (const double gain : {1.0, -0.6}) {
        const auto r = align(microphone(1000.0, 1.0, rate), microphone(1000.0 + delay, gain, rate), rate);
        ASSERT_TRUE(r.valid) << r.problem;
        EXPECT_NEAR(r.delaySamples, -delay, 0.02) << rate;
        EXPECT_EQ(r.invert, gain < 0.0) << delay << " at " << rate;
        EXPECT_NEAR(r.lowMidAfterDb, 0.0f, 0.01f);
        EXPECT_GT(r.agreement, 0.99f);
        EXPECT_LT(r.combAfterDb, 0.5f);
        EXPECT_TRUE(r.warning.isEmpty()) << r.warning;
        if (delay == 0.0 && gain < 0.0) EXPECT_LT(r.lowMidBeforeDb, -10.0f);
      }
}

TEST(PhaseAlign, ReportsTheCombBeforeAndAfter) {
  const double rate = 48000.0;
  // One dip where 1 ms is half a period: 500 Hz, and every kHz above
  auto a = noise(0.1, rate, 1.0);
  const auto b = join(silence(rate, 0.001), a);
  const auto r = align(a, b, rate);
  EXPECT_NEAR(r.delaySamples, -48.0, 0.05);
  EXPECT_GT(r.combBeforeDb, 15.0f);
  EXPECT_LT(r.combAfterDb, 1.0f);
  EXPECT_GT(r.lowMidAfterDb, r.lowMidBeforeDb + 1.0f);
}

TEST(PhaseAlign, AHeldNoteGetsTheSmallestMove) {
  const auto a = sine(440.0, 0.5, 48000.0, 1.0), b = sine(440.0, 0.5, 48000.0, 1.0, -0.8);  // 13.9 samples late
  const auto r = align(a, b, 48000.0);
  EXPECT_NEAR(r.delaySamples, -13.89, 0.1);
  EXPECT_FALSE(r.invert);
}

// What is left after aligning must not depend on the polarity it came in.
TEST(PhaseAlign, CombDepthSurvivesAnInvertedMicrophone) {
  const double rate = 48000.0;
  const auto a = noise(0.1, rate, 1.0);
  auto reflected = a;  // a strong early reflection no delay can undo
  for (std::size_t i = 72; i < reflected.size(); ++i) reflected[i] += 0.7f * a[i - 72];
  const auto plain = align(a, reflected, rate), inverted = align(a, reflected * -1.0, rate);
  EXPECT_FALSE(plain.invert);
  EXPECT_TRUE(inverted.invert);
  EXPECT_GT(plain.combAfterDb, 0.5f);
  EXPECT_NEAR(inverted.combAfterDb, plain.combAfterDb, 0.01f);
  EXPECT_NEAR(inverted.lowMidAfterDb, plain.lowMidAfterDb, 0.01f);
}

TEST(PhaseAlign, ApplyingItBringsThemTogether) {
  const auto a = microphone(1000.0, 1.0, 48000.0), b = microphone(1012.6, -1.0, 48000.0);
  const auto moved = applyAlignment(b, align(a, b, 48000.0));
  ASSERT_EQ(moved.size(), b.size());
  float worst = 0.0f;
  for (std::size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::isfinite(moved[i]) ? std::abs(moved[i] - a[i]) : 1.0f);
  EXPECT_LT(worst, 0.005f);
}

TEST(PhaseAlign, LinesUpAWholeSetOfMicrophones) {
  const double rate = 48000.0;
  const std::vector<Samples> mics{microphone(500.0, 1.0, rate), microphone(530.0, -0.7, rate), microphone(488.4, 0.5, rate)};
  const auto all = alignPhase(mics, rate);
  ASSERT_EQ(all.size(), 3u);
  EXPECT_EQ(all[0].delaySamples, 0.0);
  EXPECT_NEAR(all[1].delaySamples, -30.0, 0.05);
  EXPECT_TRUE(all[1].invert);
  EXPECT_NEAR(all[2].delaySamples, 11.6, 0.05);
  EXPECT_FALSE(all[2].invert);
}

TEST(PhaseAlign, WarnsWhenNothingHelps) {
  const auto r = align(noise(0.1, 48000.0, 1.0, 1), noise(0.1, 48000.0, 1.0, 2), 48000.0);
  ASSERT_TRUE(r.valid);
  EXPECT_LT(r.agreement, 0.4f);
  EXPECT_TRUE(r.warning.contains("little in common"));
}

TEST(PhaseAlign, SaysWhenThereIsNotEnoughSignal) {
  const auto good = microphone(500.0, 1.0, 48000.0);
  for (const auto& poor : {Samples{}, Samples(10, 1.0f), silence(48000.0, 0.1), Samples(4800, std::nanf("")), sine(15000.0, 0.5, 48000.0, 0.1) * 1e-9})
    for (const auto& r : {align(good, poor, 48000.0), align(poor, good, 48000.0)}) {
      EXPECT_FALSE(r.valid);
      EXPECT_TRUE(r.problem.isNotEmpty());
      EXPECT_EQ(r.delaySamples, 0.0);
    }
}
