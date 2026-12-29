#include <gtest/gtest.h>

#include <random>

#include "studio/analysis/ToneAtlas.h"

using namespace resoniq;

namespace {
// `bright` and `drive` from -1 to 1, with everything that goes along.
CaptureFeatures amp(double bright, double drive) {
  CaptureFeatures f;
  f.valid = true;
  const auto n = [](double x) { return static_cast<float>(x); };
  f.centroidHz = n(1000.0 * std::exp2(0.7 * bright));
  f.tiltDbPerOctave = n(3.0 * bright);
  f.lowDb = n(-4.0 * bright);
  f.presenceDb = n(5.0 * bright);
  f.lowEdgeHz = 80.0f;
  f.highEdgeHz = n(5000.0 * std::exp2(0.4 * bright));
  f.onsetDb = n(-25.0 - 20.0 * drive);
  f.compressionDb = n(10.0 + 8.0 * drive);
  f.harmonicDb = {n(-40.0 + 15.0 * drive), n(-35.0 + 20.0 * drive), n(-50.0 + 15.0 * drive), -60.0f};
  f.noiseDb = -80.0f;
  f.attackDb = n(4.0 + 3.0 * drive);
  return f;
}

ToneAtlas library(int count, bool backwards = false) {
  ToneAtlas atlas;
  std::mt19937 random(4);
  std::vector<std::pair<double, double>> all;
  for (int i = 0; i < count; ++i)
    all.push_back({static_cast<double>(random() % 200) / 100.0 - 1.0, static_cast<double>(random() % 200) / 100.0 - 1.0});
  for (int i = 0; i < count; ++i) {
    const int k = backwards ? count - 1 - i : i;
    const auto [bright, drive] = all[static_cast<std::size_t>(k)];
    atlas.add("id" + juce::String(k).paddedLeft('0', 3), "Amp " + juce::String(k), amp(bright, drive));
  }
  return atlas;
}
}  // namespace

TEST(ToneAtlas, AxesAreWhatVariesAndPointTheRightWay) {
  auto atlas = library(40);
  atlas.add("hot", "Hot", amp(0.0, 1.0));
  atlas.add("clean", "Clean", amp(0.0, -1.0));
  atlas.add("bright", "Bright", amp(1.0, 0.0));
  atlas.add("dark", "Dark", amp(-1.0, 0.0));
  const auto map = atlas.map();
  const auto at = [&](const char* id) {
    for (const auto& p : map.places)
      if (p.id == id) return p;
    return ToneAtlas::Place{};
  };
  EXPECT_GT(map.x.share + map.y.share, 0.95f);
  EXPECT_GE(map.x.share, map.y.share);
  EXPECT_GT(at("hot").x, at("clean").x + 2.0f);
  EXPECT_GT(at("bright").y, at("dark").y + 2.0f);
  EXPECT_NE(map.x.high, map.x.low);
  EXPECT_TRUE(map.x.high.containsAnyOf("abcdefghijklmnopqrstuvwxyz"));
  EXPECT_TRUE(map.y.high.contains("bright") || map.y.high.contains("presence") || map.y.high.contains("rising")) << map.y.high;
}

TEST(ToneAtlas, TheMapDoesNotDependOnOrder) {
  const auto a = library(30).map(), b = library(30, true).map();
  ASSERT_EQ(a.places.size(), b.places.size());
  for (std::size_t i = 0; i < a.places.size(); ++i) {
    EXPECT_EQ(a.places[i].id, b.places[i].id);
    EXPECT_EQ(a.places[i].x, b.places[i].x);
    EXPECT_EQ(a.places[i].y, b.places[i].y);
  }
}

TEST(ToneAtlas, GrowingTheLibraryNeverFlipsTheMap) {
  for (int count = 12; count < 40; ++count) {
    const auto before = library(count).map(), after = library(count + 1).map();
    double x = 0.0, y = 0.0;
    for (std::size_t i = 0; i < before.places.size(); ++i) {
      x += before.places[i].x * after.places[i].x;
      y += before.places[i].y * after.places[i].y;
    }
    EXPECT_GT(x, 0.0) << count;
    EXPECT_GT(y, 0.0) << count;
  }
}

