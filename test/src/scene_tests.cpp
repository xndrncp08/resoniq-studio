// Scenes: four settings of one rig (ProcessorScenes.cpp).
//
// Edits stay in the scene they were made in, a new scene starts as a copy,
// switching reloads nothing and lets echoes ring, and scenes travel with
// saves and undo.
#include "MidiMapper.h"
#include "Processor.h"
#include "chain_test_helpers.h"

#include <gtest/gtest.h>
#include <juce_events/juce_events.h>

namespace {

constexpr int kBlock = 512;

struct SceneTest : ::testing::Test {
  SceneTest() {
    proc.setPlayConfigDetails(2, 2, kFs, kBlock);
    proc.prepareToPlay(kFs, kBlock);
    drive = proc.addFxBlock("overdrive");
    delay = proc.addFxBlock("delay");
  }
  juce::var block(int i) const { return proc.getChainState(-1)["chain"][i]; }
  double value(int i, const char* param) const {
    return static_cast<double>(block(i)["fx"]["values"][param]);
  }
  bool enabled(int i) const { return static_cast<bool>(block(i)["params"]["enabled"]); }
  int active() const { return static_cast<int>(proc.getChainState(-1)["scenes"]["active"]); }

  ChainTestProcessor proc;
  std::string drive, delay;
};

}  // namespace

TEST_F(SceneTest, KeepsEachScenesOwnSettings) {
  proc.setBlockFxParam(drive, "drive", 2.0);
  ASSERT_TRUE(proc.selectScene(1));
  EXPECT_DOUBLE_EQ(value(0, "drive"), 2.0) << "a new scene starts as a copy";
  proc.setBlockFxParam(drive, "drive", 9.0);
  proc.setBlockParam(delay, "enabled", 0.0);
  proc.setBlockParam(delay, "mix", 0.8);
  proc.setBlockEqBand(drive, 2, eqBandVar("bell", 700.0, 6.0, 1.0));

  ASSERT_TRUE(proc.selectScene(0));
  EXPECT_DOUBLE_EQ(value(0, "drive"), 2.0);
  EXPECT_TRUE(enabled(1));
  EXPECT_NEAR(static_cast<double>(block(1)["params"]["mix"]), 0.35, 1.0e-6);
  EXPECT_DOUBLE_EQ(static_cast<double>(block(0)["params"]["eq"]["bands"][2]["gainDb"]), 0.0);

  ASSERT_TRUE(proc.selectScene(1));
  EXPECT_DOUBLE_EQ(value(0, "drive"), 9.0);
  EXPECT_FALSE(enabled(1));
  EXPECT_DOUBLE_EQ(static_cast<double>(block(0)["params"]["eq"]["bands"][2]["gainDb"]), 6.0);
  EXPECT_FALSE(proc.selectScene(4));
  EXPECT_FALSE(proc.selectScene(-1));
}

TEST_F(SceneTest, FollowsBlocksThatComeAndGo) {
  proc.selectScene(1);
  proc.setBlockFxParam(drive, "drive", 9.0);
  proc.selectScene(0);
  const std::string boost = proc.addFxBlock("boost");
  proc.setBlockFxParam(boost, "gain", 15.0);
  proc.removeChainBlock(delay);
  ASSERT_TRUE(proc.selectScene(1));  // stored before the boost, with the delay
  EXPECT_DOUBLE_EQ(value(0, "drive"), 9.0);
  const juce::var state = proc.getChainState(-1);
  bool found = false;
  for (const auto& item : *state["chain"].getArray()) {
    EXPECT_NE(item["blockId"].toString(), juce::String(delay));
    if (item["blockId"].toString() == juce::String(boost)) {
      found = true;
      EXPECT_DOUBLE_EQ(static_cast<double>(item["fx"]["values"]["gain"]), 15.0);
    }
  }
  EXPECT_TRUE(found);
}

TEST_F(SceneTest, TravelsWithSavesAndUndo) {
  proc.setBlockFxParam(drive, "drive", 2.0);
  proc.selectScene(2);
  proc.setBlockFxParam(drive, "drive", 9.0);
  proc.renameScene(2, " Solo ");
  juce::MemoryBlock saved;
  proc.getStateInformation(saved);

  ChainTestProcessor reopened;
  reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
  const auto driveOf = [](TONE3000Processor& p) {
    return static_cast<double>(p.getChainState(-1)["chain"][0]["fx"]["values"]["drive"]);
  };
  EXPECT_EQ(static_cast<int>(reopened.getChainState(-1)["scenes"]["active"]), 2);
  EXPECT_EQ(reopened.getChainState(-1)["scenes"]["names"][2].toString(), juce::String("Solo"));
  EXPECT_DOUBLE_EQ(driveOf(reopened), 9.0);
  reopened.selectScene(0);
  EXPECT_DOUBLE_EQ(driveOf(reopened), 2.0);
  reopened.selectScene(2);
  EXPECT_DOUBLE_EQ(driveOf(reopened), 9.0);

  // Undoing a switch brings back both the settings and the scene they are.
  proc.selectScene(0);
  EXPECT_DOUBLE_EQ(driveOf(proc), 2.0);
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(active(), 2);
  EXPECT_DOUBLE_EQ(driveOf(proc), 9.0);

  ASSERT_TRUE(proc.resetToDefault());
  EXPECT_EQ(active(), 0);
}

