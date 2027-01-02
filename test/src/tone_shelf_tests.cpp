// What the app holds of captures and cabinets (ToneShelf.h): found in presets
// and folders, once each, measured as they are, and heard without a network.
#include "AppData.h"
#include "PresetManager.h"
#include "Processor.h"
#include "ToneShelf.h"
#include "chain_test_helpers.h"
#include "studio/analysis/ToneAtlas.h"

#include <gtest/gtest.h>

namespace {

struct Folder {
  juce::File dir = juce::File::createTempFile("shelf");
  Folder() { dir.createDirectory(); }
  ~Folder() { dir.deleteRecursively(); }
  juce::File copy(const char* name, const juce::String& as) const {
    const auto to = dir.getChildFile(as);
    to.getParentDirectory().createDirectory();
    testFile(name).copyFileTo(to);
    return to;
  }
};

const std::atomic<bool> kGoOn{false};

std::unique_ptr<ToneShelf> shelfOver(const juce::File& presets, const juce::File& factory = {}) {
  auto shelf = makeToneShelf(PresetManager(presets, factory), [] { return juce::ValueTree(); });
  shelf->look();
  return shelf;
}

const ToneShelf::Held* titled(const std::vector<ToneShelf::Held>& all, const juce::String& title) {
  for (const auto& h : all)
    if (h.title == title) return &h;
  return nullptr;
}

}  // namespace

TEST(ToneShelfTest, FindsWhatAFolderHoldsOnce) {
  Folder folder, presets;
  folder.copy("a2-amp-test.nam", "Amp.nam");
  folder.copy("cab-ir-test.wav", "deep/Cab.wav");
  folder.copy("cab-ir-test.wav", "deep/Cab again.wav");
  folder.copy("reverb-ir-mono-test.wav", "Hall.wav");  // a room is no cabinet
  folder.dir.getChildFile("Broken.wav").replaceWithText("not a sound");
  auto shelf = shelfOver(presets.dir);
  const juce::StringArray folders{folder.dir.getFullPathName()};
  auto all = shelf->list(folders, kGoOn);
  ASSERT_EQ(all.size(), 2u);
  const auto* amp = titled(all, "Amp");
  ASSERT_NE(amp, nullptr);
  EXPECT_FALSE(amp->cabinet);
  EXPECT_EQ(amp->place, folder.dir.getFileName());

  // A new name is no new tone, and new contents are.
  const auto id = amp->id;
  folder.dir.getChildFile("Amp.nam").moveFileTo(folder.dir.getChildFile("Renamed.nam"));
  all = shelf->list(folders, kGoOn);
  ASSERT_NE(titled(all, "Renamed"), nullptr);
  EXPECT_EQ(titled(all, "Renamed")->id, id);
  const auto indexed = *titled(all, "Renamed");
  folder.copy("a2-am-test-2.nam", "Renamed.nam");
  EXPECT_TRUE(shelf->open(indexed).bytes.empty());
  all = shelf->list(folders, kGoOn);
  EXPECT_NE(titled(all, "Renamed")->id, id);
}

TEST(ToneShelfTest, MeasuresAnAmpAndACabinet) {
  Folder folder, presets;
  folder.copy("a2-amp-test.nam", "Amp.nam");
  folder.copy("cab-ir-test.wav", "Cab.wav");
  folder.dir.getChildFile("Not one.nam").replaceWithText("{\"architecture\":\"none\"}");
  auto shelf = shelfOver(presets.dir);
  const auto all = shelf->list({folder.dir.getFullPathName()}, kGoOn);
  ASSERT_EQ(all.size(), 3u);
  for (const auto& held : all) {
    const auto contents = shelf->open(held);
    if (held.title == "Not one") {
      // The engine will not take it, so there is nothing to measure either.
      const auto f = shelf->measure(held, contents, kGoOn);
      EXPECT_FALSE(f.valid);
      EXPECT_TRUE(f.problem.isNotEmpty());
      continue;
    }
    ASSERT_FALSE(contents.bytes.empty()) << held.title;
    const auto once = shelf->measure(held, contents, kGoOn), twice = shelf->measure(held, contents, kGoOn);
    ASSERT_TRUE(once.valid) << once.problem;
    EXPECT_EQ(once.vector(), twice.vector());
    const std::atomic<bool> stop{true};
    const auto start = juce::Time::getMillisecondCounter();
    shelf->measure(held, contents, stop);
    EXPECT_LT(juce::Time::getMillisecondCounter() - start, 2000u);
  }
}

