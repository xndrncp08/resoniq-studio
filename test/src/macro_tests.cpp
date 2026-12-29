// Macros (ProcessorMacros.cpp): one knob moving up to eight controls. The
// rules these pin are written down in plugin/docs/macros.md.
#include "MidiMapper.h"
#include "Processor.h"
#include "live_control_test_helpers.h"

#include <gtest/gtest.h>

#include <atomic>
#include <limits>
#include <thread>

#if JUCE_MAC
// libsystem_malloc calls this for every allocation and free while it is set.
extern "C" {
using MallocLogger = void(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);
extern MallocLogger* malloc_logger;
}
#endif

namespace {

struct MacroTest : LiveControlTest {
  juce::var macro(int i) const { return stateOf(proc)["macros"][i]; }
  int numHeld(int i) const { return macro(i)["assignments"].size(); }
};

juce::MidiBuffer cc(int number, int value) {
  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::controllerEvent(1, number, value), 0);
  return midi;
}

}  // namespace

TEST_F(MacroTest, MovesEverythingItHoldsAlongItsRangeAndCurve) {
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 2.0, 8.0));
  ASSERT_TRUE(proc.setMacroAssignment(0, delay, "mix", 0.9, 0.1));  // inverted
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "eq2.freq", 200.0, 3200.0, "log"));
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "eq2.gain", -6.0, 6.0, "s"));
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "outputGain", 0.2, 0.7));
  ASSERT_TRUE(proc.setMacroAssignment(0, delay, "enabled", 0.0, 1.0));
  ASSERT_TRUE(proc.setMacroAssignment(0, "", "toneBass", 3.0, 8.0));

  turn("macro1", 0.5f);
  EXPECT_NEAR(fx(drive, "drive"), 5.0, 1.0e-4);
  EXPECT_NEAR(param(delay, "mix"), 0.5, 1.0e-4);
  EXPECT_NEAR(static_cast<double>(band(drive, 2)["freqHz"]), 800.0, 0.5) << "two octaves of four";
  EXPECT_NEAR(static_cast<double>(band(drive, 2)["gainDb"]), 0.0, 1.0e-4);
  EXPECT_NEAR(param(drive, "outputGain"), 0.45, 1.0e-4);
  EXPECT_NEAR(real("toneBass"), 5.5, 1.0e-2);
  turn("macro1", 0.25f);
  EXPECT_NEAR(static_cast<double>(band(drive, 2)["gainDb"]), -6.0 + 12.0 * 0.15625, 1.0e-4);
  EXPECT_FALSE(static_cast<bool>(block(delay)["params"]["enabled"]));

  turn("macro1", 1.0f);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 8.0);
  EXPECT_FLOAT_EQ(static_cast<float>(param(delay, "mix")), 0.1f);
  EXPECT_DOUBLE_EQ(static_cast<double>(band(drive, 2)["freqHz"]), 3200.0);
  EXPECT_TRUE(static_cast<bool>(block(delay)["params"]["enabled"]));
  turn("macro1", 0.0f);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 2.0);
  EXPECT_FLOAT_EQ(static_cast<float>(param(delay, "mix")), 0.9f);
  EXPECT_DOUBLE_EQ(static_cast<double>(band(drive, 2)["freqHz"]), 200.0);
  EXPECT_NEAR(real("toneBass"), 3.0, 1.0e-2);
}

// The last one to move wins.
TEST_F(MacroTest, AHandMoveHoldsUntilTheKnobMovesAgain) {
  const double before = fx(drive, "drive");
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 2.0, 8.0));
  run(3);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), before) << "assigning alone moves nothing";

  turn("macro1", 0.5f);
  proc.setBlockFxParam(drive, "drive", 9.5);
  run(10);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 9.5) << "the macro doesn't pull it back";
  EXPECT_FLOAT_EQ(knob("macro1"), 0.5f);
  turn("macro1", 0.6f);
  EXPECT_NEAR(fx(drive, "drive"), 5.6, 1.0e-3);
}

