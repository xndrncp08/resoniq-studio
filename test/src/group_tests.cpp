// Effect groups: saving a run of blocks under a name and dropping it into a
// chain (ProcessorGroups.cpp).
#include "chain_test_helpers.h"

#include <gtest/gtest.h>

namespace {

struct GroupTest : testing::Test {
  juce::File store = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("group-tests-" + juce::Uuid().toString());
  ChainTestProcessor proc;

  void SetUp() override {
    store.createDirectory();
    proc.setPresetStoreForTesting(store);
  }
  void TearDown() override { store.deleteRecursively(); }
};

// Amp, drive, cabinet with a second microphone.
void seedRig(ChainTestProcessor& proc) {
  juce::ValueTree snapshot("ChainSnapshot"), lane("ChainBlocks");
  lane.appendChild(makeNamBlockTree("amp", 1, 100), nullptr);
  lane.appendChild(makeIrBlockTree("cab", 2, 200), nullptr);
  snapshot.appendChild(lane, nullptr);
  proc.restoreFromTree(snapshot);
  ASSERT_TRUE(waitForChainLoaded(proc));
  const std::string pedal = proc.addFxBlock("overdrive");
  ASSERT_FALSE(pedal.empty());
  LaneIds order;
  const juce::var state = proc.getChainState(-1);
  for (const auto& row : *state["chain"].getArray())
    if (const auto id = row["blockId"].toString().toStdString(); id != pedal)
      order.push_back(id);
  order.insert(order.begin() + 1, pedal);
  ASSERT_TRUE(proc.reorderChainBlocks(order));
  ASSERT_TRUE(proc.setBlockParam("amp", "inputGain", 0.6));
  ASSERT_FALSE(proc.loadCabMicFile("cab", -1, testFile("cab-ir-test-2.wav")).hasProperty("error"));
}

std::vector<juce::String> titles(const TONE3000Processor& proc, const char* lane = "chain") {
  std::vector<juce::String> out;
  const juce::var state = proc.getChainState(-1);
  for (const auto& row : *state[lane].getArray())
    out.push_back(row["kind"].toString() == "insert" ? juce::String("+")
                                                      : row["tone"]["title"].toString());
  return out;
}

std::string idAt(const TONE3000Processor& proc, int index) {
  return proc.getChainState(-1)["chain"][index]["blockId"].toString().toStdString();
}

}  // namespace

TEST_F(GroupTest, SavesARunAndDropsItIn) {
  seedRig(proc);
  const auto rig = titles(proc);
  ASSERT_EQ(rig.size(), 5u);

  // Either end first, empty slots inside the run left out.
  const juce::var group = proc.saveGroup(" Crunch ", idAt(proc, 3), idAt(proc, 1));
  EXPECT_EQ(group["name"].toString(), juce::String("Crunch"));
  ASSERT_EQ(proc.getGroups().size(), 1);
  EXPECT_EQ(proc.getGroups()[0]["id"], group["id"]);

  // In front of everything, as one undo step, under ids of their own.
  ASSERT_TRUE(proc.insertGroup(group["id"].toString(), "left", 0));
  EXPECT_EQ(titles(proc), (std::vector<juce::String>{rig[1], rig[2], rig[0], rig[1], rig[2], "+"}));
  EXPECT_NE(idAt(proc, 0), idAt(proc, 3));
  EXPECT_NE(idAt(proc, 1), "cab");
  EXPECT_EQ(proc.getChainState(-1)["chain"][1]["mics"].size(), 2);
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(titles(proc), rig);

  // Onto the free slots: they are filled, and what follows stays put.
  ASSERT_TRUE(proc.insertGroup(group["id"].toString(), "left", 3));
  EXPECT_EQ(titles(proc), (std::vector<juce::String>{rig[0], rig[1], rig[2], rig[1], rig[2], "+"}));
}

