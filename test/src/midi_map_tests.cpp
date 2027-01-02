// MIDI mapping engine tests
//
// MidiMapper driven through the real processor (headless build), the way
// processBlock feeds it. These pin the mapping contracts that footswitch
// hardware depends on:
//
//   - learn captures a CC and the mapping round-trips through getState,
//   - setCcMapping assigns a typed CC without learn, validates its input,
//     and supersedes an armed learn on the same target,
//   - CC press detection: momentary switches (127 then 0) fire once per
//     stomp, and switches that only ever send low values still fire on
//     every press (the "works for notes but not CC" field report),
//   - note-ons always toggle,
//   - CC on a continuous parameter tracks absolutely,
//   - block-power targets deliver their position and lane (left / right),
//   - preset prev/next virtual targets deliver coalesced step deltas,
//   - the tuner target delivers one toggle per stomp,
//   - studio controls (looper, play) deliver every press,
//   - program changes deliver their program number unmapped,
//   - options (range, inversion, curve, momentary, 14 bits) shape a mapping,
//     are validated and saved, and leave older maps exactly as they were.
//
// The mapper defers non-parameter work to the message thread via
// AsyncUpdater, so these tests pump the dispatch loop (the test target
// builds with JUCE_MODAL_LOOPS_PERMITTED=1 for runDispatchLoopUntil).
#include "Processor.h"

#include <gtest/gtest.h>
#include <juce_events/juce_events.h>

#include <limits>

namespace {

// Deliver pending AsyncUpdater callbacks (learn commits, preset steps).
void pumpMessages(int ms = 20) {
  juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);
}

juce::MidiBuffer ccEvent(int number, int value, int channel = 1) {
  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::controllerEvent(channel, number, value), 0);
  return midi;
}

juce::MidiBuffer noteOnEvent(int note, int channel = 1) {
  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::noteOn(channel, note, (juce::uint8)100), 0);
  return midi;
}

// Arm learn for `targetId` and answer with the given event; the mapping
// exists once the async commit lands.
void learn(TONE3000Processor& proc, const juce::String& targetId, const juce::MidiBuffer& midi) {
  proc.midiMapper.startLearn(targetId);
  pumpMessages();
  proc.midiMapper.processMidi(midi);
  pumpMessages();
}

float paramValue(TONE3000Processor& proc, const char* id) {
  return proc.parameters.getRawParameterValue(id)->load();
}

TEST(MidiMapperTest, LearnCapturesCcAndRoundTripsThroughState) {
  TONE3000Processor proc;
  learn(proc, "gateEnabled", ccEvent(24, 0));

  const juce::var state = proc.midiMapper.getState();
  const auto* mappings = state["mappings"].getArray();
  ASSERT_NE(mappings, nullptr);
  ASSERT_EQ(mappings->size(), 1);
  EXPECT_EQ((*mappings)[0]["targetId"].toString(), "gateEnabled");
  EXPECT_EQ((*mappings)[0]["source"].toString(), "cc");
  EXPECT_EQ(static_cast<int>((*mappings)[0]["number"]), 24);
  EXPECT_TRUE(state["learnTargetId"].toString().isEmpty()) << "learn must disarm after capture";
}

TEST(MidiMapperTest, SetCcMappingAssignsWithoutLearn) {
  TONE3000Processor proc;
  ASSERT_TRUE(proc.midiMapper.setCcMapping("inputLevel", 11));

  const juce::var state = proc.midiMapper.getState();
  const auto* mappings = state["mappings"].getArray();
  ASSERT_NE(mappings, nullptr);
  ASSERT_EQ(mappings->size(), 1);
  EXPECT_EQ((*mappings)[0]["targetId"].toString(), "inputLevel");
  EXPECT_EQ((*mappings)[0]["source"].toString(), "cc");
  EXPECT_EQ(static_cast<int>((*mappings)[0]["number"]), 11);

  proc.midiMapper.processMidi(ccEvent(11, 127));
  EXPECT_NEAR(paramValue(proc, "inputLevel"),
              proc.parameters.getParameter("inputLevel")->convertFrom0to1(1.0f), 1e-4f);
}