// No mute and no reload: an echo already in the air is heard after the switch.
TEST_F(SceneTest, EchoesRingThroughASwitch) {
  proc.setBlockParam(drive, "enabled", 0.0);
  proc.setBlockFxParam(delay, "time", 400.0);
  proc.setBlockParam(delay, "mix", 1.0);
  proc.selectScene(1);
  proc.setBlockParam(drive, "enabled", 1.0);
  proc.selectScene(0);
  processStereo(proc, std::vector<float>(48000, 0.0f), kBlock);

  auto note = makeSine(9728, 220.0, 0.25f);  // 200 ms
  processStereo(proc, note, kBlock);
  ASSERT_TRUE(proc.selectScene(1));
  EXPECT_FALSE(proc.isChainEditFadeHeld());
  const auto after = processStereo(proc, std::vector<float>(24064, 0.0f), kBlock).first;
  float peak = 0.0f;
  for (size_t i = 10000; i < 18000; ++i)
    peak = std::max(peak, std::abs(after[i]));
  EXPECT_GT(peak, 0.1f);
}

TEST_F(SceneTest, AFootswitchSelectsThem) {
  auto& midi = proc.midiMapper;
  ASSERT_TRUE(midi.setCcMapping("scene3", 80));
  EXPECT_FALSE(midi.setCcMapping("scene5", 81));
  juce::MidiBuffer stomp;
  stomp.addEvent(juce::MidiMessage::controllerEvent(1, 80, 127), 0);
  juce::AudioBuffer<float> audio(2, kBlock);
  audio.clear();
  proc.processBlock(audio, stomp);
  const auto deadline = juce::Time::getMillisecondCounter() + 2000;
  while (active() != 2 && juce::Time::getMillisecondCounter() < deadline)
    juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
  EXPECT_EQ(active(), 2);
}

TEST_F(SceneTest, FootswitchesWalkThem) {
  auto& midi = proc.midiMapper;
  ASSERT_TRUE(midi.setCcMapping("sceneNext", 80));
  ASSERT_TRUE(midi.setCcMapping("scenePrevious", 81));
  const auto stomp = [&](int number) {
    juce::MidiBuffer events;
    events.addEvent(juce::MidiMessage::controllerEvent(1, number, 127), 0);
    events.addEvent(juce::MidiMessage::controllerEvent(1, number, 0), 1);
    midi.processMidi(events);
  };
  const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(20); };
  stomp(80);
  pump();
  EXPECT_EQ(active(), 1);
  stomp(81);
  stomp(81);
  pump();
  EXPECT_EQ(active(), 3) << "two quick ones are two steps, round the end";
  stomp(80);
  pump();
  EXPECT_EQ(active(), 0);
}

TEST_F(SceneTest, TappingSetsTheDelays) {
  const std::string second = proc.addFxBlock("delay");
  const auto time = [&] { return value(1, "time"); };
  const double before = time();
  EXPECT_DOUBLE_EQ(proc.tapTempo(1000.0), 0.0);
  EXPECT_DOUBLE_EQ(time(), before) << "one tap is no tempo";
  EXPECT_DOUBLE_EQ(proc.tapTempo(1500.0), 500.0);
  EXPECT_DOUBLE_EQ(time(), 500.0);
  EXPECT_DOUBLE_EQ(value(2, "time"), 500.0) << "every delay";
  EXPECT_DOUBLE_EQ(proc.tapTempo(1530.0), 0.0) << "a switch that bounces";
  EXPECT_DOUBLE_EQ(proc.tapTempo(1980.0), 490.0) << "the mean evens a foot out";
  // Clearly another tempo: it doesn't drag the old one along.
  EXPECT_DOUBLE_EQ(proc.tapTempo(2280.0), 300.0);
  EXPECT_DOUBLE_EQ(proc.tapTempo(9000.0), 0.0) << "after a pause, from the start";
  EXPECT_DOUBLE_EQ(time(), 300.0);
  EXPECT_DOUBLE_EQ(value(0, "drive"), 4.0);

  // The run of taps is one undo step.
  ASSERT_TRUE(proc.undoChain());
  EXPECT_DOUBLE_EQ(time(), before);

  // Two stomps through the mapper, as far apart as they were played.
  ASSERT_TRUE(proc.midiMapper.setCcMapping("tapTempo", 90));
  juce::MidiBuffer stomp;
  stomp.addEvent(juce::MidiMessage::controllerEvent(1, 90, 127), 0);
  stomp.addEvent(juce::MidiMessage::controllerEvent(1, 90, 0), 1);
  const double first = juce::Time::getMillisecondCounterHiRes();
  proc.midiMapper.processMidi(stomp);
  juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
  const double apart = juce::Time::getMillisecondCounterHiRes() - first;
  proc.midiMapper.processMidi(stomp);
  juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
  EXPECT_NEAR(time(), apart, 5.0);
}
