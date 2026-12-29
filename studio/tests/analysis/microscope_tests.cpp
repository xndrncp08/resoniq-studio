#include <gtest/gtest.h>

#include <thread>

#include "RealtimeGuard.h"
#include "Signals.h"
#include "studio/analysis/Microscope.h"

using namespace signals;
using resoniq::Microscope;

namespace {
void feed(Microscope& scope, const Samples& left, const Samples* right = nullptr, const Samples* reference = nullptr,
          int block = 512) {
  for (std::size_t i = 0; i < left.size(); i += static_cast<std::size_t>(block)) {
    const int n = std::min(block, static_cast<int>(left.size() - i));
    if (reference) {
      const float* in[]{reference->data() + i};
      scope.pushReference(in, 1, n);
    }
    const float* in[]{left.data() + i, right ? right->data() + i : nullptr};
    scope.push(in, right ? 2 : 1, n);
    scope.update();
  }
}

std::unique_ptr<Microscope> watch(double rate, const Samples& left, const Samples* right = nullptr,
                                  const Samples* reference = nullptr) {
  auto scope = std::make_unique<Microscope>();
  scope->prepare(rate);
  scope->setEnabled(true);
  feed(*scope, left, right, reference);
  return scope;
}

int binNear(double hz) { return static_cast<int>(std::lround(std::log(hz / 20.0) / std::log(1000.0) * (Microscope::kBins - 1))); }
}  // namespace

TEST(Microscope, ReadsASine) {
  for (const double rate : kRates) {
    const auto scope = watch(rate, sine(997.0, 0.5, rate, 4.0));
    const auto& r = scope->reading();
    ASSERT_TRUE(r.hasSignal) << rate;
    EXPECT_NEAR(*r.rmsDb, -9.03f, 0.02f);
    EXPECT_NEAR(*r.peakDb, -6.02f, 0.02f);
    EXPECT_NEAR(*r.truePeakDb, -6.02f, 0.1f);
    EXPECT_NEAR(*r.crestDb, 3.01f, 0.03f);
    EXPECT_NEAR(*r.momentaryLufs, -9.03f, 0.05f);
    EXPECT_NEAR(*r.shortTermLufs, -9.03f, 0.05f);
    EXPECT_NEAR(*r.integratedLufs, -9.03f, 0.05f);
    EXPECT_NEAR(*r.dynamicRangeDb, 0.0f, 0.1f);
    ASSERT_TRUE(r.harmonics);
    EXPECT_NEAR(r.harmonics->fundamentalHz, 997.0f, 0.1f) << rate;
    EXPECT_LT(*r.harmonics->thdPercent, 0.01f) << rate;
    EXPECT_NEAR(*std::max_element(r.spectrumDb.begin(), r.spectrumDb.end()), -6.02f, 0.15f) << rate;
    EXPECT_NEAR(static_cast<double>(std::max_element(r.spectrumDb.begin(), r.spectrumDb.end()) - r.spectrumDb.begin()),
                binNear(997.0), 1.0);
    EXPECT_LT(*r.noiseFloorDb, *r.peakDb - 70.0f);  // the window's own skirts set this limit
    EXPECT_FALSE(r.harmonics->oddEvenDb);  // a pure tone has neither
    EXPECT_FALSE(r.correlation);  // mono
  }
}

// A sine must read its own level wherever it lands between two FFT bins.
TEST(Microscope, SpectrumLevelDoesNotDependOnThePitch) {
  for (double hz = 1000.0; hz < 1010.0; hz += 1.3) {
    const auto scope = watch(48000.0, sine(hz, 1.0, 48000.0, 1.0));
    const auto& s = scope->reading().spectrumDb;
    EXPECT_NEAR(*std::max_element(s.begin(), s.end()), 0.0f, 0.15f) << hz;
  }
}

TEST(Microscope, FindsTheHarmonicsAWaveshaperMakes) {
  for (const double rate : kRates) {
    // y = x + 0.1 x^2 + 0.05 x^3 of a sine of 0.8
    const double a = 0.8, h1 = a + 0.05 * 0.75 * a * a * a, h2 = 0.1 * a * a / 2.0, h3 = 0.05 * a * a * a / 4.0;
    auto x = sine(220.0, a, rate, 2.0);
    for (auto& v : x) v = v + 0.1f * v * v + 0.05f * v * v * v;
    const auto scope = watch(rate, x);
    const auto& r = scope->reading();
    ASSERT_TRUE(r.harmonics) << rate;
    EXPECT_NEAR(r.harmonics->fundamentalHz, 220.0f, 0.05f);
    EXPECT_NEAR(r.harmonics->db[1], 20.0 * std::log10(h2 / h1), 0.15);
    EXPECT_NEAR(r.harmonics->db[2], 20.0 * std::log10(h3 / h1), 0.15);
    EXPECT_LT(r.harmonics->db[3], -90.0f);
    EXPECT_NEAR(*r.harmonics->thdPercent, 100.0 * std::hypot(h2, h3) / h1, 0.05);
    EXPECT_NEAR(*r.harmonics->oddEvenDb, 20.0 * std::log10(h3 / h2), 0.2);
    EXPECT_EQ(r.harmonics->count, 16);
    EXPECT_NEAR(r.dcOffset, 0.1 * a * a / 2.0, 0.001);
  }
}