TEST(MidiMapperTest, SetCcMappingValidatesAndSupersedesLearn) {
  TONE3000Processor proc;
  EXPECT_FALSE(proc.midiMapper.setCcMapping("inputLevel", 128));
  EXPECT_FALSE(proc.midiMapper.setCcMapping("inputLevel", -1));
  EXPECT_FALSE(proc.midiMapper.setCcMapping("noSuchTarget", 1));

  // Typing while the same target is listening replaces the learn: the map
  // holds the typed CC and the armed state clears.
  proc.midiMapper.startLearn("gateEnabled");
  pumpMessages();
  ASSERT_TRUE(proc.midiMapper.setCcMapping("gateEnabled", 24));
  pumpMessages();

  const juce::var state = proc.midiMapper.getState();
  EXPECT_TRUE(state["learnTargetId"].toString().isEmpty()) << "typed CC must disarm the learn";
  const float initial = paramValue(proc, "gateEnabled");
  proc.midiMapper.processMidi(ccEvent(24, 127));
  EXPECT_NE(paramValue(proc, "gateEnabled"), initial);
}

TEST(MidiMapperTest, LowValueOnlyCcFiresEveryPress) {
  // A footswitch programmed to send only low values (value 0 per press) must
  // toggle on every message; a plain "value ≥ 64" press gate drops all of
  // them, which is exactly the field report this pins down.
  TONE3000Processor proc;
  learn(proc, "gateEnabled", ccEvent(24, 0));

  const float initial = paramValue(proc, "gateEnabled");
  proc.midiMapper.processMidi(ccEvent(24, 0));
  EXPECT_NE(paramValue(proc, "gateEnabled"), initial) << "first low-value press dropped";
  proc.midiMapper.processMidi(ccEvent(24, 0));
  EXPECT_EQ(paramValue(proc, "gateEnabled"), initial) << "second low-value press dropped";
}

TEST(MidiMapperTest, MomentaryCcFiresOncePerStomp) {
  // A momentary switch sends 127 on press and 0 on release: the pair must
  // flip the target once, not twice, and the next stomp must fire again.
  TONE3000Processor proc;
  learn(proc, "gateEnabled", ccEvent(25, 127));

  const float initial = paramValue(proc, "gateEnabled");
  proc.midiMapper.processMidi(ccEvent(25, 127));
  const float afterPress = paramValue(proc, "gateEnabled");
  EXPECT_NE(afterPress, initial);
  proc.midiMapper.processMidi(ccEvent(25, 0));
  EXPECT_EQ(paramValue(proc, "gateEnabled"), afterPress) << "release must not re-toggle";

  proc.midiMapper.processMidi(ccEvent(25, 127));
  EXPECT_EQ(paramValue(proc, "gateEnabled"), initial);
  proc.midiMapper.processMidi(ccEvent(25, 0));
  EXPECT_EQ(paramValue(proc, "gateEnabled"), initial);
}

TEST(MidiMapperTest, NoteOnAlwaysToggles) {
  TONE3000Processor proc;
  learn(proc, "gateEnabled", noteOnEvent(40));

  const float initial = paramValue(proc, "gateEnabled");
  proc.midiMapper.processMidi(noteOnEvent(40));
  EXPECT_NE(paramValue(proc, "gateEnabled"), initial);
  proc.midiMapper.processMidi(noteOnEvent(40));
  EXPECT_EQ(paramValue(proc, "gateEnabled"), initial);
}

