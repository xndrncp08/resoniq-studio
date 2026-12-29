#include <gtest/gtest.h>

#include "Signals.h"
#include "studio/analysis/ToneMatch.h"

using namespace signals;
using namespace resoniq;
using Target = ToneSuggestion::Target;

namespace {
// Pink noise: the known, dense spectrum that isolates the fit itself.
Samples pink(double rate, double seconds, unsigned seed) {
  auto x = noise(0.3, rate, seconds, seed);
  // Paul Kellet's three-pole filter, within half a dB at 44.1 and 48 kHz.
  double b0 = 0, b1 = 0, b2 = 0;
  for (auto& v : x) {
    b0 = 0.99765 * b0 + v * 0.0990460;
    b1 = 0.96300 * b1 + v * 0.2965164;
    b2 = 0.57000 * b2 + v * 1.0526913;
    v = static_cast<float>(0.2 * (b0 + b1 + b2 + v * 0.1848));
  }
  return x;
}

juce::AudioBuffer<float> through(const EqBands& eq, const Samples& x, double rate) {
  auto out = buffer(x);
  applyEq(eq, out, rate);
  return out;
}

const ToneSuggestion* find(const ToneMatchResult& m, Target target) {
  for (const auto& s : m.suggestions)
    if (s.target == target) return &s;
  return nullptr;
}

EqBands shaped() {
  auto eq = defaultEq();
  const float gains[]{4.0f, -5.0f, 3.0f, -4.0f, 6.0f, -6.0f};
  for (std::size_t i = 0; i < 6; ++i) eq[i].gainDb = gains[i];
  return eq;
}
// Raising every band is the same as raising the level, so this compares the
// two curves around their own averages.
void expectSameShape(const EqBands& found, const EqBands& meant, double low, double high) {
  double level = 0.0;
  const int first = thirdAt(low), last = thirdAt(high);
  for (int b = first; b <= last; ++b)
    level += (eqGainDb(found, thirdHz(b), 48000.0) - eqGainDb(meant, thirdHz(b), 48000.0)) / (last - first + 1);
  for (int b = first; b <= last; ++b)
    EXPECT_NEAR(eqGainDb(found, thirdHz(b), 48000.0) - level, eqGainDb(meant, thirdHz(b), 48000.0), 1.5) << thirdHz(b);
}
}  // namespace

TEST(EqModel, CurveMatchesTheFilterItDescribes) {
  auto eq = shaped();
  eq[0] = {EqBand::Type::lowCut, 90.0f, 0.0f, 0.71f};
  eq[5] = {EqBand::Type::highCut, 6000.0f, 0.0f, 0.71f};
  for (const double rate : kRates)
    for (const double hz : {50.0, 250.0, 1600.0, 3500.0, 9000.0}) {
      const auto out = through(eq, sine(hz, 0.5, rate, 1.0), rate);
      const int half = out.getNumSamples() / 2;
      EXPECT_NEAR(gainToDb(out.getRMSLevel(0, half, half) / (0.5 / std::sqrt(2.0))), eqGainDb(eq, hz, rate), 0.02) << hz;
    }
}

TEST(ToneMatch, RecoversAKnownEqFromTheSameMaterial) {
  for (const double rate : kRates) {
    const auto take = pink(rate, 12.0, 1);
    const auto m = matchTone(through(shaped(), take, rate), rate, buffer(take), rate);
    ASSERT_TRUE(m.enoughSignal) << m.problem;
    for (std::size_t i = 0; i < 6; ++i)
      EXPECT_NEAR(m.suggestedEq[i].gainDb, shaped()[i].gainDb, 1.5f) << "band " << i << " at " << rate;
    for (int b = thirdAt(50.0); b <= thirdAt(16000.0); ++b)
      EXPECT_NEAR(eqGainDb(m.suggestedEq, thirdHz(b), rate), eqGainDb(shaped(), thirdHz(b), rate), 1.5) << thirdHz(b);
    EXPECT_LT(m.fitErrorDb, 1.0f);
    EXPECT_GT(m.confidence, 0.9f);
    for (const auto& s : m.suggestions) {
      EXPECT_TRUE(s.reason.containsAnyOf("0123456789")) << s.reason;
      if (s.target == Target::eqBand) EXPECT_GT(s.confidence, 0.6f) << s.band;
    }
  }
}

