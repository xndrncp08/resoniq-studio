#include "TestSession.h"
#include "studio/recording/RigTimeline.h"
#include "studio/recording/SafeFile.h"

using namespace resoniq;

namespace {

juce::var json(const char* text) { return juce::JSON::parse(text); }

std::unique_ptr<RigTimeline> openTimeline(const juce::File& file) {
  std::unique_ptr<RigTimeline> timeline;
  const auto opened = RigTimeline::open(file, timeline);
  EXPECT_TRUE(opened.wasOk()) << opened.getErrorMessage();
  return timeline;
}

juce::StringArray textOf(const std::vector<RigChange>& changes) {
  juce::StringArray lines;
  for (const auto& c : changes) lines.add(c.text());
  return lines;
}

constexpr juce::int64 kHour = 3600 * 1000, kDay = 24 * kHour;
const juce::Time kNow(2000 * kDay + 13 * kHour);

}  // namespace

TEST(RigTimeline, KeepsVersionsAcrossASaveAndSkipsDuplicates) {
  TempFolder temp;
  const auto file = temp / "rig-versions.json";
  auto timeline = openTimeline(file);
  const auto first = timeline->add(json(R"({"gain": 5, "amp": {"model": "A", "level": 0.1}})"), {}, {}, kNow);
  // The same rig with its fields in another order.
  EXPECT_EQ(timeline->add(json(R"({"amp": {"level": 0.1, "model": "A"}, "gain": 5.0})")), first);
  EXPECT_EQ(timeline->versions().size(), 1u);
  EXPECT_EQ(timeline->add(json(R"({"gain": 5, "amp": {"model": "A", "level": 0.1}})"), "Verse", "neck pickup"), first);
  EXPECT_EQ(timeline->find(first)->label, "Verse");
  const auto named = timeline->add(json(R"({"gain": 5, "amp": {"model": "A", "level": 0.1}})"), "Bridge");
  EXPECT_NE(named, first);
  EXPECT_EQ(timeline->find(first)->label, "Verse");
  const auto second = timeline->add(json(R"({"gain": 6, "amp": {"model": "A", "level": 0.1}})"));
  ASSERT_TRUE(timeline->save().wasOk());

  const auto back = openTimeline(file);
  ASSERT_EQ(back->versions().size(), 3u);
  EXPECT_EQ(back->find(first)->note, "neck pickup");
  EXPECT_EQ(back->find(first)->time, kNow);
  EXPECT_TRUE(compareRigs(back->find(second)->rig, timeline->find(second)->rig).empty());
  EXPECT_TRUE(back->remove(first));
  EXPECT_FALSE(back->remove(first));
  EXPECT_TRUE(back->rename(second, "Loud", {}));
  EXPECT_FALSE(back->rename("nobody", "x", {}));
}

TEST(RigTimeline, RestoringLosesNothingAndGivesACopy) {
  TempFolder temp;
  auto timeline = openTimeline(temp / "t.json");
  auto live = json(R"({"gain": 1})");
  const auto old = timeline->add(live, {}, {}, kNow);
  live.getDynamicObject()->setProperty("gain", 2);  // the version must not follow
  auto restored = timeline->restore(old, live, kNow);
  EXPECT_EQ(static_cast<int>(restored["gain"]), 1);
  ASSERT_EQ(timeline->versions().size(), 2u);
  EXPECT_EQ(static_cast<int>(timeline->versions().back().rig["gain"]), 2);
  restored.getDynamicObject()->setProperty("gain", 3);
  EXPECT_EQ(static_cast<int>(timeline->find(old)->rig["gain"]), 1);
  EXPECT_TRUE(timeline->restore("nobody", live).isVoid());
  EXPECT_EQ(timeline->versions().size(), 2u);
}