TEST(MidiMapperTest, CcOnContinuousParameterIsAbsolute) {
  TONE3000Processor proc;
  learn(proc, "inputLevel", ccEvent(11, 64));

  proc.midiMapper.processMidi(ccEvent(11, 127));
  EXPECT_NEAR(paramValue(proc, "inputLevel"),
              proc.parameters.getParameter("inputLevel")->convertFrom0to1(1.0f), 1e-4f);
  proc.midiMapper.processMidi(ccEvent(11, 0));
  EXPECT_NEAR(paramValue(proc, "inputLevel"),
              proc.parameters.getParameter("inputLevel")->convertFrom0to1(0.0f), 1e-4f);
}

TEST(MidiMapperTest, BlockPowerTargetsRouteToTheirLane) {
  // "blockNPower" is the Left lane, "rightBlockNPower" the Right lane;
  // deliveries must carry both the position and the lane.
  TONE3000Processor proc;
  learn(proc, "block1Power", ccEvent(30, 127));
  learn(proc, "rightBlock2Power", ccEvent(31, 127));

  std::vector<std::pair<int, bool>> toggles;
  proc.midiMapper.onBlockPowerToggle = [&toggles](int index, bool right) {
    toggles.emplace_back(index, right);
  };

  proc.midiMapper.processMidi(ccEvent(30, 127));
  proc.midiMapper.processMidi(ccEvent(31, 127));
  pumpMessages();

  ASSERT_EQ(toggles.size(), 2u);
  EXPECT_EQ(toggles[0], std::make_pair(0, false));
  EXPECT_EQ(toggles[1], std::make_pair(1, true));
}

TEST(MidiMapperTest, PresetStepTargetsDeliverCoalescedDeltas) {
  TONE3000Processor proc;
  learn(proc, "presetNext", ccEvent(26, 127));
  learn(proc, "presetPrevious", ccEvent(27, 127));

  // Observe the mapper's delivery instead of loading real presets (the
  // processor's own hook walks the on-disk preset list).
  std::vector<int> deltas;
  proc.midiMapper.onPresetStep = [&deltas](int delta) { deltas.push_back(delta); };

  // One next stomp (momentary pair) → one +1.
  proc.midiMapper.processMidi(ccEvent(26, 127));
  proc.midiMapper.processMidi(ccEvent(26, 0));
  pumpMessages();
  ASSERT_EQ(deltas.size(), 1u);
  EXPECT_EQ(deltas[0], 1);

  // One previous stomp → one -1.
  proc.midiMapper.processMidi(ccEvent(27, 127));
  pumpMessages();
  ASSERT_EQ(deltas.size(), 2u);
  EXPECT_EQ(deltas[1], -1);

  // Two rapid next presses before the async hop coalesce into one +2,
  // landing two presets ahead, same as delivering them separately.
  deltas.clear();
  proc.midiMapper.processMidi(ccEvent(26, 127));
  proc.midiMapper.processMidi(ccEvent(26, 127));
  pumpMessages();
  ASSERT_EQ(deltas.size(), 1u);
  EXPECT_EQ(deltas[0], 2);
}

TEST(MidiMapperTest, TunerTargetTogglesOncePerStomp) {
  TONE3000Processor proc;
  learn(proc, "tuner", ccEvent(28, 127));

  int toggles = 0;
  proc.midiMapper.onTunerToggle = [&toggles] { ++toggles; };

  proc.midiMapper.processMidi(ccEvent(28, 127));
  proc.midiMapper.processMidi(ccEvent(28, 0));
  pumpMessages();
  EXPECT_EQ(toggles, 1);

  // Two presses before the async hop cancel out.
  proc.midiMapper.processMidi(ccEvent(28, 127));
  proc.midiMapper.processMidi(ccEvent(28, 127));
  pumpMessages();
  EXPECT_EQ(toggles, 1);

  // The mapping survives a state round trip.
  TONE3000Processor restored;
  restored.midiMapper.restoreFromValueTree(proc.midiMapper.toValueTree());
  const juce::var state = restored.midiMapper.getState();
  const auto* mappings = state["mappings"].getArray();
  ASSERT_NE(mappings, nullptr);
  ASSERT_EQ(mappings->size(), 1);
  EXPECT_EQ((*mappings)[0]["targetId"].toString(), "tuner");
}

