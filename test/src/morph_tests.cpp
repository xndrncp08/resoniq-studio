// Tone Morph (ProcessorMorph.cpp): the rig between two snapshots.
#include "MidiMapper.h"
#include "Processor.h"
#include "live_control_test_helpers.h"

#include <gtest/gtest.h>

#include <limits>

namespace {

// Snapshot 0 and snapshot 1 differ in every kind of control there is.
struct MorphTest : LiveControlTest {
  MorphTest() {
    boost = proc.addFxBlock("boost");
    proc.setMacroAssignment(0, "", "toneBass", 0.0, 10.0);
    settle(0.2f);
    proc.setBlockFxParam(drive, "drive", 2.0);
    proc.setBlockFxParam(delay, "time", 100.0);
    proc.setBlockFxParam(delay, "pingpong", 0.0);
    proc.setBlockParam(delay, "mix", 0.2);
    proc.setBlockParam(drive, "outputGain", 0.4);
    proc.setBlockEqBand(drive, 2, eqBandVar("bell", 200.0, -6.0, 1.0));
    proc.setBlockEqBand(drive, 0, eqBandVar("lowshelf", 100.0, 3.0, 0.7));
    proc.setBlockParam(boost, "enabled", 0.0);
    proc.setBlockParam(boost, "mix", 0.9);
    first = settings();

    proc.selectScene(1);
    settle(0.8f);
    proc.setBlockFxParam(drive, "drive", 9.0);
    proc.setBlockFxParam(delay, "time", 400.0);
    proc.setBlockFxParam(delay, "pingpong", 1.0);
    proc.setBlockParam(delay, "mix", 0.6);
    proc.setBlockParam(drive, "outputGain", 0.6);
    proc.setBlockEqBand(drive, 2, eqBandVar("bell", 3200.0, 6.0, 4.0));
    proc.setBlockEqBand(drive, 0, eqBandVar("lowcut", 80.0, 0.0, 0.7));
    proc.setBlockParam(boost, "enabled", 1.0);
    proc.setBlockParam(boost, "mix", 0.5);
    second = settings();
    proc.selectScene(0);
    EXPECT_EQ(settings(), first);
  }

  void settle(float macro) {
    param("macro1")->setValueNotifyingHost(macro);
    run();
  }
  // Every control of the rig, as the interface sees it.
  juce::String settings() const { return settingsOf(proc); }
  static juce::String settingsOf(const TONE3000Processor& p) {
    const juce::var state = stateOf(p);
    juce::String all;
    for (const auto& item : *state["chain"].getArray())
      all << item["blockId"].toString() << juce::JSON::toString(item["params"], true)
          << juce::JSON::toString(item["fx"]["values"], true) << "\n";
    for (const char* id : {"macro1", "toneBass"})
      all << id << p.parameters.getParameter(id)->getValue() << "\n";
    return all;
  }
  bool isOn(const std::string& id) const { return static_cast<bool>(block(id)["params"]["enabled"]); }
  // A move, and the few milliseconds a switch takes to flip under its mute.
  void morphTo(float position) {
    turn("morph", position);
    run(4);
  }
  int active() const { return static_cast<int>(stateOf(proc)["scenes"]["active"]); }

  std::string boost;
  juce::String first, second;
};

}  // namespace

TEST_F(MorphTest, BothEndsAreTheSnapshots) {
  ASSERT_TRUE(proc.startMorph(0, 1));
  run(4);
  EXPECT_EQ(settings(), first) << "starting where the rig is changes nothing";
  EXPECT_FLOAT_EQ(knob("morph"), 0.0f);
  for (const float detour : {0.37f, 0.999f, 0.001f}) {
    morphTo(detour);
    EXPECT_NE(settings(), first);
    morphTo(1.0f);
    EXPECT_EQ(settings(), second) << detour;
    morphTo(detour);
    morphTo(0.0f);
    EXPECT_EQ(settings(), first) << detour;
  }

  // Started from the snapshot it runs to, it begins at that end.
  ASSERT_TRUE(proc.selectScene(1));
  EXPECT_EQ(settings(), second);
  ASSERT_TRUE(proc.startMorph(0, 1));
  run(4);
  EXPECT_FLOAT_EQ(knob("morph"), 1.0f);
  EXPECT_EQ(settings(), second);

  EXPECT_FALSE(proc.startMorph(0, 0));
  EXPECT_FALSE(proc.startMorph(-1, 1));
  EXPECT_FALSE(proc.startMorph(0, 4));
}