TEST(RigTimeline, ThinsOutOldVersionsButNeverNamedOnes) {
  TempFolder temp;
  auto timeline = openTimeline(temp / "t.json");
  juce::StringArray named;
  int gain = 0;
  // Every ten minutes for 100 days, one in 500 with a name.
  for (auto t = kNow.toMilliseconds() - 100 * kDay; t <= kNow.toMilliseconds(); t += kHour / 6) {
    auto* rig = new juce::DynamicObject();
    rig->setProperty("gain", ++gain);
    const auto id = timeline->add(juce::var(rig), gain % 500 == 0 ? "Keeper " + juce::String(gain) : juce::String(), {}, juce::Time(t));
    if (gain % 500 == 0) named.add(id);
  }
  ASSERT_GT(named.size(), 20);
  for (const auto& id : named) EXPECT_NE(timeline->find(id), nullptr);
  int day = 0, month = 0, older = 0;
  for (const auto& v : timeline->versions()) {
    if (v.label.isNotEmpty()) continue;
    const auto age = kNow.toMilliseconds() - v.time.toMilliseconds();
    ++(age < kDay ? day : age < 30 * kDay ? month : older);
  }
  EXPECT_NEAR(day, 20 + 21, 2);   // the newest 20 cover 3 hours, then one an hour
  EXPECT_NEAR(month, 29, 2);
  EXPECT_NEAR(older, 10, 2);
  EXPECT_EQ(static_cast<int>(timeline->versions().back().rig["gain"]), gain);
  EXPECT_TRUE(std::is_sorted(timeline->versions().begin(), timeline->versions().end(), [](const auto& a, const auto& b) { return a.time < b.time; }));
}

TEST(RigTimeline, DescribesWhatChanged) {
  const auto before = json(R"({"name": "Lead", "blocks": [
    {"id": "a", "name": "Screamer", "drive": 4, "on": true},
    {"id": "b", "name": "Amp", "model": "Deluxe"},
    {"id": "c", "name": "Room", "mix": 0.25},
    {"id": "d", "name": "Wah"}], "old": 1})");
  const auto after = json(R"({"name": "Lead", "blocks": [
    {"id": "c", "name": "Room", "mix": 0.3},
    {"id": "a", "name": "Screamer", "drive": 6.5, "on": false},
    {"id": "b", "name": "Amp", "model": "Deluxe"},
    {"id": "e", "name": "Echo", "time": 300}], "fresh": true})");
  const auto lines = textOf(compareRigs(before, after));
  const juce::StringArray wanted{"blocks > Wah removed",
                                 "blocks > Room > mix: 0.25 to 0.3",
                                 "blocks > Screamer > drive: 4 to 6.5",
                                 "blocks > Screamer > on: on to off",
                                 "blocks > Echo added",
                                 "blocks > Room moved from place 3 to 1",
                                 "old removed",
                                 "fresh: on (new)"};
  EXPECT_EQ(lines.joinIntoString("\n"), wanted.joinIntoString("\n"));
  EXPECT_TRUE(compareRigs(before, before.clone()).empty());
  // Lists without ids are compared place by place.
  EXPECT_EQ(textOf(compareRigs(json(R"({"eq": [1, 2, 3]})"), json(R"({"eq": [1, 5]})"))).joinIntoString("|"), "eq > #2: 2 to 5|eq > #3 removed");
  // A change of type counts, even where the text is the same.
  EXPECT_EQ(compareRigs(json(R"({"x": "1"})"), json(R"({"x": 1})")).size(), 1u);
  EXPECT_EQ(compareRigs(json(R"({"x": {}})"), json(R"({"x": []})")).size(), 1u);
}

TEST(RigTimeline, RefusesWhatItCannotReadAndKeepsWhatItDoesNotKnow) {
  TempFolder temp;
  const auto file = temp / "t.json";
  std::unique_ptr<RigTimeline> timeline;
  for (const char* bad : {"{\"versions\": [", "[]", "{\"version\": 2, \"versions\": []}", "{\"versions\": [{\"id\": \"a\"}]}",
                          "{\"versions\": [{\"id\": \"a\", \"time\": 1, \"rig\": 1}, {\"id\": \"a\", \"time\": 1, \"rig\": 1}]}"}) {
    file.replaceWithText(bad);
    EXPECT_TRUE(RigTimeline::open(file, timeline).failed()) << bad;
    EXPECT_EQ(file.loadFileAsString(), bad);
  }
  file.replaceWithText(R"({"version": 1, "colour": "red", "versions": [{"id": "a", "time": 1, "rig": {"x": 1}, "star": 5}]})");
  ASSERT_TRUE(openTimeline(file)->save().wasOk());
  juce::var saved;
  ASSERT_TRUE(rec::readJson(file, saved).wasOk());
  EXPECT_EQ(saved["colour"].toString(), "red");
  EXPECT_EQ(static_cast<int>(saved["versions"][0]["star"]), 5);
}