TEST(MidiMapperTest, StudioControlsArriveOncePerPressAndSurviveARoundTrip) {
  TONE3000Processor proc;
  learn(proc, "looperSwitch", ccEvent(80, 127));
  ASSERT_TRUE(proc.midiMapper.setCcMapping("transportPlay", 81));
  EXPECT_FALSE(proc.midiMapper.setCcMapping("looperNothing", 82));

  juce::StringArray pressed;
  proc.midiMapper.onStudioControl = [&](const juce::String& id) { pressed.add(id); };
  proc.midiMapper.processMidi(ccEvent(80, 127));
  proc.midiMapper.processMidi(ccEvent(80, 0));
  pumpMessages();
  EXPECT_EQ(pressed.joinIntoString(" "), juce::String("looperSwitch")) << "letting go is no press";

  // Unlike the tuner's, two quick presses are two: overdub, then play again.
  proc.midiMapper.processMidi(ccEvent(80, 127));
  proc.midiMapper.processMidi(ccEvent(80, 0));
  proc.midiMapper.processMidi(ccEvent(80, 127));
  proc.midiMapper.processMidi(ccEvent(81, 127));
  pumpMessages();
  EXPECT_EQ(pressed.joinIntoString(" "), juce::String("looperSwitch transportPlay looperSwitch looperSwitch"));

  TONE3000Processor restored;
  restored.midiMapper.restoreFromValueTree(proc.midiMapper.toValueTree());
  const juce::var state = restored.midiMapper.getState();
  ASSERT_EQ(state["mappings"].size(), 2);
  EXPECT_EQ(state["mappings"][0]["targetId"].toString(), "looperSwitch");
}

TEST(MidiMapperTest, LearnedPresetUsesStableIdAndOverridesProgramOnlyWhenMapped) {
  TONE3000Processor proc;
  auto& mapper = proc.midiMapper;
  juce::StringArray selected;
  mapper.onPresetSelect = [&](const juce::String& id) { selected.add(id); };
  int program = -1;
  mapper.onProgramChange = [&](int n) { program = n; };
  juce::MidiBuffer pc;
  pc.addEvent(juce::MidiMessage::programChange(1, 42), 0);
  learn(proc, "preset:lead", pc);
  learn(proc, "preset:clean", ccEvent(42, 127));
  learn(proc, "preset:drive", noteOnEvent(42));
  EXPECT_TRUE(selected.isEmpty());
  EXPECT_EQ(program, -1);
  auto profile = mapper.toValueTree().toXmlString();
  mapper.restoreFromValueTree({});
  mapper.restoreFromValueTree(juce::ValueTree::fromXml(profile));
  for (const auto& event : {pc, ccEvent(42, 127), ccEvent(42, 0), noteOnEvent(42)}) {
    mapper.processMidi(event);
    pumpMessages();
  }
  EXPECT_EQ(selected.joinIntoString(","), "lead,clean,drive");
  EXPECT_EQ(program, -1);
  pc.clear();
  pc.addEvent(juce::MidiMessage::programChange(1, 43), 0);
  mapper.processMidi(pc);
  pumpMessages();
  EXPECT_EQ(program, 43);
}

TEST(MidiMapperTest, ProgramChangeDeliversProgramNumber) {
  // Program changes need no mapping. Observe the delivery instead of loading
  // real presets (the processor's hook indexes the on-disk list; the
  // PresetManager tests pin that user presets lead that list).
  TONE3000Processor proc;
  std::vector<int> programs;
  proc.midiMapper.onProgramChange = [&programs](int program) { programs.push_back(program); };

  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::programChange(1, 5), 0);
  proc.midiMapper.processMidi(midi);
  pumpMessages();

  ASSERT_EQ(programs.size(), 1u);
  EXPECT_EQ(programs[0], 5);
}

// Options: range, inversion, curve, mode, 14 bits.