TEST(Microscope, FindsLowStringsAndAWeakFundamental) {
  for (const double rate : kRates)
    for (const double hz : {30.87, 41.2, 82.41, 329.63, 1318.5}) {
      Samples x = silence(rate, 1.0);
      for (int n = 1; n <= 10; ++n) x = x + sine(hz * n, n == 1 ? 0.02 : 0.2 / n, rate, 1.0, n * 1.3);
      const auto scope = watch(rate, x);
      ASSERT_TRUE(scope->reading().harmonics) << hz << " at " << rate;
      EXPECT_NEAR(scope->reading().harmonics->fundamentalHz / hz, 1.0, 0.002) << hz << " at " << rate;
    }
}

// Two tones a fifth apart share a 500 Hz pitch that itself is not there.
TEST(Microscope, TwoTonesReadTheirOwnLevelsAndNoFalseDistortion) {
  for (const double rate : kRates) {
    const auto scope = watch(rate, sine(1000.0, 0.5, rate, 1.0) + sine(1500.0, 0.25, rate, 1.0));
    const auto& r = scope->reading();
    EXPECT_NEAR(*r.rmsDb, 10.0 * std::log10(0.125 + 0.03125), 0.02) << rate;
    const auto level = [&](double hz) {
      const auto b = r.spectrumDb.begin() + binNear(hz);
      return *std::max_element(b - 1, b + 2);
    };
    EXPECT_NEAR(level(1000.0), -6.02, 0.15);
    EXPECT_NEAR(level(1500.0), -12.04, 0.15);
    ASSERT_TRUE(r.harmonics);
    EXPECT_NEAR(r.harmonics->fundamentalHz, 500.0f, 0.1f);
    EXPECT_EQ(r.harmonics->count, 0);
    EXPECT_FALSE(r.harmonics->thdPercent || r.harmonics->oddEvenDb);
  }
}

TEST(Microscope, NoiseHasAFloorAndNoPitch) {
  for (const double rate : kRates) {
    const auto hiss = noise(0.01, rate, 3.0);  // -40 dBFS RMS
    const auto alone = watch(rate, hiss);
    EXPECT_NEAR(*alone->reading().noiseFloorDb, -40.0f, 0.7f) << rate;
    EXPECT_FALSE(alone->reading().harmonics);
    // The same hiss under a loud note
    const auto under = watch(rate, sine(220.0, 0.5, rate, 3.0) + sine(440.0, 0.2, rate, 3.0) + hiss);
    EXPECT_NEAR(*under->reading().noiseFloorDb, -40.0f, 1.0f) << rate;
  }
}

TEST(Microscope, MeasuresTheStereoPicture) {
  const double rate = 48000.0;
  const auto a = noise(0.1, rate, 2.0, 1), b = noise(0.1, rate, 2.0, 2);
  const auto read = [&](const Samples& l, const Samples& r) { return watch(rate, l, &r)->reading(); };
  const auto same = read(a, a), opposite = read(a, a * -1.0), unrelated = read(a, b), left = read(a, a * 0.5);
  EXPECT_NEAR(*same.correlation, 1.0f, 1e-3f);
  EXPECT_NEAR(*same.width, 0.0f, 1e-3f);
  EXPECT_NEAR(same.trace.back().side, 0.0f, 1e-6f);
  EXPECT_NEAR(*opposite.correlation, -1.0f, 1e-3f);
  EXPECT_NEAR(*opposite.width, 1.0f, 1e-3f);
  EXPECT_NEAR(*unrelated.correlation, 0.0f, 0.03f);
  EXPECT_NEAR(*unrelated.width, 0.5f, 0.02f);
  EXPECT_NEAR(*left.balanceDb, -6.02f, 0.01f);
}

TEST(Microscope, DynamicRangeIsTheGapBetweenLoudAndQuiet) {
  const double rate = 48000.0;
  Samples x;
  for (int i = 0; i < 5; ++i) x = join(join(x, sine(500, 0.5, rate, 1.0)), sine(500, 0.05, rate, 1.0));
  EXPECT_NEAR(*watch(rate, x)->reading().dynamicRangeDb, 20.0f, 0.2f);
}

TEST(Microscope, TransferIsTheGainBetweenTwoPoints) {
  for (const double rate : kRates) {
    const auto in = noise(0.1, rate, 3.0);
    auto out = in;
    juce::IIRFilter filter;
    filter.setCoefficients(juce::IIRCoefficients::makePeakFilter(rate, 1000.0, 1.0, juce::Decibels::decibelsToGain(9.0f)));
    filter.processSamples(out.data(), static_cast<int>(out.size()));
    const auto exact = juce::dsp::IIR::Coefficients<double>::makePeakFilter(rate, 1000.0, 1.0, juce::Decibels::decibelsToGain(9.0));
    const auto scope = watch(rate, out, nullptr, &in);
    const auto& t = scope->reading().transferDb;
    for (const double hz : {60.0, 250.0, 1000.0, 3000.0, 10000.0}) {
      ASSERT_TRUE(t[static_cast<std::size_t>(binNear(hz))]);
      EXPECT_NEAR(*t[static_cast<std::size_t>(binNear(hz))],
                  juce::Decibels::gainToDecibels(exact->getMagnitudeForFrequency(hz, rate)), 0.5) << hz << " at " << rate;
    }
    EXPECT_FALSE(watch(rate, out)->reading().transferDb[100]);  // nothing to compare with
  }
}