TEST(ToneAtlas, NearestIsNearestAndSaysWhy) {
  auto atlas = library(20);
  atlas.add("a", "A", amp(0.5, 0.9));
  atlas.add("b", "B", amp(0.5, 0.8));
  const auto near = atlas.nearest("a", 30);
  ASSERT_EQ(near.size(), 21u);
  EXPECT_EQ(near.front().id, "b");
  for (std::size_t i = 1; i < near.size(); ++i) EXPECT_GE(near[i].distance, near[i - 1].distance);
  EXPECT_TRUE(near.back().reason.containsAnyOf("0123456789"));
  const float distance = near.front().distance;
  atlas.add("new", "New", amp(1.0, -1.0));
  EXPECT_EQ(atlas.nearest("a", 1).front().distance, distance);  // others do not move the scale
  EXPECT_TRUE(atlas.nearest("nobody", 3).empty());
}

TEST(ToneAtlas, SmallLibrariesHold) {
  ToneAtlas atlas;
  EXPECT_TRUE(atlas.map().places.empty());
  atlas.add("one", "One", amp(0.2, 0.3));
  EXPECT_EQ(atlas.map().places[0].x, 0.0f);
  atlas.add("twin", "Twin", amp(0.2, 0.3));
  EXPECT_EQ(atlas.map().places[1].x, 0.0f);
  EXPECT_EQ(atlas.nearest("one", 5)[0].reason, "No measured difference you would hear");
  atlas.add("bad", "Bad", CaptureFeatures());
  EXPECT_EQ(atlas.size(), 2);
}

TEST(ToneAtlas, SavesLoadsAndKeepsWhatItDoesNotKnow) {
  const juce::TemporaryFile temporary(".json");
  const auto file = temporary.getFile();
  const auto atlas = library(10);
  ASSERT_TRUE(atlas.save(file).wasOk());
  // A newer version adds fields here and there.
  auto data = juce::JSON::parse(file);
  data.getDynamicObject()->setProperty("futureSetting", 7);
  (*data["items"].getArray())[3].getDynamicObject()->setProperty("rating", 5);
  // One item is from an older way of measuring, one is damaged.
  (*data["items"].getArray())[4].getDynamicObject()->setProperty("measurement", CaptureFeatures::kVersion - 1);
  (*data["items"].getArray())[5].getDynamicObject()->setProperty("features", "nonsense");
  ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(data)));

  ToneAtlas loaded;
  ASSERT_TRUE(loaded.load(file).wasOk());
  EXPECT_EQ(loaded.size(), 10);
  EXPECT_TRUE(loaded.contains("id003"));
  EXPECT_FALSE(loaded.contains("id004"));
  EXPECT_FALSE(loaded.contains("id005"));
  EXPECT_EQ(loaded.find("id003")->vector(), atlas.find("id003")->vector());
  EXPECT_EQ(loaded.find("id003")->responseDb, atlas.find("id003")->responseDb);
  loaded.add("id004", "Amp 4", *atlas.find("id004"));
  ASSERT_TRUE(loaded.save(file).wasOk());
  data = juce::JSON::parse(file);
  EXPECT_EQ(static_cast<int>(data["futureSetting"]), 7);
  EXPECT_EQ(static_cast<int>((*data["items"].getArray())[3]["rating"]), 5);

  ASSERT_TRUE(file.replaceWithText("{\"version\": 1, \"items\": [{"));
  EXPECT_TRUE(loaded.load(file).getErrorMessage().contains("damaged"));
  EXPECT_EQ(loaded.size(), 10);
  EXPECT_TRUE(loaded.load(file.getSiblingFile("not there.json")).failed());
}