juce::var options(std::initializer_list<std::pair<const char*, juce::var>> values) {
  juce::DynamicObject::Ptr obj = new juce::DynamicObject();
  for (const auto& [name, value] : values)
    obj->setProperty(name, value);
  return juce::var(obj.get());
}

float normalized(TONE3000Processor& proc, const char* id) {
  return proc.parameters.getParameter(id)->getValue();
}

juce::MidiBuffer noteOffEvent(int note) {
  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
  return midi;
}

TEST(MidiMapperTest, AMappingCoversItsRangeInverted) {
  TONE3000Processor proc;
  auto& mapper = proc.midiMapper;
  ASSERT_TRUE(mapper.setCcMapping("macro1", 11));
  const auto at = [&](int value) {
    mapper.processMidi(ccEvent(11, value));
    return normalized(proc, "macro1");
  };
  EXPECT_FLOAT_EQ(at(127), 1.0f);
  ASSERT_TRUE(mapper.setMappingOptions("macro1", options({{"min", 0.2}, {"max", 0.6}})));
  EXPECT_NEAR(at(0), 0.2f, 1.0e-4f);
  EXPECT_NEAR(at(127), 0.6f, 1.0e-4f);
  ASSERT_TRUE(mapper.setMappingOptions("macro1", options({{"invert", true}})));
  EXPECT_NEAR(at(0), 0.6f, 1.0e-4f) << "and the range stays";
  EXPECT_NEAR(at(127), 0.2f, 1.0e-4f);
  ASSERT_TRUE(mapper.setMappingOptions("macro1", options({{"invert", false}, {"curve", "s"}})));
  EXPECT_NEAR(at(32), 0.2f + 0.4f * curveValue(ControlCurve::S, 32.0f / 127.0f, 0.0f, 1.0f), 1.0e-4f);
  EXPECT_LT(at(32), 0.27f) << "slow at the ends";
  // The other way round is a range too.
  ASSERT_TRUE(mapper.setMappingOptions(
      "macro1", options({{"min", 1.0}, {"max", 0.5}, {"curve", "linear"}})));
  EXPECT_NEAR(at(0), 1.0f, 1.0e-4f);
  EXPECT_NEAR(at(127), 0.5f, 1.0e-4f);
}

TEST(MidiMapperTest, FourteenBitsMoveSmoothly) {
  TONE3000Processor proc;
  auto& mapper = proc.midiMapper;
  // Learned as a pair when both halves arrive.
  auto wiggle = ccEvent(4, 64);
  wiggle.addEvent(juce::MidiMessage::controllerEvent(1, 36, 5), 1);
  learn(proc, "macro1", wiggle);
  ASSERT_TRUE(static_cast<bool>(mapper.getState()["mappings"][0]["highRes"]));

  // A slow heel-to-toe sweep: both halves at every step, never backwards.
  float last = -1.0f, largest = 0.0f;
  for (int value = 0; value <= 16383; value += 13) {
    for (const auto& half : {ccEvent(4, value >> 7), ccEvent(36, value & 127)}) {
      mapper.processMidi(half);
      const float now = normalized(proc, "macro1");
      EXPECT_GE(now, last - 1.0e-6f) << value;
      if (value > 0)
        largest = std::max(largest, now - last);
      last = now;
    }
  }
  EXPECT_LT(largest, 0.002f) << "128 steps would be 0.008 each";
  mapper.processMidi(ccEvent(4, 127));
  mapper.processMidi(ccEvent(36, 127));
  EXPECT_FLOAT_EQ(normalized(proc, "macro1"), 1.0f);
  mapper.processMidi(ccEvent(4, 0));
  mapper.processMidi(ccEvent(36, 0));
  EXPECT_FLOAT_EQ(normalized(proc, "macro1"), 0.0f);

  // Without the option the fine half is another control altogether.
  ASSERT_TRUE(mapper.setMappingOptions("macro1", options({{"highRes", false}})));
  mapper.processMidi(ccEvent(4, 127));
  mapper.processMidi(ccEvent(36, 0));
  EXPECT_FLOAT_EQ(normalized(proc, "macro1"), 1.0f);
}