TEST_F(MorphTest, TravelsInTheDomainEachControlIsHeardIn) {
  ASSERT_TRUE(proc.startMorph(0, 1));
  morphTo(0.499f);
  EXPECT_EQ(fx(delay, "pingpong"), 0.0) << "a switch waits for the middle";
  EXPECT_EQ(band(drive, 0)["type"].toString(), juce::String("lowshelf"));
  morphTo(0.5f);
  EXPECT_NEAR(fx(delay, "time"), 200.0, 0.1) << "octaves";
  EXPECT_NEAR(static_cast<double>(band(drive, 2)["freqHz"]), 800.0, 0.1);
  EXPECT_NEAR(static_cast<double>(band(drive, 2)["q"]), 2.0, 1.0e-3);
  EXPECT_NEAR(static_cast<double>(band(drive, 2)["gainDb"]), 0.0, 1.0e-4) << "dB";
  EXPECT_NEAR(param(drive, "outputGain"), 0.5, 1.0e-4) << "even in dB";
  EXPECT_NEAR(param(delay, "mix"), 0.4, 1.0e-4);
  EXPECT_NEAR(fx(drive, "drive"), 5.5, 1.0e-4);
  EXPECT_EQ(fx(delay, "pingpong"), 1.0);
  EXPECT_EQ(band(drive, 0)["type"].toString(), juce::String("lowcut"));
  // The macro knob and the faceplate knob it holds come along together.
  EXPECT_NEAR(knob("macro1"), 0.5, 1.0e-3);
  EXPECT_NEAR(real("toneBass"), 5.0, 2.0e-2);
}

// A block that is on in one snapshot only comes in as mix, from nothing.
TEST_F(MorphTest, ABlocksPowerIsAMixGlide) {
  ASSERT_TRUE(proc.startMorph(0, 1));
  morphTo(0.0f);
  EXPECT_FALSE(isOn(boost));
  EXPECT_NEAR(param(boost, "mix"), 0.9, 1.0e-6) << "the snapshot's own";
  morphTo(0.25f);
  EXPECT_TRUE(isOn(boost));
  EXPECT_NEAR(param(boost, "mix"), 0.125, 1.0e-4) << "a quarter of the way to 0.5";
  morphTo(1.0f);
  EXPECT_TRUE(isOn(boost));
  EXPECT_NEAR(param(boost, "mix"), 0.5, 1.0e-6);
}

TEST_F(MorphTest, ReportsWhatEachControlDoes) {
  EXPECT_EQ(proc.getMorphReport().size(), 0);
  EXPECT_FALSE(stateOf(proc).hasProperty("morph"));
  ASSERT_TRUE(proc.startMorph(0, 1));
  const auto motion = [&](const std::string& blockId, const char* target) {
    const juce::var report = proc.getMorphReport();
    for (const auto& item : *report.getArray())
      if (item["target"].toString() == target && item["blockId"].toString().toStdString() == blockId)
        return item["motion"].toString();
    return juce::String("missing");
  };
  EXPECT_EQ(motion(drive, "fx.drive"), juce::String("morphs"));
  EXPECT_EQ(motion(drive, "eq2.freq"), juce::String("morphs"));
  EXPECT_EQ(motion(boost, "enabled"), juce::String("morphs"));
  EXPECT_EQ(motion(delay, "fx.pingpong"), juce::String("switches"));
  EXPECT_EQ(motion(drive, "eq0.type"), juce::String("switches"));
  EXPECT_EQ(motion(drive, "enabled"), juce::String("identical"));
  EXPECT_EQ(motion(delay, "fx.feedback"), juce::String("identical"));
  EXPECT_EQ(motion("", "toneBass"), juce::String("morphs"));
  const juce::var state = stateOf(proc)["morph"];
  EXPECT_EQ(static_cast<int>(state["from"]), 0);
  EXPECT_EQ(static_cast<int>(state["to"]), 1);
  EXPECT_FLOAT_EQ(static_cast<float>(state["position"]), 0.0f);
}