TEST_F(MacroTest, RefusesWhatItCannotHold) {
  constexpr double nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(proc.setMacroAssignment(-1, drive, "mix", 0.0, 1.0));
  EXPECT_FALSE(proc.setMacroAssignment(8, drive, "mix", 0.0, 1.0));
  EXPECT_FALSE(proc.setMacroAssignment(0, "nobody", "mix", 0.0, 1.0));
  EXPECT_FALSE(proc.setMacroAssignment(0, drive, "nothing", 0.0, 1.0));
  EXPECT_FALSE(proc.setMacroAssignment(0, drive, "eq9.gain", 0.0, 1.0));
  EXPECT_FALSE(proc.setMacroAssignment(0, drive, "fx.time", 0.0, 1.0)) << "a delay's";
  EXPECT_FALSE(proc.setMacroAssignment(0, drive, "mix", nan, 1.0));
  for (const char* id : {"macro2", "morph", "osFactor", "chainPanLinked", "nothing"})
    EXPECT_FALSE(proc.setMacroAssignment(0, "", id, 0.0, 1.0)) << id;
  ASSERT_TRUE(proc.undoChain());
  EXPECT_TRUE(block(delay).isVoid()) << "a refusal leaves no undo step: this one was the delay's";
  ASSERT_TRUE(proc.redoChain());

  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "mix", -3.0, 7.0));
  EXPECT_FLOAT_EQ(static_cast<float>(macro(0)["assignments"][0]["min"]), 0.0f);
  EXPECT_FLOAT_EQ(static_cast<float>(macro(0)["assignments"][0]["max"]), 1.0f);
  // Again: a new range, not a second assignment.
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "mix", 0.2, 0.4, "s"));
  ASSERT_EQ(numHeld(0), 1);
  EXPECT_EQ(macro(0)["assignments"][0]["curve"].toString(), juce::String("s"));

  for (int i = 0; i < 6; ++i)
    ASSERT_TRUE(proc.setMacroAssignment(0, drive, "eq" + juce::String(i) + ".gain", 0.0, 6.0));
  ASSERT_TRUE(proc.setMacroAssignment(0, delay, "mix", 0.0, 1.0));
  EXPECT_FALSE(proc.setMacroAssignment(0, delay, "inputGain", 0.0, 1.0)) << "the ninth";
  proc.removeChainBlock(delay);
  EXPECT_TRUE(proc.setMacroAssignment(0, "", "toneMid", 0.0, 10.0)) << "its place is free again";
  EXPECT_EQ(numHeld(0), 8);
}

// Every target the list offers can be assigned, and lands on both ends.
TEST_F(MacroTest, ListsItsTargets) {
  const juce::var targets = proc.getMacroTargets();
  ASSERT_GT(targets.size(), 50);
  for (const auto& t : *targets.getArray()) {
    const auto id = t["target"].toString();
    const auto blockId = t["blockId"].toString().toStdString();
    ASSERT_TRUE(proc.setMacroAssignment(3, blockId, id, t["min"], t["max"])) << id;
    turn("macro4", 1.0f);
    const auto now = [&] {
      const juce::var all = proc.getMacroTargets();
      for (const auto& each : *all.getArray())
        if (each["target"] == t["target"] && each["blockId"] == t["blockId"])
          return static_cast<double>(each["value"]);
      return -1.0e9;
    };
    const double range = static_cast<double>(t["max"]) - static_cast<double>(t["min"]);
    EXPECT_NEAR(now(), static_cast<double>(t["max"]), range * 1.0e-4) << id;
    turn("macro4", 0.0f);
    EXPECT_NEAR(now(), static_cast<double>(t["min"]), range * 1.0e-4) << id;
    ASSERT_TRUE(proc.removeMacroAssignment(3, blockId, id)) << id;
  }
  EXPECT_FALSE(proc.removeMacroAssignment(3, drive, "mix")) << "nothing left to remove";
}