TEST(MidiMapperTest, MomentaryIsOnWhileHeld) {
  TONE3000Processor proc;
  auto& mapper = proc.midiMapper;
  proc.parameters.getParameter("gateEnabled")->setValueNotifyingHost(0.0f);
  ASSERT_TRUE(mapper.setCcMapping("gateEnabled", 64));
  ASSERT_TRUE(mapper.setMappingOptions("gateEnabled", options({{"mode", "momentary"}})));
  mapper.processMidi(ccEvent(64, 127));
  EXPECT_FLOAT_EQ(normalized(proc, "gateEnabled"), 1.0f);
  mapper.processMidi(ccEvent(64, 90));
  EXPECT_FLOAT_EQ(normalized(proc, "gateEnabled"), 1.0f);
  mapper.processMidi(ccEvent(64, 0));
  EXPECT_FLOAT_EQ(normalized(proc, "gateEnabled"), 0.0f);

  // A held note, on a continuous target with a range.
  learn(proc, "macro2", noteOnEvent(60));
  ASSERT_TRUE(mapper.setMappingOptions(
      "macro2", options({{"mode", "momentary"}, {"min", 0.1}, {"max", 0.9}})));
  mapper.processMidi(noteOnEvent(60));
  EXPECT_NEAR(normalized(proc, "macro2"), 0.9f, 1.0e-4f);
  mapper.processMidi(noteOffEvent(60));
  EXPECT_NEAR(normalized(proc, "macro2"), 0.1f, 1.0e-4f);
  // As a toggle the same note goes between the same two.
  ASSERT_TRUE(mapper.setMappingOptions("macro2", options({{"mode", "toggle"}})));
  mapper.processMidi(noteOnEvent(60));
  mapper.processMidi(noteOffEvent(60));
  EXPECT_NEAR(normalized(proc, "macro2"), 0.9f, 1.0e-4f);
  mapper.processMidi(noteOnEvent(60));
  EXPECT_NEAR(normalized(proc, "macro2"), 0.1f, 1.0e-4f);
}

// A held block follows the switch, whatever state it was found in.
TEST(MidiMapperTest, MomentaryBlockPowerSetsRatherThanFlips) {
  TONE3000Processor proc;
  const auto boost = proc.addFxBlock("boost");
  const auto isOn = [&] {
    return static_cast<bool>(proc.getChainState(-1)["chain"][0]["params"]["enabled"]);
  };
  auto& mapper = proc.midiMapper;
  ASSERT_TRUE(mapper.setCcMapping("block1Power", 80));
  ASSERT_TRUE(mapper.setMappingOptions("block1Power", options({{"mode", "momentary"}})));
  ASSERT_TRUE(isOn());
  mapper.processMidi(ccEvent(80, 127));
  pumpMessages();
  EXPECT_TRUE(isOn()) << "already on, stays on";
  mapper.processMidi(ccEvent(80, 0));
  pumpMessages();
  EXPECT_FALSE(isOn());
  mapper.processMidi(ccEvent(80, 127));
  pumpMessages();
  EXPECT_TRUE(isOn());

  ASSERT_TRUE(mapper.setMappingOptions("block1Power", options({{"invert", true}})));
  mapper.processMidi(ccEvent(80, 0));
  mapper.processMidi(ccEvent(80, 127));
  pumpMessages();
  EXPECT_FALSE(isOn()) << "inverted: off while held";

  ASSERT_TRUE(mapper.setCcMapping("stereoEnabled", 81));
  ASSERT_TRUE(mapper.setMappingOptions("stereoEnabled", options({{"mode", "momentary"}})));
  mapper.processMidi(ccEvent(81, 127));
  pumpMessages();
  EXPECT_TRUE(proc.isStereoMode());
  mapper.processMidi(ccEvent(81, 0));
  pumpMessages();
  EXPECT_FALSE(proc.isStereoMode());
}

