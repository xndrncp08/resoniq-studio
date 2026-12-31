#include <gtest/gtest.h>

#include "Signals.h"
#include "studio/analysis/GuitarPassport.h"

using namespace signals;
using namespace resoniq;
using Stage = GuitarPassport::Stage;

namespace {
void feed(GuitarPassport& p, const Samples& x, int block = 512) {
  for (std::size_t i = 0; i < x.size(); i += static_cast<std::size_t>(block))
    p.process(x.data() + i, static_cast<int>(std::min(x.size() - i, static_cast<std::size_t>(block))));
}

// Pickup noise: hiss at -80 dBFS RMS and, if asked, hum with harmonics
Samples rest(double rate, double seconds, double hum = 0.0, int mains = 60) {
  auto x = noise(1e-4, rate, seconds);
  for (int h = 1; h <= 4 && hum > 0.0; ++h) x = x + sine(mains * h, hum / h, rate, seconds, h);
  return x;
}
Samples playing(double rate, double seconds, double gain) {
  auto x = riff(rate, seconds, 3);
  float peak = 0.0f;
  for (const float v : x) peak = std::max(peak, std::abs(v));
  return x * (gain / peak);
}
}  // namespace

TEST(GuitarPassport, WalksThroughAndMeasures) {
  for (const double rate : kRates) {
    GuitarPassport p;
    p.start(rate, "Tele");
    EXPECT_EQ(p.stage(), Stage::silence);
    feed(p, rest(rate, 4.1, 0.001));
    ASSERT_EQ(p.stage(), Stage::soft) << p.problem();
    EXPECT_NEAR(p.result().noiseDb, -61.0f, 0.5f);  // hum of 0.001 and its harmonics
    EXPECT_EQ(p.result().humHz, 60);
    EXPECT_NEAR(p.result().humDb, -61.5f, 0.5f);
    feed(p, playing(rate, 8.0, 0.05));
    ASSERT_EQ(p.stage(), Stage::hard) << p.problem();
    feed(p, playing(rate, 9.0, 0.5));
    ASSERT_EQ(p.stage(), Stage::strings) << p.problem();
    EXPECT_NEAR(p.result().hardPeakDb, -6.0f, 1.5f);
    EXPECT_NEAR(p.result().dynamicRangeDb, 20.0f, 1.5f);
    EXPECT_GT(p.result().brightnessHz, 150.0f);
    EXPECT_LT(p.result().brightnessHz, 1500.0f);
    EXPECT_EQ(p.remainingStrings().size(), 6);

    // Six stiff strings, each a little out of tune
    const std::vector<double> off{-12.0, 3.0, 0.0, 7.5, -4.0, 25.0};
    feed(p, rest(rate, 1.0));
    for (std::size_t i = 0; i < 6; ++i)
      feed(p, pluck(440.0 * std::exp2((Instrument().tuning[i] - 69 + off[i] / 100.0) / 12.0), 0.4, rate, 1.6, 1e9, 1e-4));
    ASSERT_EQ(p.stage(), Stage::done) << p.remainingStrings().joinIntoString(" ") << " at " << rate;
    ASSERT_EQ(p.result().strings.size(), 6u);
    for (std::size_t i = 0; i < 6; ++i) {
      const auto& s = p.result().strings[i];
      EXPECT_NEAR(s.cents, off[i], 1.0) << i << " at " << rate;
      ASSERT_TRUE(s.inharmonicity) << i << " at " << rate;
      EXPECT_NEAR(*s.inharmonicity, 1e-4f, 2e-5f) << i << " at " << rate;
    }
    EXPECT_EQ(p.progress(), 1.0f);
  }
}

// The gate threshold rests on this one, so it has to match the gate's ears.
TEST(GuitarPassport, NoisePeakIsWhatTheGateHears) {
  const auto peak = [](double rate, const Samples& quiet) {
    GuitarPassport p;
    p.start(rate, "");
    feed(p, quiet);
    EXPECT_EQ(p.stage(), Stage::soft) << p.problem();
    return p.result().noisePeakDb;
  };
  for (const double rate : kRates) {
    EXPECT_NEAR(peak(rate, sine(800, 0.001, rate, 4.1)), -60.1f, 0.2f) << rate;
    EXPECT_NEAR(peak(rate, sine(40, 0.001, rate, 4.1)), -72.3f, 0.3f) << rate;  // 12.3 dB down, an octave under 80 Hz
    // 6 dB per octave above 5 kHz, worked out from the filter itself
    const double w = juce::MathConstants<double>::twoPi / rate, a = 1.0 - std::exp(-w * 5000.0);
    const double gain = a / std::abs(1.0 - (1.0 - a) * std::polar(1.0, -w * 10000.0));
    EXPECT_NEAR(peak(rate, sine(10000, 0.001, rate, 4.1)), -60.0 + 20.0 * std::log10(gain), 0.2) << rate;
    // Hum at both mains frequencies is told apart
    for (const int mains : {50, 60}) {
      GuitarPassport p;
      p.start(rate, "");
      feed(p, rest(rate, 4.1, 0.001, mains));
      EXPECT_EQ(p.result().humHz, mains) << rate;
    }
  }
}