TEST_F(MacroTest, AssignmentsFollowTheirBlock) {
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 2.0, 8.0));
  ASSERT_TRUE(proc.setMacroAssignment(1, delay, "mix", 0.0, 1.0));
  std::vector<std::string> order;
  const juce::var state = stateOf(proc);
  for (const auto& item : *state["chain"].getArray())
    order.push_back(item["blockId"].toString().toStdString());
  std::swap(order[0], order[1]);
  ASSERT_TRUE(proc.reorderChainBlocks(order));
  letAudioGoIdle();
  turn("macro1", 1.0f);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 8.0);

  letAudioGoIdle();
  const std::string copy = proc.duplicateChainBlock(drive, "left", 2);
  ASSERT_FALSE(copy.empty());
  EXPECT_EQ(numHeld(0), 2);
  turn("macro1", 0.0f);
  EXPECT_DOUBLE_EQ(fx(copy, "drive"), 2.0);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 2.0);

  letAudioGoIdle();
  ASSERT_TRUE(proc.removeChainBlock(drive));
  EXPECT_EQ(numHeld(0), 1);
  turn("macro1", 1.0f);
  EXPECT_DOUBLE_EQ(fx(copy, "drive"), 8.0) << "the copy's is its own";
  letAudioGoIdle();
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(numHeld(0), 2) << "and undo brings the assignment back with the block";
}

TEST_F(MacroTest, AKnobDragIsOneUndoStep) {
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 2.0, 8.0));
  ASSERT_TRUE(proc.setMacroAssignment(0, "", "toneBass", 0.0, 10.0));
  turn("macro1", 0.5f);  // no gesture: automation leaves no steps
  auto* macro1 = param("macro1");
  macro1->beginChangeGesture();
  for (int i = 0; i <= 200; ++i)
    turn("macro1", 0.5f + 0.0025f * static_cast<float>(i));
  macro1->endChangeGesture();
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 8.0);

  letAudioGoIdle();
  ASSERT_TRUE(proc.undoChain());
  EXPECT_FLOAT_EQ(knob("macro1"), 0.5f);
  EXPECT_NEAR(fx(drive, "drive"), 5.0, 1.0e-4);
  EXPECT_NEAR(real("toneBass"), 5.0, 1.0e-2) << "a faceplate knob it holds goes along";
  run(3);
  EXPECT_NEAR(fx(drive, "drive"), 5.0, 1.0e-4) << "and the way back is not a turn of the knob";
  letAudioGoIdle();
  ASSERT_TRUE(proc.redoChain());
  EXPECT_FLOAT_EQ(knob("macro1"), 1.0f);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 8.0);
  EXPECT_NEAR(real("toneBass"), 10.0, 1.0e-2);

  // One step for the drag: the next is the assignment before it.
  letAudioGoIdle();
  ASSERT_TRUE(proc.undoChain());
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(numHeld(0), 1);

  // A knob that was only touched leaves none.
  proc.setMacroAssignment(0, "", "toneBass", 0.0, 10.0);
  macro1->beginChangeGesture();
  macro1->endChangeGesture();
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(numHeld(0), 1);
}

// Without a gesture and with no audio running, the knob still works.
TEST_F(MacroTest, WorksWhileNoAudioRuns) {
  letAudioGoIdle();
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 2.0, 8.0));
  param("macro1")->setValueNotifyingHost(1.0f);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 8.0);
}