TEST(ToneShelfTest, PutsTheShippedPresetsOnAMap) {
  const auto shipped = juce::File(T3K_TEST_FILES_DIR).getParentDirectory().getParentDirectory().getChildFile("resources/factory-presets");
  if (!shipped.isDirectory()) GTEST_SKIP() << "no shipped presets in this checkout";
  Folder presets;
  auto shelf = shelfOver(presets.dir, shipped);
  const auto all = shelf->list({}, kGoOn);
  resoniq::ToneAtlas atlas[2];
  int cabinets = 0;
  const auto start = juce::Time::getMillisecondCounterHiRes();
  for (const auto& held : all) {
    EXPECT_TRUE(held.title.isNotEmpty());
    EXPECT_TRUE(held.place.isNotEmpty());
    const auto f = shelf->measure(held, shelf->open(held), kGoOn);
    EXPECT_TRUE(f.valid) << held.title << ": " << f.problem;
    atlas[held.cabinet ? 1 : 0].add(held.id, held.title, f);
    cabinets += held.cabinet ? 1 : 0;
  }
  RecordProperty("ms_each", static_cast<int>((juce::Time::getMillisecondCounterHiRes() - start) / static_cast<double>(std::max<size_t>(1, all.size()))));
  std::cout << all.size() << " tones, " << cabinets << " of them cabinets, "
            << (juce::Time::getMillisecondCounterHiRes() - start) / static_cast<double>(std::max<size_t>(1, all.size())) << " ms each\n";
  EXPECT_GT(all.size(), 5u);
  EXPECT_GT(cabinets, 0);
  EXPECT_EQ(atlas[0].map().places.size() + atlas[1].map().places.size(), all.size());
}

TEST(ToneShelfTest, OneOffTheShelfIsHeardWithoutANetwork) {
  Folder folder, presets;
  folder.copy("cab-ir-test.wav", "Cab.wav");
  auto shelf = shelfOver(presets.dir);
  const auto all = shelf->list({folder.dir.getFullPathName()}, kGoOn);
  ASSERT_EQ(all.size(), 1u);
  auto contents = shelf->open(all.front());
  // As a tone of the catalog would be, with its file out of reach.
  auto tone = juce::JSON::parse(contents.tone);
  tone.getDynamicObject()->removeProperty("local");
  tone["models"][0].getDynamicObject()->setProperty("model_url", "https://nowhere.invalid/cab.wav");

  ChainTestProcessor proc;
  proc.prepareToPlay(48000.0, 256);
  juce::String slot;
  // The state is a value: it has to outlive the look into it.
  const juce::var before = proc.getChainState(-1);
  for (const auto& item : *before["chain"].getArray())
    if (slot.isEmpty() && item["kind"].toString() == "insert") slot = item["blockId"].toString();
  ASSERT_TRUE(proc.beginAudition(juce::JSON::toString(tone), slot.toStdString(), contents.bytes));
  bool loaded = false;
  for (int i = 0; i < 1000 && !loaded; ++i) {
    juce::Thread::sleep(10);
    const juce::var state = proc.getChainState(-1);
    for (const auto& item : *state["chain"].getArray()) {
      ASSERT_FALSE(static_cast<bool>(item["loadFailed"]));
      loaded = loaded || (item["kind"].toString() == "tone" && static_cast<bool>(item["loaded"]));
    }
  }
  EXPECT_TRUE(loaded);
  EXPECT_TRUE(proc.commitAudition());

  // What was there and is gone cannot be opened, and says so.
  folder.dir.getChildFile("Cab.wav").deleteFile();
  EXPECT_TRUE(shelf->open(all.front()).bytes.empty());
}