TEST(MidiMapperTest, RefusesOptionsThatDontFit) {
  TONE3000Processor proc;
  auto& mapper = proc.midiMapper;
  EXPECT_FALSE(mapper.setMappingOptions("macro1", options({{"min", 0.5}}))) << "no mapping";
  ASSERT_TRUE(mapper.setCcMapping("macro1", 40));
  ASSERT_TRUE(mapper.setCcMapping("scene1", 41));
  ASSERT_TRUE(mapper.setCcMapping("gateEnabled", 5));
  const auto before = juce::JSON::toString(mapper.getState());
  EXPECT_FALSE(mapper.setMappingOptions("macro1", options({{"highRes", true}}))) << "CC 40 has no fine half";
  EXPECT_FALSE(mapper.setMappingOptions("gateEnabled", options({{"highRes", true}})));
  EXPECT_FALSE(mapper.setMappingOptions("gateEnabled", options({{"mode", "absolute"}})));
  EXPECT_FALSE(mapper.setMappingOptions("scene1", options({{"mode", "momentary"}})));
  EXPECT_FALSE(mapper.setMappingOptions("macro1", options({{"mode", "sideways"}})));
  EXPECT_FALSE(mapper.setMappingOptions(
      "macro1", options({{"max", std::numeric_limits<double>::quiet_NaN()}})));
  EXPECT_FALSE(mapper.setMappingOptions("macro1", "words"));
  EXPECT_EQ(juce::JSON::toString(mapper.getState()), before);
  ASSERT_TRUE(mapper.setMappingOptions("macro1", options({{"min", -4.0}, {"max", 9.0}})));
  EXPECT_FLOAT_EQ(static_cast<float>(mapper.getState()["mappings"][0]["max"]), 1.0f);
}

TEST(MidiMapperTest, OptionsAreSavedAndOldMapsOpenUnchanged) {
  TONE3000Processor proc;
  auto& mapper = proc.midiMapper;
  ASSERT_TRUE(mapper.setCcMapping("macro1", 4));
  ASSERT_TRUE(mapper.setCcMapping("gateEnabled", 64));
  ASSERT_TRUE(mapper.setCcMapping("scene2", 65));
  // Without options: what earlier versions wrote, to the letter.
  for (const auto& child : mapper.toValueTree())
    EXPECT_EQ(child.getNumProperties(), 3);
  const auto plain = juce::JSON::toString(mapper.getState());
  proc.midiMapper.restoreFromValueTree(mapper.toValueTree().createCopy());
  EXPECT_EQ(juce::JSON::toString(mapper.getState()), plain);

  ASSERT_TRUE(mapper.setMappingOptions("macro1", options({{"min", 0.25}, {"max", 0.75},
                                                          {"invert", true}, {"curve", "log"},
                                                          {"highRes", true}})));
  ASSERT_TRUE(mapper.setMappingOptions("gateEnabled", options({{"mode", "momentary"}})));
  juce::MemoryBlock saved;
  proc.getStateInformation(saved);
  TONE3000Processor reopened;
  reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
  EXPECT_EQ(juce::JSON::toString(reopened.midiMapper.getState()["mappings"]),
            juce::JSON::toString(mapper.getState()["mappings"]));

  // Damaged options fall back; the mapping itself survives.
  auto damaged = mapper.toValueTree().createCopy();
  damaged.getChild(0).setProperty("mode", 17, nullptr);
  damaged.getChild(1).setProperty("min", "low", nullptr);
  mapper.restoreFromValueTree(damaged);
  const juce::var state = mapper.getState();
  EXPECT_EQ(state["mappings"].size(), 3);
  EXPECT_EQ(state["mappings"][0]["mode"].toString(), juce::String("absolute"));
  EXPECT_FALSE(static_cast<bool>(state["mappings"][0]["highRes"]));
}

}  // namespace