TEST_F(MacroTest, EachSnapshotKeepsItsKnobsAndWhatTheyHold) {
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 2.0, 8.0));
  ASSERT_TRUE(proc.setMacroAssignment(0, "", "toneBass", 0.0, 10.0));
  turn("macro1", 0.5f);
  proc.setBlockFxParam(drive, "drive", 3.25);  // by hand, off the macro's line

  ASSERT_TRUE(proc.selectScene(1));
  EXPECT_FLOAT_EQ(knob("macro1"), 0.5f) << "a new one starts as a copy";
  turn("macro1", 1.0f);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 8.0);
  EXPECT_NEAR(real("toneBass"), 10.0, 1.0e-2);

  ASSERT_TRUE(proc.selectScene(0));
  run(3);
  EXPECT_FLOAT_EQ(knob("macro1"), 0.5f);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 3.25) << "as it was left, not as the knob would set it";
  EXPECT_NEAR(real("toneBass"), 5.0, 1.0e-2);

  // The assignments are the preset's: the same in every snapshot.
  ASSERT_TRUE(proc.setMacroAssignment(1, delay, "mix", 0.0, 1.0));
  ASSERT_TRUE(proc.selectScene(1));
  run(3);
  EXPECT_EQ(numHeld(1), 1);
  EXPECT_FLOAT_EQ(knob("macro1"), 1.0f);
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 8.0);
  EXPECT_NEAR(real("toneBass"), 10.0, 1.0e-2);
}

TEST_F(MacroTest, TravelsWithStateAndPresets) {
  ASSERT_TRUE(proc.renameMacro(2, "  Fury  "));
  ASSERT_TRUE(proc.setMacroAssignment(2, drive, "fx.drive", 8.0, 2.0, "log"));
  ASSERT_TRUE(proc.setMacroAssignment(2, "", "outputLevel", 0.3, 0.6));
  turn("macro3", 0.7f);
  proc.setBlockFxParam(drive, "drive", 9.0);
  const auto check = [&](TONE3000Processor& p, const char* what) {
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    buffer.clear();
    p.processBlock(buffer, midi);
    const juce::var saved = stateOf(p)["macros"][2];
    EXPECT_EQ(saved["name"].toString(), juce::String("Fury")) << what;
    EXPECT_NEAR(static_cast<double>(saved["value"]), 0.7, 1.0e-4) << what;
    ASSERT_EQ(saved["assignments"].size(), 2) << what;
    const juce::var held = saved["assignments"][0];
    EXPECT_EQ(held["target"].toString(), juce::String("fx.drive")) << what;
    EXPECT_EQ(held["curve"].toString(), juce::String("log")) << what;
    EXPECT_DOUBLE_EQ(static_cast<double>(held["min"]), 8.0) << what;
    const auto id = held["blockId"].toString().toStdString();
    EXPECT_DOUBLE_EQ(static_cast<double>(blockOf(p, id)["fx"]["values"]["drive"]), 9.0)
        << what << ": opening is not a turn of the knob";
    p.parameters.getParameter("macro3")->setValueNotifyingHost(1.0f);
    p.processBlock(buffer, midi);
    EXPECT_DOUBLE_EQ(static_cast<double>(blockOf(p, id)["fx"]["values"]["drive"]), 2.0) << what;
  };

  juce::MemoryBlock saved;
  proc.getStateInformation(saved);
  ChainTestProcessor reopened;
  reopened.setPlayConfigDetails(2, 2, kFs, kBlock);
  reopened.prepareToPlay(kFs, kBlock);
  reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
  check(reopened, "state");

  const juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                .getChildFile("macro-tests-" + juce::Uuid().toString());
  folder.createDirectory();
  proc.setPresetStoreForTesting(folder);
  const juce::var plain = [&] {
    TONE3000Processor other;
    other.setPresetStoreForTesting(folder);
    return other.savePreset("Plain");
  }();
  const juce::var fury = proc.savePreset("Fury");
  letAudioGoIdle();
  ASSERT_TRUE(proc.loadPreset(plain["id"].toString()));
  pump(300);
  EXPECT_EQ(numHeld(2), 0) << "a preset without macros brings none";
  EXPECT_FLOAT_EQ(knob("macro3"), 0.0f);
  EXPECT_TRUE(macro(2)["name"].toString().isEmpty());
  letAudioGoIdle();
  ASSERT_TRUE(proc.loadPreset(fury["id"].toString()));
  pump(300);
  check(proc, "preset");
  folder.deleteRecursively();
}