TEST_F(MorphTest, StoppingKeepsTheSound) {
  EXPECT_FALSE(proc.stopMorph());
  ASSERT_TRUE(proc.startMorph(0, 1));
  morphTo(0.7f);
  const auto blend = settings();
  ASSERT_TRUE(proc.stopMorph());
  run(4);
  EXPECT_EQ(settings(), blend);
  EXPECT_EQ(active(), 1) << "an edit of the nearer snapshot";
  EXPECT_FALSE(stateOf(proc).hasProperty("morph"));
  turn("morph", 0.1f);
  EXPECT_EQ(settings(), blend) << "the knob does nothing now";

  ASSERT_TRUE(proc.selectScene(0));
  EXPECT_EQ(settings(), first) << "the other one is untouched";
  ASSERT_TRUE(proc.selectScene(1));
  EXPECT_EQ(settings(), blend);
}

TEST_F(MorphTest, SelectingASnapshotLeavesWithoutATrace) {
  for (const int target : {0, 1}) {
    ASSERT_TRUE(proc.startMorph(0, 1));
    morphTo(0.4f);
    ASSERT_TRUE(proc.selectScene(target));
    run(4);
    EXPECT_EQ(settings(), target == 0 ? first : second);
    EXPECT_FALSE(stateOf(proc).hasProperty("morph"));
    ASSERT_TRUE(proc.selectScene(1 - target));
    EXPECT_EQ(settings(), target == 0 ? second : first);
  }
}

TEST_F(MorphTest, AHandMoveHoldsUntilThePositionMoves) {
  ASSERT_TRUE(proc.startMorph(0, 1));
  morphTo(0.5f);
  proc.setBlockFxParam(drive, "drive", 1.25);
  run(10);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 1.25);
  morphTo(0.6f);
  EXPECT_NEAR(fx(drive, "drive"), 6.2, 1.0e-3);
  morphTo(1.0f);
  EXPECT_EQ(settings(), second) << "and leaves nothing in the snapshots";
}

TEST_F(MorphTest, UndoTakesBackAMoveAndTheMorph) {
  ASSERT_TRUE(proc.startMorph(0, 1));
  auto* position = param("morph");
  position->beginChangeGesture();
  for (int i = 1; i <= 80; ++i)
    turn("morph", 0.01f * static_cast<float>(i));
  position->endChangeGesture();
  run(4);
  const auto blend = settings();
  letAudioGoIdle();
  ASSERT_TRUE(proc.undoChain());
  run(4);
  EXPECT_EQ(settings(), first);
  EXPECT_FLOAT_EQ(knob("morph"), 0.0f);
  EXPECT_TRUE(stateOf(proc).hasProperty("morph")) << "one step: the drag, not the morph";
  letAudioGoIdle();
  ASSERT_TRUE(proc.redoChain());
  run(4);
  EXPECT_EQ(settings(), blend);
  morphTo(1.0f);
  EXPECT_EQ(settings(), second);

  letAudioGoIdle();
  ASSERT_TRUE(proc.undoChain());
  ASSERT_TRUE(proc.undoChain());
  EXPECT_FALSE(stateOf(proc).hasProperty("morph"));
  EXPECT_EQ(settings(), first);
}

TEST_F(MorphTest, ReopensWhereItWas) {
  ASSERT_TRUE(proc.startMorph(0, 1));
  morphTo(0.3f);
  const auto blend = settings();
  juce::MemoryBlock saved;
  proc.getStateInformation(saved);

  ChainTestProcessor reopened;
  reopened.setPlayConfigDetails(2, 2, kFs, kBlock);
  reopened.prepareToPlay(kFs, kBlock);
  reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
  const auto move = [&](float position) {
    reopened.parameters.getParameter("morph")->setValueNotifyingHost(position);
    processStereo(reopened, std::vector<float>(4 * kBlock, 0.0f), kBlock);
    return settingsOf(reopened);
  };
  EXPECT_EQ(settingsOf(reopened), blend);
  EXPECT_NEAR(reopened.parameters.getParameter("morph")->getValue(), 0.3f, 1.0e-4f);
  EXPECT_EQ(move(1.0f), second);
  EXPECT_EQ(move(0.0f), first);
}