TEST(ToneMatch, RecoversItAcrossSampleRatesAndLevels) {
  const auto m = matchTone(through(shaped(), pink(44100.0, 15.0, 5) * 0.2, 44100.0), 44100.0, buffer(pink(48000.0, 15.0, 6)), 48000.0);
  expectSameShape(m.suggestedEq, shaped(), 50.0, 16000.0);
  const auto* level = find(m, Target::outputLevel);
  ASSERT_TRUE(level);
  EXPECT_NEAR(level->suggested, -14.0f, 0.5f);
}

TEST(ToneMatch, StartsFromTheEqAlreadyOn) {
  const auto take = pink(48000.0, 12.0, 1);
  auto on = defaultEq();
  on[2].gainDb = -6.0f;
  const auto m = matchTone(through(shaped(), take, 48000.0), 48000.0, through(on, take, 48000.0), 48000.0, on);
  expectSameShape(m.suggestedEq, shaped(), 50.0, 16000.0);
}

TEST(ToneMatch, DifferentNotesThroughTheSameToneCallForLittle) {
  const auto m = matchTone(buffer(riff(48000.0, 20.0, 1)), 48000.0, buffer(riff(48000.0, 20.0, 2)), 48000.0);
  ASSERT_TRUE(m.enoughSignal);
  for (const auto& s : m.suggestions)
    if (s.target == Target::eqBand) EXPECT_LT(std::abs(s.suggested) * s.confidence, 1.5f) << s.reason;
  EXPECT_FALSE(find(m, Target::inputGain));
  EXPECT_FALSE(find(m, Target::roomDecay));
}

TEST(ToneMatch, FindsAToneThroughDifferentNotes) {
  auto eq = defaultEq();
  eq[3].gainDb = 8.0f;
  const auto m = matchTone(through(eq, riff(48000.0, 20.0, 1), 48000.0), 48000.0, buffer(riff(48000.0, 20.0, 2)), 48000.0);
  EXPECT_NEAR(eqGainDb(m.suggestedEq, 1600.0, 48000.0) - eqGainDb(m.suggestedEq, 400.0, 48000.0),
              eqGainDb(eq, 1600.0, 48000.0) - eqGainDb(eq, 400.0, 48000.0), 2.5);
}

TEST(ToneMatch, HearsMoreGain) {
  auto pickup = defaultEq();  // rolls the string off the way a coil and cable do
  pickup[5] = {EqBand::Type::highCut, 900.0f, 0.0f, 0.71f};
  const auto play = through(pickup, riff(48000.0, 15.0, 1), 48000.0);
  auto driven = play;
  for (int i = 0; i < driven.getNumSamples(); ++i) driven.setSample(0, i, std::tanh(12.0f * driven.getSample(0, i)) * 0.3f);
  const auto more = matchTone(driven, 48000.0, play, 48000.0);
  EXPECT_GT(more.reference.harmonicDensity, more.player.harmonicDensity);
  EXPECT_LT(more.reference.crestDb, more.player.crestDb - 2.0f);
  ASSERT_TRUE(find(more, Target::inputGain));
  EXPECT_GT(find(more, Target::inputGain)->suggested, 2.0f);
  const auto less = matchTone(play, 48000.0, driven, 48000.0);
  ASSERT_TRUE(find(less, Target::inputGain));
  EXPECT_LT(find(less, Target::inputGain)->suggested, -2.0f);
}