// A rig from before macros: opens as it was, saves as it was.
TEST_F(MacroTest, ARigWithoutMacrosStoresNone) {
  juce::MemoryBlock saved;
  proc.getStateInformation(saved);
  const auto tree = juce::ValueTree::readFromData(static_cast<const char*>(saved.getData()) + 4,
                                                  saved.getSize() - 4);
  const auto snapshot = tree.getChildWithName("ChainSnapshot");
  ASSERT_TRUE(snapshot.isValid());
  EXPECT_FALSE(snapshot.getChildWithName("Macros").isValid());

  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 2.0, 8.0));
  turn("macro1", 1.0f);
  letAudioGoIdle();
  proc.restoreFromTree(snapshot);
  EXPECT_EQ(numHeld(0), 0);
  EXPECT_FLOAT_EQ(knob("macro1"), 0.0f);
}

TEST_F(MacroTest, SurvivesDamagedSavedData) {
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 2.0, 8.0));
  juce::MemoryBlock saved;
  proc.getStateInformation(saved);
  auto snapshot = juce::ValueTree::readFromData(static_cast<const char*>(saved.getData()) + 4,
                                                saved.getSize() - 4)
                      .getChildWithName("ChainSnapshot")
                      .createCopy();
  auto macros = snapshot.getChildWithName("Macros");
  ASSERT_TRUE(macros.isValid());
  const auto add = [&](juce::ValueTree parent, const juce::var& block, const juce::var& target,
                       const juce::var& min, const juce::var& max) {
    juce::ValueTree child("Assignment");
    child.setProperty("block", block, nullptr);
    child.setProperty("target", target, nullptr);
    child.setProperty("min", min, nullptr);
    child.setProperty("max", max, nullptr);
    child.setProperty("curve", "spiral", nullptr);
    parent.appendChild(child, nullptr);
  };
  auto first = macros.getChild(0);
  add(first, "ghost", "mix", 0, 1);
  add(first, juce::String(drive), "fx.warp", 0, 1);
  add(first, juce::String(drive), "mix", std::numeric_limits<double>::infinity(), 1);
  add(first, juce::String(drive), "inputGain", -50, 50);  // the one that can be made sense of
  add(first, "", "osFactor", 0, 1);
  for (int i = 0; i < 20; ++i)
    add(first, juce::String(drive), "outputGain", 0, 1);
  for (const int index : {-1, 8, 4000}) {
    juce::ValueTree stray("Macro");
    stray.setProperty("index", index, nullptr);
    add(stray, juce::String(drive), "mix", 0, 1);
    macros.appendChild(stray, nullptr);
  }
  auto knobs = macros.getChildWithName("Knobs");
  knobs.setProperty("macro1", std::numeric_limits<double>::quiet_NaN(), nullptr);
  knobs.setProperty("macro2", 1.0e9, nullptr);
  knobs.setProperty("outputLevel", 0.0, nullptr);  // held by no macro
  knobs.setProperty("nonsense", "words", nullptr);

  const float level = knob("outputLevel");
  proc.restoreFromTree(snapshot);
  EXPECT_EQ(numHeld(0), 8);
  EXPECT_FLOAT_EQ(static_cast<float>(macro(0)["assignments"][1]["max"]), 1.0f);
  EXPECT_EQ(macro(0)["assignments"][1]["curve"].toString(), juce::String("linear"));
  EXPECT_TRUE(std::isfinite(knob("macro1")));
  EXPECT_FLOAT_EQ(knob("macro2"), 1.0f);
  EXPECT_FLOAT_EQ(knob("outputLevel"), level);
  run(3);
}