TEST_F(MorphTest, FollowsBlocksThatComeAndGo) {
  ASSERT_TRUE(proc.startMorph(0, 1));
  morphTo(0.5f);
  letAudioGoIdle();
  ASSERT_TRUE(proc.removeChainBlock(drive));
  const std::string late = proc.addFxBlock("chorus");
  const double rate = fx(late, "rate");
  morphTo(1.0f);
  EXPECT_DOUBLE_EQ(fx(delay, "time"), 400.0);
  EXPECT_DOUBLE_EQ(fx(late, "rate"), rate) << "neither snapshot knows it";
  letAudioGoIdle();
  ASSERT_TRUE(proc.undoChain());  // the chorus
  ASSERT_TRUE(proc.undoChain());  // the removal
  morphTo(1.0f);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 9.0) << "back in the morph with its block";
}

TEST_F(MorphTest, SurvivesDamagedSavedData) {
  ASSERT_TRUE(proc.startMorph(0, 1));
  morphTo(0.3f);
  juce::MemoryBlock saved;
  proc.getStateInformation(saved);
  const auto snapshot = juce::ValueTree::readFromData(static_cast<const char*>(saved.getData()) + 4,
                                                      saved.getSize() - 4)
                            .getChildWithName("ChainSnapshot");
  struct Case {
    juce::var from, to, position;
    bool morphs;
  };
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const Case cases[] = {{0, 9, 0.5, false},   {-4, 1, 0.5, false}, {1, 1, 0.5, false},
                        {0, 3, 0.5, false},   {0, 1, nan, true},   {0, 1, 70.0, true},
                        {"x", "y", "z", false}};
  for (const auto& c : cases) {
    auto damaged = snapshot.createCopy();
    auto scenes = damaged.getChildWithName("Scenes");
    ASSERT_TRUE(scenes.isValid());
    scenes.setProperty("morphFrom", c.from, nullptr);
    scenes.setProperty("morphTo", c.to, nullptr);
    scenes.setProperty("morphPosition", c.position, nullptr);
    letAudioGoIdle();
    proc.restoreFromTree(damaged);
    EXPECT_EQ(stateOf(proc).hasProperty("morph"), c.morphs) << c.from.toString();
    EXPECT_TRUE(std::isfinite(knob("morph")));
    morphTo(0.8f);
  }
}

TEST_F(MorphTest, AnExpressionPedalSweepsIt) {
  ASSERT_TRUE(proc.startMorph(0, 1));
  ASSERT_TRUE(proc.midiMapper.setCcMapping("morph", 4));
  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::controllerEvent(1, 4, 127), 0);
  proc.midiMapper.processMidi(midi);
  run(4);
  EXPECT_EQ(settings(), second);
}

// The sweep across a block coming in, an EQ and a gain, at any block size.
TEST(MorphSound, MovesWithoutClicksAndArrivesLevel) {
  for (const int blockSize : {32, 441, 4096}) {
    ChainTestProcessor proc;
    proc.setPlayConfigDetails(2, 2, kFs, blockSize);
    proc.prepareToPlay(kFs, blockSize);
    const auto boost = proc.addFxBlock("boost");
    const auto second = proc.addFxBlock("boost");
    proc.setBlockFxParam(boost, "gain", 18.0);
    proc.setBlockParam(boost, "enabled", 0.0);
    proc.selectScene(1);
    proc.setBlockParam(boost, "enabled", 1.0);
    proc.setBlockParam(boost, "outputGain", 0.6);
    proc.setBlockEqBand(second, 2, eqBandVar("bell", 300.0, 9.0, 1.0));
    proc.setBlockParam(second, "inputGain", 0.4);
    ASSERT_TRUE(proc.startMorph(0, 1));
    const auto [sweep, jump] = smoothnessOf(proc, "morph", blockSize);
    EXPECT_LT(sweep, 2.5f) << blockSize;
    EXPECT_LT(jump, 6.0f) << blockSize;

    // Right beside an end the level is the end's: nothing pops in there.
    const auto level = [&](float position) {
      proc.parameters.getParameter("morph")->setValueNotifyingHost(position);
      const auto out = processStereo(proc, makeSine(48000 / blockSize * blockSize, 220.0, 0.05f),
                                     blockSize)
                           .first;
      return std::sqrt(goertzelPower(out.data() + out.size() / 2, out.size() / 2, 220.0));
    };
    for (const float end : {0.0f, 1.0f}) {
      const double at = level(end), beside = level(end == 0.0f ? 0.002f : 0.998f);
      EXPECT_NEAR(20.0 * std::log10(beside / at), 0.0, 0.3) << end << " @ " << blockSize;
    }
  }
}