TEST(ToneMatch, FindsRumbleWorthCutting) {
  const auto play = riff(48000.0, 15.0, 1);
  // Handling noise under the notes
  auto rumble = buffer(noise(0.03, 48000.0, 16.0, 9));
  auto low = defaultEq();
  low[5] = {EqBand::Type::highCut, 45.0f, 0.0f, 0.71f};
  applyEq(low, rumble, 48000.0);
  applyEq(low, rumble, 48000.0);
  Samples noisy = play;
  for (std::size_t i = 0; i < noisy.size() && i < static_cast<std::size_t>(rumble.getNumSamples()); ++i)
    noisy[i] += 9.0f * rumble.getSample(0, static_cast<int>(i));
  const auto m = matchTone(buffer(play), 48000.0, buffer(noisy), 48000.0);
  ASSERT_FALSE(m.suggestions.empty());
  EXPECT_EQ(m.suggestions[0].suggestedBand.type, EqBand::Type::lowCut) << m.suggestions[0].reason;
  EXPECT_GT(m.suggestions[0].suggested, 35.0f);
  EXPECT_LT(m.suggestions[0].suggested, 100.0f);
}

TEST(ToneMatch, MeasuresARoomByWhatFollowsTheNote) {
  const double rate = 48000.0;
  Samples slow;  // room to hear the tail
  for (int i = 0; i < 8; ++i) slow = join(join(slow, pluck(110.0 + 20.0 * i, 0.5, rate, 0.6, 0.5)), silence(rate, 0.7));
  for (const double seconds : {0.5, 1.2}) {
    auto impulse = noise(0.004, rate, seconds, 3);
    for (std::size_t i = 0; i < impulse.size(); ++i)
      impulse[i] *= static_cast<float>(std::pow(10.0, -3.0 * static_cast<double>(i) / (seconds * rate)));
    impulse[0] = 1.0f;
    auto wet = buffer(slow);
    juce::dsp::Convolution convolution(juce::dsp::Convolution::Latency{0});
    convolution.prepare({rate, 4096, 1});
    convolution.loadImpulseResponse(buffer(impulse), rate, juce::dsp::Convolution::Stereo::no, juce::dsp::Convolution::Trim::no,
                                    juce::dsp::Convolution::Normalise::no);
    // Loaded in the background; wait until it is in.
    for (int i = 0; i < 400 && convolution.getCurrentIRSize() < static_cast<int>(impulse.size()); ++i) {
      juce::Thread::sleep(5);
      auto idle = buffer(silence(rate, 0.01));
      juce::dsp::AudioBlock<float> block(idle);
      convolution.process(juce::dsp::ProcessContextReplacing<float>(block));
    }
    juce::dsp::AudioBlock<float> all(wet);
    for (std::size_t i = 0; i + 4096 <= all.getNumSamples(); i += 4096) {
      auto part = all.getSubBlock(i, 4096);
      convolution.process(juce::dsp::ProcessContextReplacing<float>(part));
    }
    const auto m = matchTone(wet, rate, buffer(slow), rate);
    ASSERT_TRUE(m.reference.room) << seconds;
    EXPECT_NEAR(m.reference.room->decaySeconds, seconds, 0.2 * seconds);
    ASSERT_TRUE(m.player.room);
    EXPECT_EQ(m.player.room->decaySeconds, 0.0f);
    const auto* room = find(m, Target::roomDecay);
    ASSERT_TRUE(room);
    EXPECT_NEAR(room->suggested, seconds, 0.2 * seconds);
  }
}

TEST(ToneMatch, ReportsWidth) {
  const auto a = pink(48000.0, 6.0, 1), b = pink(48000.0, 6.0, 2);
  const auto m = matchTone(buffer(a, b), 48000.0, buffer(a), 48000.0);
  const auto* width = find(m, Target::stereoWidth);
  ASSERT_TRUE(width);
  EXPECT_NEAR(width->suggested, 0.5f, 0.05f);
  EXPECT_EQ(width->current, 0.0f);
}