TEST_F(MacroTest, AnExpressionPedalDrivesOne) {
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 2.0, 8.0));
  auto& mapper = proc.midiMapper;
  ASSERT_TRUE(mapper.setCcMapping("macro1", 11));
  mapper.processMidi(cc(11, 127));
  run();
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 8.0);
  mapper.processMidi(cc(11, 0));
  run();
  EXPECT_DOUBLE_EQ(fx(drive, "drive"), 2.0);
}

// Hosts address parameters by id and by position: the new ones go last.
TEST_F(MacroTest, KnobsAreTheLastHostParameters) {
  const auto& all = proc.AudioProcessor::getParameters();
  const char* expected[] = {"macro1", "macro2", "macro3", "macro4", "macro5",
                            "macro6", "macro7", "macro8", "morph"};
  const int first = all.size() - static_cast<int>(std::size(expected));
  for (int i = 0; i < static_cast<int>(std::size(expected)); ++i) {
    auto* p = dynamic_cast<juce::RangedAudioParameter*>(all[first + i]);
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(p->paramID, juce::String(expected[i]));
    EXPECT_TRUE(p->isAutomatable());
    EXPECT_FLOAT_EQ(p->getValue(), 0.0f);
  }
  EXPECT_EQ(dynamic_cast<juce::RangedAudioParameter*>(all[first - 1])->paramID,
            juce::String("pitchMix"));
}

// Sweeping or jumping a macro adds no steps to a sine, whatever it holds and
// however long the host's blocks are.
TEST(MacroSound, MovesWithoutClicks) {
  struct Case {
    const char* pedal;  // "" = the faceplate
    const char* target;
    double min, max;
    float maxSweep = 2.5f;
    float maxJump = 6.0f;
  };
  // A pedal's switch flips under the 6 ms wet mute, which is audible as a
  // dip but has no step in it.
  const Case cases[] = {{"boost", "inputGain", 0.2, 0.7},
                        {"boost", "outputGain", 0.2, 0.7},
                        {"boost", "mix", 0.0, 1.0},
                        {"boost", "enabled", 0.0, 1.0},
                        {"boost", "eq2.gain", -12.0, 12.0},
                        {"boost", "eq2.freq", 200.0, 4000.0},
                        {"boost", "fx.gain", 0.0, 24.0},
                        {"overdrive", "fx.drive", 0.0, 8.0},
                        {"delay", "fx.time", 100.0, 600.0},
                        {"delay", "fx.pingpong", 0.0, 1.0, 10.0f, 10.0f},
                        {"", "inputLevel", 0.2, 0.6},
                        {"", "outputLevel", 0.2, 0.6},
                        {"", "outputBalance", 0.0, 1.0},
                        {"", "toneBass", 0.0, 10.0},
                        {"", "toneMid", 0.0, 10.0},
                        {"", "toneTreble", 0.0, 10.0},
                        {"", "toneEqEnabled", 0.0, 1.0},
                        {"", "gateEnabled", 0.0, 1.0},
                        {"", "spreadEnabled", 0.0, 1.0},
                        {"", "pitchMix", 0.0, 1.0}};
  for (const auto& c : cases)
    for (const int blockSize : {32, 441, 4096}) {
      ChainTestProcessor proc;
      proc.setPlayConfigDetails(2, 2, kFs, blockSize);
      proc.prepareToPlay(kFs, blockSize);
      const std::string id = *c.pedal != 0 ? proc.addFxBlock(c.pedal) : std::string();
      if (juce::String(c.target) == "eq2.freq")
        proc.setBlockEqBand(id, 2, eqBandVar("bell", 200.0, 9.0, 1.0));
      if (juce::String(c.target) == "toneEqEnabled")
        proc.parameters.getParameter("toneBass")->setValueNotifyingHost(1.0f);
      ASSERT_TRUE(proc.setMacroAssignment(0, id, c.target, c.min, c.max)) << c.target;
      const auto [sweep, jump] = smoothnessOf(proc, "macro1", blockSize);
      EXPECT_LT(sweep, c.maxSweep) << c.pedal << " " << c.target << " @ " << blockSize;
      EXPECT_LT(jump, c.maxJump) << c.pedal << " " << c.target << " @ " << blockSize;
    }
}

