#include <gtest/gtest.h>

#include "studio/analysis/SmartPairing.h"

using namespace resoniq;

namespace {
CaptureFeatures curve(const std::function<double(double)>& db) {
  CaptureFeatures f;
  f.valid = true;
  double mean = 0.0;
  for (int b = thirdAt(100.0); b <= thirdAt(5000.0); ++b) mean += db(thirdHz(b)) / 18.0;
  for (int b = 0; b < kNumThirds; ++b) f.responseDb[static_cast<std::size_t>(b)] = static_cast<float>(db(thirdHz(b)) - mean);
  return f;
}
double rolloff(double hz) { return hz > 6000.0 ? -40.0 * std::log2(hz / 6000.0) : hz < 70.0 ? -24.0 * std::log2(70.0 / hz) : 0.0; }
double bump(double hz, double centre, double height, double octaves) {
  const double x = std::log2(hz / centre) / octaves;
  return height * std::exp(-x * x);
}

std::vector<CabCandidate> shelf() {
  return {{"thin", "Thin", curve([](double hz) { return rolloff(hz) + 5.0 * std::log2(hz / 1000.0); })},
          {"even", "Even", curve(rolloff)},
          {"spiky", "Spiky", curve([](double hz) { return rolloff(hz) + bump(hz, 3175.0, 14.0, 0.25); })},
          {"boomy", "Boomy", curve([](double hz) { return rolloff(hz) + bump(hz, 125.0, 16.0, 0.4); })},
          {"open", "Open", curve([](double) { return 0.0; })},
          {"broken", "Broken", CaptureFeatures()}};
}
const CabMatch& get(const std::vector<CabMatch>& all, const char* id) {
  return *std::find_if(all.begin(), all.end(), [&](const auto& m) { return m.id == id; });
}
}  // namespace

TEST(SmartPairing, RanksByTheBalanceOfThePairAndSaysWhy) {
  const auto ranked = rankCabinets(curve([](double) { return 0.0; }), shelf());
  ASSERT_EQ(ranked.size(), 5u);  // the unmeasured one is left out
  EXPECT_EQ(ranked[0].id, "even");
  EXPECT_EQ(ranked[0].missDb, 0.0f);
  EXPECT_TRUE(ranked[0].reason.startsWith("Balance lands in the target"));
  EXPECT_NEAR(get(ranked, "spiky").harshHz, 3175.0f, 1.0f);
  EXPECT_TRUE(get(ranked, "spiky").reason.contains("harsh peak")) << get(ranked, "spiky").reason;
  EXPECT_NEAR(get(ranked, "boomy").buildUpHz, 125.0f, 1.0f);
  EXPECT_TRUE(get(ranked, "boomy").reason.contains("piles up")) << get(ranked, "boomy").reason;
  EXPECT_TRUE(get(ranked, "open").reason.contains("8 kHz")) << get(ranked, "open").reason;
  EXPECT_NEAR(get(ranked, "open").fizzDb, 0.0f, 0.01f);
}

TEST(SmartPairing, ADarkAmpWantsTheBrightCabinet) {
  const auto dark = curve([](double hz) { return -5.0 * std::log2(hz / 1000.0); });
  const auto ranked = rankCabinets(dark, shelf());
  EXPECT_EQ(ranked[0].id, "thin");
  EXPECT_GT(ranked[0].evennessDb, 5.0f);
  EXPECT_TRUE(ranked[0].reason.contains("evens out"));
}

TEST(SmartPairing, OrderOfTheListChangesNothing) {
  auto list = shelf();
  list.push_back({"even2", "Even again", list[1].features});  // a tie
  const auto amp = curve([](double hz) { return bump(hz, 800.0, 3.0, 1.0); });
  const auto a = rankCabinets(amp, list);
  std::reverse(list.begin(), list.end());
  const auto b = rankCabinets(amp, list);
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) EXPECT_EQ(a[i].id, b[i].id);
  EXPECT_TRUE(rankCabinets(CaptureFeatures(), list).empty());
}
