#include <gtest/gtest.h>

#include <set>

#include "Signals.h"
#include "studio/analysis/BlindAudition.h"

using namespace signals;
using resoniq::BlindAudition;

namespace {
std::vector<BlindAudition::Candidate> sounds(int count) {
  std::vector<BlindAudition::Candidate> out;
  for (int i = 0; i < count; ++i) out.push_back({"cab " + juce::String(i), -20.0f - static_cast<float>(i)});
  return out;
}
}  // namespace

TEST(BlindAudition, MatchesLoudnessWithinATenth) {
  for (const double rate : kRates) {
    std::vector<juce::AudioBuffer<float>> takes{buffer(riff(rate, 6.0, 1)), buffer(noise(0.2, rate, 6.0)),
                                                buffer(sine(300, 0.02, rate, 6.0), sine(301, 0.4, rate, 6.0))};
    std::vector<BlindAudition::Candidate> list;
    for (std::size_t i = 0; i < takes.size(); ++i) list.push_back(*BlindAudition::measure(juce::String(i), takes[i], rate));
    BlindAudition audition;
    ASSERT_TRUE(audition.startPreference(list, 7).wasOk());
    std::vector<float> after;
    for (int slot = 0; slot < 3; ++slot) {
      audition.select(slot);
      EXPECT_LE(audition.gainDb(), 0.0f);
      auto& take = takes[static_cast<std::size_t>(audition.playing())];
      take.applyGain(juce::Decibels::decibelsToGain(audition.gainDb()));
      after.push_back(BlindAudition::measure("", take, rate)->lufs);
    }
    EXPECT_LT(*std::max_element(after.begin(), after.end()) - *std::min_element(after.begin(), after.end()), 0.1f) << rate;
  }
}

TEST(BlindAudition, EveryRoundDealsAfreshAndASeedRepeatsIt) {
  BlindAudition a, b;
  ASSERT_TRUE(a.startPreference(sounds(5), 42).wasOk());
  ASSERT_TRUE(b.startPreference(sounds(5), 42).wasOk());
  std::set<std::vector<int>> deals;
  std::array<int, 5> first{};
  for (int round = 0; round < 1000; ++round) {
    std::vector<int> deal, same;
    for (int slot = 0; slot < 5; ++slot) {
      a.select(slot);
      b.select(slot);
      deal.push_back(a.playing());
      same.push_back(b.playing());
    }
    EXPECT_EQ(deal, same);
    EXPECT_EQ(std::set<int>(deal.begin(), deal.end()).size(), 5u);  // each sound exactly once
    ++first[static_cast<std::size_t>(deal[0])];
    deals.insert(deal);
    a.vote();
    b.vote();
  }
  EXPECT_GT(deals.size(), 115u);  // of 120
  for (const int n : first) EXPECT_NEAR(n, 200, 60);
}

TEST(BlindAudition, VotesFollowTheSoundNotTheSlot) {
  BlindAudition audition;
  ASSERT_TRUE(audition.startPreference(sounds(4), 3).wasOk());
  EXPECT_FALSE(audition.reveal());  // nothing to show yet
  for (int round = 0; round < 10; ++round) {
    const int favourite = round < 7 ? 2 : 0;
    for (int slot = 0; slot < 4; ++slot) {
      audition.select(slot);
      if (audition.playing() == favourite) break;
    }
    audition.vote();
  }
  const auto results = audition.reveal();
  ASSERT_TRUE(results);
  EXPECT_EQ(results->scores[0].id, "cab 2");
  EXPECT_EQ(results->scores[0].votes, 7);
  EXPECT_EQ(results->scores[1].id, "cab 0");
  EXPECT_EQ(results->answers, 10);
  EXPECT_FALSE(results->pValue);
  EXPECT_FALSE(audition.isRunning());
  audition.vote();  // too late
  EXPECT_FALSE(audition.reveal());
}

TEST(BlindAudition, AbxScoresAgainstGuessing) {
  EXPECT_NEAR(BlindAudition::guessingChance(12, 16), 2517.0 / 65536.0, 1e-12);
  EXPECT_NEAR(BlindAudition::guessingChance(10, 10), 1.0 / 1024.0, 1e-15);
  EXPECT_NEAR(BlindAudition::guessingChance(0, 10), 1.0, 1e-12);
  EXPECT_NEAR(BlindAudition::guessingChance(500, 1000), 0.5126, 1e-4);

  BlindAudition audition;
  ASSERT_TRUE(audition.startAbx({"a", -20.0f}, {"b", -23.0f}, 16, 11).wasOk());
  int xWasA = 0;
  for (int trial = 0; trial < 20; ++trial) {  // four more than there are
    audition.select(0);
    EXPECT_EQ(audition.playing(), 0);
    EXPECT_EQ(audition.gainDb(), -3.0f);
    audition.select(1);
    EXPECT_EQ(audition.playing(), 1);
    audition.select(2);
    const bool truth = audition.playing() == 0;
    if (trial < 16) xWasA += truth;
    audition.answer(trial < 12 ? truth : !truth);
  }
  EXPECT_TRUE(audition.isComplete());
  EXPECT_GT(xWasA, 2);
  EXPECT_LT(xWasA, 14);
  const auto results = audition.reveal();
  ASSERT_TRUE(results);
  EXPECT_EQ(results->answers, 16);
  EXPECT_EQ(results->correct, 12);
  EXPECT_NEAR(*results->pValue, 2517.0 / 65536.0, 1e-12);
}

TEST(BlindAudition, RefusesWhatCannotBeCompared) {
  BlindAudition audition;
  EXPECT_TRUE(audition.startPreference(sounds(1), 1).failed());
  EXPECT_TRUE(audition.startPreference(sounds(9), 1).failed());
  EXPECT_TRUE(audition.startPreference({{"a", -20.0f}, {"b", std::nanf("")}}, 1).failed());
  EXPECT_TRUE(audition.startAbx({"a", -20.0f}, {"b", -20.0f}, 0, 1).failed());
  EXPECT_FALSE(audition.isRunning());
  EXPECT_EQ(audition.playing(), 0);
  for (const auto& x : {Samples{}, Samples(100, 0.5f), silence(48000.0, 2.0), Samples(96000, 0.5f), Samples(96000, std::nanf(""))})
    EXPECT_FALSE(BlindAudition::measure("x", buffer(x), 48000.0));
  EXPECT_FALSE(BlindAudition::measure("x", {}, 48000.0));
}