#if JUCE_MAC
namespace {
thread_local bool countingHeap = false;
thread_local int heapCalls = 0;
void onHeapCall(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t) {
  if (countingHeap)
    ++heapCalls;
}
}  // namespace

TEST_F(MacroTest, NeverAllocatesOnTheAudioThread) {
  for (const char* id : {"mix", "enabled", "inputGain", "eq0.gain", "eq0.freq", "fx.drive"})
    ASSERT_TRUE(proc.setMacroAssignment(0, drive, id, 0.0, 1.0));
  ASSERT_TRUE(proc.setMacroAssignment(0, delay, "fx.pingpong", 0.0, 1.0));
  ASSERT_TRUE(proc.setMacroAssignment(0, delay, "fx.time", 100.0, 900.0));
  for (const char* id : {"toneBass", "inputLevel", "toneEqEnabled", "gateEnabled"})
    ASSERT_TRUE(proc.setMacroAssignment(1, "", id, 0.0, 1.0));
  ASSERT_TRUE(proc.selectScene(1));
  proc.setBlockFxParam(drive, "drive", 9.0);
  proc.setBlockParam(delay, "enabled", 0.0);
  ASSERT_TRUE(proc.startMorph(0, 1));

  run(20);
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer midi;
  malloc_logger = onHeapCall;
  heapCalls = 0;
  for (int i = 0; i < 200; ++i) {
    buffer.clear();
    param("macro1")->setValueNotifyingHost(static_cast<float>(i % 50) / 49.0f);
    param("macro2")->setValueNotifyingHost(static_cast<float>(i % 40) / 39.0f);
    param("morph")->setValueNotifyingHost(static_cast<float>(i % 100) / 99.0f);
    countingHeap = true;
    proc.processBlock(buffer, midi);
    countingHeap = false;
  }
  malloc_logger = nullptr;
  EXPECT_EQ(heapCalls, 0);
}
#endif

// Blocks come and go, presets of settings change and the knobs keep turning.
TEST_F(MacroTest, SurvivesEditsWhileItPlays) {
  for (int i = 0; i < 4; ++i)
    ASSERT_TRUE(proc.setMacroAssignment(i, i % 2 == 0 ? drive : delay, "mix", 0.0, 1.0));
  std::atomic<bool> stop{false};
  std::atomic<bool> finite{true};
  std::thread audio([&] {
    juce::AudioBuffer<float> buffer(2, 64);
    juce::MidiBuffer midi;
    for (int n = 0; !stop.load(); ++n) {
      for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 64; ++i)
          buffer.setSample(ch, i, 0.1f * std::sin(0.03f * static_cast<float>(n * 64 + i)));
      for (int i = 0; i < 4; ++i)
        param("macro" + juce::String(i + 1))
            ->setValueNotifyingHost(static_cast<float>((n + 7 * i) % 100) / 99.0f);
      proc.processBlock(buffer, midi);
      if (!std::isfinite(buffer.getSample(0, 63)))
        finite = false;
    }
  });
  for (int round = 0; round < 12; ++round) {
    const std::string extra = proc.addFxBlock("chorus");
    proc.setMacroAssignment(round % 8, extra, "fx.depth", 0.0, 100.0);
    proc.setMacroAssignment(round % 8, extra, "eq1.gain", -6.0, 6.0);
    proc.selectScene(round % 4);
    proc.duplicateChainBlock(extra, "left", 0);
    proc.removeChainBlock(extra);
    proc.undoChain();
    proc.undoChain();
    pump(5);
  }
  stop = true;
  audio.join();
  EXPECT_TRUE(finite.load());
}