TEST(GuitarPassport, AsksAgainWhenAReadingCannotBeTrue) {
  const double rate = 48000.0;
  GuitarPassport p;
  p.start(rate, "Strat");
  feed(p, playing(rate, 4.2, 0.5));
  EXPECT_EQ(p.stage(), Stage::silence);
  EXPECT_TRUE(p.problem().containsAnyOf("0123456789")) << p.problem();
  feed(p, rest(rate, 5.0));  // nothing goes on until the player says so
  EXPECT_EQ(p.stage(), Stage::silence);
  p.repeatStage();
  EXPECT_TRUE(p.problem().isEmpty());
  feed(p, join(rest(rate, 2.0), join(sine(200, 0.05, rate, 0.2), rest(rate, 4.0))));  // a knock
  EXPECT_EQ(p.stage(), Stage::silence);
  EXPECT_TRUE(p.problem().contains("above the rest")) << p.problem();
  p.repeatStage();
  feed(p, rest(rate, 4.1));
  ASSERT_EQ(p.stage(), Stage::soft);
  EXPECT_EQ(p.result().humHz, 0);
  feed(p, rest(rate, 20.0));  // waits for as long as nobody plays
  EXPECT_EQ(p.stage(), Stage::soft);
  EXPECT_EQ(p.progress(), 0.0f);
  feed(p, playing(rate, 8.0, 0.1));
  ASSERT_EQ(p.stage(), Stage::hard);
  feed(p, playing(rate, 6.5, 0.11));
  EXPECT_EQ(p.stage(), Stage::hard);
  EXPECT_TRUE(p.problem().contains("louder than your soft playing")) << p.problem();
  auto clipped = playing(rate, 7.0, 3.0);
  for (auto& x : clipped) x = std::clamp(x, -1.0f, 1.0f);
  p.repeatStage();
  feed(p, clipped);
  EXPECT_EQ(p.stage(), Stage::hard);
  EXPECT_TRUE(p.problem().contains("clipped")) << p.problem();
  p.repeatStage();
  feed(p, playing(rate, 9.0, 0.6));
  ASSERT_EQ(p.stage(), Stage::strings);
  // One string, a fretted note between strings, then the player stops
  feed(p, join(pluck(110.0, 0.4, rate, 2.5), pluck(130.8, 0.4, rate, 2.0)));
  EXPECT_EQ(p.remainingStrings().size(), 5);
  EXPECT_EQ(p.heardOf(1), 1.0f);
  EXPECT_EQ(p.heardOf(0), 0.0f);
  EXPECT_EQ(p.heardOf(9), 0.0f);
  EXPECT_EQ(p.ringing(), -1);  // the fretted note is no open string
  feed(p, pluck(82.41, 0.4, rate, 1.0));
  EXPECT_EQ(p.ringing(), 0);
  p.finishStrings();
  ASSERT_EQ(p.stage(), Stage::done);
  ASSERT_GE(p.result().strings.size(), 1u);
  EXPECT_NEAR(p.result().strings.back().cents, 0.0f, 1.0f);
}

TEST(GuitarPassport, BrokenInputNeverPasses) {
  GuitarPassport p;
  p.process(nullptr, 0);
  EXPECT_EQ(p.stage(), Stage::idle);
  p.start(48000.0, "Broken");
  feed(p, Samples(48000 * 20, std::nanf("")));
  EXPECT_EQ(p.stage(), Stage::soft);  // read as silence, so nothing is ever heard to play
  EXPECT_EQ(p.progress(), 0.0f);
}

TEST(GuitarPassport, SettingsFollowFromTheReadings) {
  Instrument i;
  i.noisePeakDb = -68.0f;
  i.softRmsDb = -38.0f;
  i.hardPeakDb = -20.0f;
  auto s = apply(i, -12.0f);
  EXPECT_NEAR(s.inputGainDb, 8.0f, 1e-4f);
  EXPECT_NEAR(s.peakDb, -12.0f, 1e-4f);
  EXPECT_NEAR(s.gateThresholdDb, -54.0f, 1e-4f);  // 6 above the noise, then the gain on both
  EXPECT_TRUE(s.warnings.isEmpty());
  i.noisePeakDb = -46.0f;  // hardly quieter than soft playing
  s = apply(i, -12.0f);
  EXPECT_NEAR(s.gateThresholdDb, -34.0f, 1e-4f);
  EXPECT_EQ(s.warnings.size(), 1);
  i.hardPeakDb = -50.0f;
  s = apply(i, -12.0f);
  EXPECT_EQ(s.inputGainDb, 24.0f);
  EXPECT_EQ(s.warnings.size(), 2);
}

TEST(PassportBook, KeepsInstrumentsAndReportsDamage) {
  const juce::TemporaryFile temporary(".json");
  const auto file = temporary.getFile();
  PassportBook book;
  Instrument bass;
  bass.name = "Bass";
  bass.tuning = {28, 33, 38, 43};
  bass.hardPeakDb = -9.5f;
  bass.strings = {{28, 41.3f, 4.1f, 2e-4f}, {33, 55.0f, 0.0f, {}}};
  book.instruments = {Instrument(), bass};
  ASSERT_TRUE(book.save(file).wasOk());
  auto data = juce::JSON::parse(file);
  (*data["instruments"].getArray())[1].getDynamicObject()->setProperty("colour", "sunburst");
  ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(data)));

  PassportBook read;
  ASSERT_TRUE(read.load(file).wasOk());
  ASSERT_EQ(read.instruments.size(), 2u);
  EXPECT_EQ(read.instruments[1].tuning, bass.tuning);
  EXPECT_EQ(read.instruments[1].hardPeakDb, -9.5f);
  EXPECT_EQ(read.instruments[1].strings[0].inharmonicity, bass.strings[0].inharmonicity);
  EXPECT_FALSE(read.instruments[1].strings[1].inharmonicity);
  ASSERT_TRUE(read.save(file).wasOk());
  data = juce::JSON::parse(file);
  EXPECT_EQ((*data["instruments"].getArray())[1]["colour"].toString(), "sunburst");

  (*data["instruments"].getArray())[0].getDynamicObject()->removeProperty("hardPeakDb");
  ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(data)));
  EXPECT_TRUE(read.load(file).getErrorMessage().contains("incomplete"));
  EXPECT_EQ(read.instruments.size(), 2u);
}