// The files are inside: a group sounds the same in a rig that never had them.
TEST_F(GroupTest, SoundsTheSameElsewhere) {
  proc.setPlayConfigDetails(2, 2, kFs, 512);
  proc.prepareToPlay(kFs, 512);
  seedRig(proc);
  const juce::String id = proc.saveGroup("Whole rig", "amp", "cab")["id"].toString();

  ChainTestProcessor other;
  other.setPresetStoreForTesting(store);
  other.setPlayConfigDetails(2, 2, kFs, 512);
  other.prepareToPlay(kFs, 512);
  ASSERT_TRUE(other.insertGroup(id, "left", 0));
  for (auto* p : {&proc, &other}) {
    ASSERT_TRUE(waitForChainLoaded(*p));
    for (int tries = 0; tries < 300 &&
                        static_cast<bool>(p->getChainState(-1)["chain"][2]["micsBuilding"]);
         ++tries)
      juce::Thread::sleep(20);
  }
  const auto in = makeNoise(200 * 512, 5, 0.1f);
  processStereo(proc, in);
  processStereo(other, in);
  const auto a = processStereo(proc, in).first, b = processStereo(other, in).first;
  float loudest = 0.0f;
  for (size_t i = 48000; i < a.size(); ++i) {
    ASSERT_NEAR(a[i], b[i], 1.0e-4f) << i;
    loudest = std::max(loudest, std::abs(a[i]));
  }
  EXPECT_GT(loudest, 1.0e-3f);
}

TEST_F(GroupTest, RenamesOverwritesAndDeletes) {
  seedRig(proc);
  const juce::String id = proc.saveGroup("One", "amp", "amp")["id"].toString();
  EXPECT_FALSE(proc.renameGroup(id, "  "));
  ASSERT_TRUE(proc.renameGroup(id, "Two"));
  EXPECT_EQ(proc.getGroups()[0]["name"].toString(), juce::String("Two"));
  // The same name again updates that group.
  EXPECT_EQ(proc.saveGroup("two", "cab", "cab")["id"].toString(), id);
  ASSERT_EQ(proc.getGroups().size(), 1);
  ASSERT_TRUE(proc.insertGroup(id, "left", 0));
  EXPECT_EQ(titles(proc)[0], juce::String("Test IR"));
  // Presets don't show them, nor the other way round.
  EXPECT_FALSE(proc.loadPreset(id));
  ASSERT_TRUE(proc.savePreset("Rig").isObject());
  EXPECT_EQ(proc.getGroups().size(), 1);
  ASSERT_TRUE(proc.deleteGroup(id));
  EXPECT_FALSE(proc.deleteGroup(id));
  EXPECT_EQ(proc.getGroups().size(), 0);
}

TEST_F(GroupTest, RefusesWhatIsNoGroup) {
  seedRig(proc);
  const auto rig = titles(proc);
  EXPECT_TRUE(proc.saveGroup("", "amp", "cab").isVoid());
  EXPECT_TRUE(proc.saveGroup("Gone", "amp", "nobody").isVoid());
  EXPECT_TRUE(proc.saveGroup("Slots", idAt(proc, 3), idAt(proc, 4)).isVoid());
  EXPECT_FALSE(proc.insertGroup("user:nothing", "left", 0));
  const juce::String id = proc.saveGroup("Fine", "amp", "cab")["id"].toString();
  EXPECT_FALSE(proc.insertGroup(id, "right", 0)) << "there is no right chain in mono";
  EXPECT_EQ(titles(proc), rig);
}

// A run lies in one chain.
TEST_F(GroupTest, StaysWithinAChain) {
  seedStereoChains(proc, {"a", "b"}, {"c"});
  ASSERT_TRUE(waitForChainLoaded(proc));
  EXPECT_TRUE(proc.saveGroup("Across", "a", "c").isVoid());
  const juce::String id = proc.saveGroup("Left", "a", "b")["id"].toString();
  ASSERT_TRUE(proc.insertGroup(id, "right", 1));
  EXPECT_EQ(titles(proc, "chainRight").size(), 5u);
  EXPECT_EQ(titles(proc, "chainRight")[2], juce::String("Test IR"));
}