TEST(ToneMatch, DoubtsAFullMixAShortFileAndAStranger) {
  const double rate = 48000.0;
  const auto play = riff(rate, 12.0, 1);
  const auto same = matchTone(buffer(play), rate, buffer(riff(rate, 12.0, 2)), rate);
  EXPECT_TRUE(same.warnings.isEmpty()) << same.warnings.joinIntoString("; ");
  // The same playing under a bass drum's worth of lows and a cymbal's highs
  const auto mix = matchTone(buffer(play + sine(50.0, 0.2, rate, 12.0) + noise(0.05, rate, 12.0)), rate, buffer(play), rate);
  EXPECT_LT(mix.confidence, 0.35f);
  EXPECT_TRUE(mix.warnings.joinIntoString("; ").contains("full mix"));
  const auto brief = matchTone(buffer(riff(rate, 2.0, 1)), rate, buffer(play), rate);
  EXPECT_LT(brief.confidence, 0.3f);
  EXPECT_FALSE(brief.warnings.isEmpty());
  const auto stranger = matchTone(buffer(sine(6000.0, 0.5, rate, 12.0)), rate, buffer(play), rate);
  EXPECT_LT(stranger.confidence, 0.3f);
  for (const auto& s : stranger.suggestions) EXPECT_LE(s.confidence, stranger.confidence + 1e-6f);
}

TEST(ToneMatch, ReadsTheTiltOfNoise) {
  for (const double rate : kRates) {
    // The same power in every hertz is 3 dB more in every octave. Twelve
    // seconds of noise scatter by 0.3 dB in the lowest band here.
    const auto white = profileTone(buffer(noise(0.1, rate, 12.0)), rate);
    const auto level = profileTone(buffer(pink(rate, 12.0, 1)), rate);
    for (int b = thirdAt(100.0); b <= thirdAt(4000.0); ++b) {
      const auto i = static_cast<std::size_t>(b);
      EXPECT_NEAR(white.bandDb[i + 3] - white.bandDb[i], 3.01f, 0.8f) << thirdHz(b) << " at " << rate;
      if (rate < 50000.0) EXPECT_NEAR(level.bandDb[i + 3] - level.bandDb[i], 0.0f, 0.8f) << thirdHz(b) << " at " << rate;
    }
  }
}

TEST(ToneMatch, TakesAReferenceAtAnyRate) {
  const auto play = buffer(riff(48000.0, 6.0, 1));
  for (const double rate : {8000.0, 16000.0, 22050.0, 192000.0}) {
    const auto m = matchTone(buffer(riff(rate, 6.0, 1)), rate, play, 48000.0);
    ASSERT_TRUE(m.enoughSignal) << rate << m.problem;
    for (int b = 0; b < kNumThirds; ++b)
      if (thirdHz(b) > 0.45 * rate) EXPECT_EQ(m.bandConfidence[static_cast<std::size_t>(b)], 0.0f) << thirdHz(b) << " at " << rate;
    for (const auto& s : m.suggestions)
      if (s.target == Target::eqBand) EXPECT_LT(std::abs(s.suggested), 3.0f) << s.reason << " at " << rate;
  }
  EXPECT_FALSE(matchTone(play, 0.0, play, 48000.0).enoughSignal);
}

TEST(ToneMatch, SaysWhenThereIsNotEnoughSignal) {
  const auto play = buffer(riff(48000.0, 5.0, 1));
  for (const auto& x : {Samples{}, Samples(10, 0.5f), silence(48000.0, 5.0), Samples(240000, 0.5f), Samples(240000, std::nanf("")),
                        riff(48000.0, 0.5, 1)}) {
    const auto poor = juce::AudioBuffer<float>(buffer(x));
    for (const auto& m : {matchTone(poor, 48000.0, play, 48000.0), matchTone(play, 48000.0, poor, 48000.0)}) {
      EXPECT_FALSE(m.enoughSignal);
      EXPECT_TRUE(m.problem.isNotEmpty());
      EXPECT_TRUE(m.suggestions.empty());
      EXPECT_EQ(m.confidence, 0.0f);
    }
  }
  EXPECT_FALSE(matchTone(juce::AudioBuffer<float>(), 48000.0, play, 48000.0).enoughSignal);
}