TEST(Microscope, SaysWhenThereIsNotEnoughSignal) {
  for (const double rate : kRates) {
    for (const auto& x : {silence(rate, 2.0), Samples(static_cast<std::size_t>(rate * 2.0), 0.5f), sine(440, 1, rate, 0.01),
                          Samples(static_cast<std::size_t>(rate), std::nanf(""))}) {
      const auto scope = watch(rate, x);
      const auto& r = scope->reading();
      EXPECT_FALSE(r.hasSignal);
      EXPECT_FALSE(r.rmsDb || r.crestDb || r.harmonics || r.momentaryLufs || r.noiseFloorDb || r.dynamicRangeDb);
    }
    EXPECT_NEAR(watch(rate, Samples(static_cast<std::size_t>(rate), 0.5f))->reading().dcOffset, 0.5f, 1e-4f);
  }
  auto x = sine(440.0, 0.5, 48000.0, 1.0);
  x[5000] = std::numeric_limits<float>::infinity();
  const auto scope = watch(48000.0, x);
  EXPECT_EQ(scope->reading().invalidSamples, 1);
  ASSERT_TRUE(scope->reading().harmonics);
  EXPECT_NEAR(scope->reading().harmonics->fundamentalHz, 440.0f, 0.1f);
}

TEST(Microscope, HoldsPeaksUntilReset) {
  const auto scope = watch(48000.0, join(sine(1000, 1.0, 48000, 1.0), sine(1000, 0.01, 48000, 2.0)));
  const auto bin = static_cast<std::size_t>(binNear(1000.0));
  EXPECT_NEAR(scope->reading().peakHoldDb[bin], 0.0f, 0.3f);
  EXPECT_NEAR(scope->reading().spectrumDb[bin], -40.0f, 0.3f);
  EXPECT_NEAR(*scope->reading().maxTruePeakDb, 0.0f, 0.2f);
  scope->resetHolds();
  feed(*scope, sine(1000, 0.01, 48000, 2.0));
  EXPECT_NEAR(scope->reading().peakHoldDb[bin], -40.0f, 0.3f);
  EXPECT_NEAR(*scope->reading().maxTruePeakDb, -40.0f, 0.3f);
}

TEST(Microscope, AudioThreadNeverTouchesTheHeap) {
  const auto x = noise(0.1, 48000.0, 0.5);
  for (const int block : kBlocks) {
    Microscope scope;
    scope.prepare(48000.0);
    for (const bool on : {false, true}) {
      scope.setEnabled(on);
      if (on) scope.update();
      RealtimeGuard guard;
      for (int i = 0; i + block <= static_cast<int>(x.size()); i += block) {
        const float* in[]{x.data() + i, x.data() + i};
        scope.pushReference(in, 2, block);
        scope.push(in, 2, block);
      }
      EXPECT_EQ(guard.count(), 0) << block;
    }
    scope.update();
    EXPECT_EQ(scope.reading().droppedSamples, 0);
    EXPECT_TRUE(scope.reading().hasSignal) << block;
  }
}

TEST(Microscope, AStalledReaderCostsSamplesNotSafety) {
  Microscope scope;
  scope.prepare(48000.0);
  scope.setEnabled(true);
  const auto x = sine(440.0, 0.5, 48000.0, 1.0);
  const float* in[]{x.data()};
  for (int i = 0; i < 5; ++i) scope.push(in, 1, 48000);
  scope.update();
  EXPECT_EQ(scope.reading().droppedSamples, 3 * 48000);
}

TEST(Microscope, ReadsWhileTheAudioThreadWrites) {
  Microscope scope;
  scope.prepare(48000.0);
  scope.setEnabled(true);
  const auto x = sine(500.0, 0.5, 48000.0, 0.01);  // five whole periods, so blocks join up
  std::atomic<bool> stop{false};
  int heapCalls = -1;
  std::thread audio([&] {
    const float* in[]{x.data()};
    RealtimeGuard guard;
    while (!stop) {
      scope.pushReference(in, 1, 480);
      scope.push(in, 1, 480);
      std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
    heapCalls = guard.count();
  });
  for (int i = 0; i < 40; ++i) {
    scope.update();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  stop = true;
  audio.join();
  EXPECT_EQ(heapCalls, 0);
  scope.update();
  ASSERT_TRUE(scope.reading().harmonics);
  EXPECT_NEAR(scope.reading().harmonics->fundamentalHz, 500.0f, 0.5f);
  EXPECT_NEAR(*scope.reading().transferDb[static_cast<std::size_t>(binNear(500.0))], 0.0f, 0.01f);
}
