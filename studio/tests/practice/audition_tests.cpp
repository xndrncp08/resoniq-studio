#include "studio/practice/AuditionPlayer.h"

#include <gtest/gtest.h>

#include "RealtimeGuard.h"

using namespace resoniq;

namespace {

std::shared_ptr<const juce::AudioBuffer<float>> level(float value, int samples) {
  auto b = std::make_shared<juce::AudioBuffer<float>>(1, samples);
  juce::FloatVectorOperations::fill(b->getWritePointer(0), value, samples);
  return b;
}

// The left side of the next `samples`.
std::vector<float> play(AuditionPlayer& player, int samples) {
  std::vector<float> all;
  std::array<float, 64> left, right;
  float* const to[]{left.data(), right.data()};
  for (int done = 0; done < samples; done += 64) {
    left.fill(0.0f);
    right.fill(0.0f);
    {
      RealtimeGuard guard;
      player.process(to, 2, 64);
      EXPECT_EQ(guard.count(), 0);
    }
    EXPECT_EQ(left, right);
    all.insert(all.end(), left.begin(), left.end());
  }
  return all;
}

float steepest(const std::vector<float>& x) {
  float most = 0.0f;
  for (std::size_t i = 1; i < x.size(); ++i) most = std::max(most, std::abs(x[i] - x[i - 1]));
  return most;
}

}  // namespace

TEST(AuditionPlayer, PlaysTheChosenOneAtItsGainWithoutClicks) {
  AuditionPlayer player;
  player.prepare(48000);
  EXPECT_EQ(play(player, 640).back(), 0.0f);

  player.setVoices({{level(0.5f, 9600), 1.0f}, {level(0.8f, 9000), 0.5f}});
  EXPECT_EQ(play(player, 640).back(), 0.0f) << "waits to be started";
  player.setPlaying(true);
  auto heard = play(player, 4800);
  EXPECT_NEAR(heard.back(), 0.5f, 1.0e-3f);
  player.select(1);
  auto next = play(player, 2400);
  EXPECT_NEAR(next.back(), 0.4f, 1.0e-3f);
  heard.insert(heard.end(), next.begin(), next.end());
  next = play(player, 9600);  // round the end of the shorter one
  heard.insert(heard.end(), next.begin(), next.end());
  EXPECT_LT(steepest(heard), 0.02f);
  EXPECT_LT(player.progress(), 1.0);

  player.setPlaying(false);
  EXPECT_EQ(play(player, 9600).back(), 0.0f);
}

TEST(AuditionPlayer, NewVoicesTakeOverFromSilence) {
  AuditionPlayer player;
  player.prepare(48000);
  auto first = level(0.5f, 48000);
  player.setVoices({{first, 1.0f}});
  player.setPlaying(true);
  auto heard = play(player, 4800);
  player.setVoices({{level(-0.5f, 48000), 1.0f}});
  const auto next = play(player, 9600);
  EXPECT_NEAR(next.back(), -0.5f, 1.0e-3f);
  heard.insert(heard.end(), next.begin(), next.end());
  EXPECT_LT(steepest(heard), 0.02f);
  player.collect();
  EXPECT_EQ(first.use_count(), 1) << "what is no longer played is let go";

  player.setVoices({});
  EXPECT_FALSE(player.isPlaying());
  EXPECT_EQ(play(player, 9600).back(), 0.0f);
}
