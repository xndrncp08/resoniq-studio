// Effect pedals in the chain
//
// FxEngine's own sound is pinned in fx_engine_tests. These drive pedals
// through the real processor: a pedal plays the moment it is added, survives
// every way a block can be stored and copied, keeps its place when a tone is
// loaded onto it, and stays whole ahead of a (mono) amp model.
#include "Processor.h"
#include "chain_test_helpers.h"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

namespace {

constexpr int kBlock = 512;

double rmsOf(const std::vector<float>& x, size_t from, size_t to) {
  double sum = 0.0;
  for (size_t i = from; i < to; ++i)
    sum += static_cast<double>(x[i]) * x[i];
  return std::sqrt(sum / static_cast<double>(to - from));
}

// A tenth of a second of tone, then silence: what still sounds late is the pedal's own.
std::vector<float> burst(int total, int length = 4800) {
  auto x = makeSine(total, 220.0, 0.25f);
  std::fill(x.begin() + length, x.end(), 0.0f);
  return x;
}

juce::var firstBlock(TONE3000Processor& proc) { return proc.getChainState(-1)["chain"][0]; }

double valueOf(const juce::var& block, const char* param) {
  return static_cast<double>(block["fx"]["values"][param]);
}

struct FxChainTest : ::testing::Test {
  FxChainTest() { start(proc); }
  static void start(TONE3000Processor& p) {
    p.setPlayConfigDetails(2, 2, kFs, kBlock);
    p.prepareToPlay(kFs, kBlock);
  }
  std::string add(const char* kind) { return proc.addFxBlock(kind); }
  ChainTestProcessor proc;
};

}  // namespace

TEST_F(FxChainTest, PlaysTheMomentItIsAdded) {
  const auto in = makeSine(48000, 220.0, 0.05f);
  const auto before = processStereo(proc, in).first;
  const std::string id = add("boost");
  ASSERT_FALSE(id.empty());
  EXPECT_TRUE(static_cast<bool>(firstBlock(proc)["loaded"]));
  EXPECT_FALSE(static_cast<bool>(firstBlock(proc)["modelLoading"]));
  ASSERT_TRUE(proc.setBlockFxParam(id, "gain", 12.0));

  const auto after = processStereo(proc, in).first;
  EXPECT_NEAR(20.0 * std::log10(rmsOf(after, 24000, 47000) / rmsOf(before, 24000, 47000)), 12.0,
              0.5);

  // Off is out of the way entirely.
  ASSERT_TRUE(proc.setBlockParam(id, "enabled", 0.0));
  const auto bypassed = processStereo(proc, in).first;
  EXPECT_NEAR(rmsOf(bypassed, 24000, 47000), rmsOf(before, 24000, 47000), 1.0e-5);
}

TEST_F(FxChainTest, EveryPedalSurvivesSaveAndReopen) {
  for (int k = 0; k < kNumFxKinds; ++k) {
    const FxSpec& spec = fxSpec(static_cast<FxKind>(k));
    SCOPED_TRACE(spec.id);
    ChainTestProcessor source;
    const std::string id = source.addFxBlock(spec.id);
    ASSERT_FALSE(id.empty());
    EXPECT_FLOAT_EQ(static_cast<float>(firstBlock(source)["params"]["mix"]), spec.defaultMix);
    for (int i = 0; i < spec.numParams; ++i) {
      const auto& p = spec.params[static_cast<size_t>(i)];
      ASSERT_TRUE(source.setBlockFxParam(id, p.id, p.isSwitch ? 1.0 : p.min + 0.3 * (p.max - p.min)));
    }
    juce::MemoryBlock saved;
    source.getStateInformation(saved);

    ChainTestProcessor reopened;
    reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    const juce::var was = firstBlock(source), is = firstBlock(reopened);
    EXPECT_EQ(is["blockId"].toString(), was["blockId"].toString());
    EXPECT_EQ(is["tone"]["title"].toString(), juce::String(spec.name));
    EXPECT_EQ(juce::JSON::toString(is["fx"]), juce::JSON::toString(was["fx"]));
    EXPECT_EQ(juce::JSON::toString(is["params"]), juce::JSON::toString(was["params"]));
    EXPECT_TRUE(static_cast<bool>(is["loaded"]));
  }
}

TEST_F(FxChainTest, RejectsWhatItDoesNotKnowAndClampsTheRest) {
  EXPECT_TRUE(add("theremin").empty());
  EXPECT_FALSE(static_cast<bool>(proc.getChainState(-1)["canUndo"]));
  const std::string id = add("delay");
  EXPECT_FALSE(proc.setBlockFxParam(id, "drive", 1.0));
  EXPECT_FALSE(proc.setBlockFxParam("nobody", "time", 1.0));
  ASSERT_TRUE(proc.setBlockFxParam(id, "feedback", 5000.0));
  EXPECT_DOUBLE_EQ(valueOf(firstBlock(proc), "feedback"), 95.0);

  // A pedal from a future build leaves an empty slot, not a broken chain.
  juce::ValueTree block("ChainBlock"), lane("ChainBlocks"), state("ChainSnapshot");
  block.setProperty("id", "blk-x", nullptr);
  block.setProperty("type", "fx", nullptr);
  block.setProperty("fx", "theremin", nullptr);
  lane.appendChild(block, nullptr);
  state.appendChild(lane, nullptr);
  proc.restoreFromTree(state);
  EXPECT_EQ(firstBlock(proc)["kind"].toString(), juce::String("insert"));
}

TEST_F(FxChainTest, AddingAndTurningAKnobAreOneUndoStepEach) {
  const std::string id = add("overdrive");
  for (double v = 4.0; v <= 9.0; v += 0.5)
    ASSERT_TRUE(proc.setBlockFxParam(id, "drive", v));
  ASSERT_TRUE(proc.undoChain());
  EXPECT_DOUBLE_EQ(valueOf(firstBlock(proc), "drive"), 4.0);
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(firstBlock(proc)["kind"].toString(), juce::String("insert"));
  ASSERT_TRUE(proc.redoChain());
  ASSERT_TRUE(proc.redoChain());
  EXPECT_DOUBLE_EQ(valueOf(firstBlock(proc), "drive"), 9.0);
  EXPECT_TRUE(static_cast<bool>(firstBlock(proc)["loaded"]));
}

TEST_F(FxChainTest, APedalLandsAtAPlaceInALane) {
  const auto kinds = [this] {
    juce::StringArray out;
    const juce::var state = proc.getChainState(-1);
    for (const auto& block : *state["chain"].getArray()) out.add(block["fx"]["kind"].toString());
    out.removeEmptyStrings();
    return out.joinIntoString(" ");
  };
  ASSERT_FALSE(proc.addFxBlock("boost", "left", 0).empty());  // takes the free slot
  ASSERT_FALSE(proc.addFxBlock("fuzz", "left", 1).empty());
  EXPECT_EQ(kinds(), juce::String("boost fuzz"));
  ASSERT_FALSE(proc.addFxBlock("chorus", "left", 1).empty());  // parts the two
  EXPECT_EQ(kinds(), juce::String("boost chorus fuzz"));
  ASSERT_TRUE(proc.undoChain());  // one step
  EXPECT_EQ(kinds(), juce::String("boost fuzz"));
  EXPECT_TRUE(proc.addFxBlock("chorus", "right", 0).empty());  // mono: no right lane
  EXPECT_TRUE(proc.addFxBlock("no-such-pedal", "left", 0).empty());
  EXPECT_EQ(kinds(), juce::String("boost fuzz"));
}

TEST_F(FxChainTest, CopiesCarryTheirSettingsAndNeedNoLoad) {
  const std::string id = add("chorus");
  ASSERT_TRUE(proc.setBlockFxParam(id, "rate", 3.0));
  ASSERT_FALSE(proc.duplicateChainBlock(id, "left", 1).empty());
  ASSERT_TRUE(proc.copyChainBlock(id));
  ASSERT_FALSE(proc.pasteChainBlock("left", 2).empty());
  const juce::var state = proc.getChainState(-1);
  for (int i = 0; i < 3; ++i) {
    const juce::var block = state["chain"][i];
    EXPECT_TRUE(static_cast<bool>(block["loaded"])) << i;
    EXPECT_FALSE(static_cast<bool>(block["modelLoading"])) << i;
    EXPECT_NEAR(valueOf(block, "rate"), 3.0, 1.0e-6) << i;
  }
}

TEST_F(FxChainTest, AToneDroppedOnAPedalTakesAFreeSlot) {
  const std::string id = add("compressor");
  const juce::var res = proc.loadLocalTonePath(testFile("a2-amp-test.nam"), id);
  EXPECT_TRUE(res["error"].isVoid()) << res["error"].toString().toStdString();
  ASSERT_TRUE(waitForChainLoaded(proc));
  const juce::var state = proc.getChainState(-1);
  EXPECT_EQ(state["chain"][0]["blockId"].toString(), juce::String(id));
  EXPECT_EQ(state["chain"][0]["fx"]["kind"].toString(), juce::String("compressor"));
  EXPECT_EQ(state["chain"][1]["tone"]["format"].toString(), juce::String("nam"));
}

TEST_F(FxChainTest, ReportsItsTailToTheHost) {
  const double idle = proc.getTailLengthSeconds();
  const std::string id = add("reverb");
  ASSERT_TRUE(proc.setBlockFxParam(id, "decay", 8.0));
  EXPECT_GE(proc.getTailLengthSeconds(), 8.0);
  ASSERT_TRUE(proc.removeChainBlock(id));
  EXPECT_DOUBLE_EQ(proc.getTailLengthSeconds(), idle);
}

TEST_F(FxChainTest, SpreadsAMonoChainAndEchoesAtEveryOversampling) {
  for (const float factorIndex : {-1.0f, 0.0f, 1.0f}) {  // off, then the first two factors
    SCOPED_TRACE(factorIndex);
    ChainTestProcessor rig;
    if (factorIndex >= 0.0f) {
      auto& params = rig.parameters;
      params.getParameter("osEnabled")->setValueNotifyingHost(1.0f);
      auto* factor = params.getParameter("osFactor");
      factor->setValueNotifyingHost(factor->convertTo0to1(factorIndex));
    }
    start(rig);
    const std::string id = rig.addFxBlock("delay");
    ASSERT_TRUE(rig.setBlockFxParam(id, "time", 300.0));
    ASSERT_TRUE(rig.setBlockFxParam(id, "pingpong", 1.0));
    ASSERT_TRUE(rig.setBlockParam(id, "mix", 1.0));
    processStereo(rig, std::vector<float>(48000, 0.0f));
    const auto [l, r] = processStereo(rig, burst(48000));
    // First echo at 300 ms on one side only, the second at 600 ms on the other.
    const double firstL = rmsOf(l, 15000, 18000), firstR = rmsOf(r, 15000, 18000);
    const double secondL = rmsOf(l, 29400, 32400), secondR = rmsOf(r, 29400, 32400);
    EXPECT_GT(std::max(firstL, firstR), 0.02);
    EXPECT_GT(std::max(firstL, firstR), 20.0 * std::min(firstL, firstR));
    EXPECT_EQ(firstL > firstR, secondL < secondR);
  }
}

// An amp model hears one channel. A ping-pong ahead of it must still hand it
// every echo.
TEST_F(FxChainTest, PingPongAheadOfAnAmpKeepsEveryEcho) {
  auto echoes = [](bool pingPong) {
    ChainTestProcessor rig;
    juce::ValueTree lane("ChainBlocks"), state("ChainSnapshot"), pedal("ChainBlock"), fx("Fx");
    pedal.setProperty("id", "blk-delay", nullptr);
    pedal.setProperty("type", "fx", nullptr);
    pedal.setProperty("fx", "delay", nullptr);
    fx.setProperty("time", 300.0, nullptr);
    fx.setProperty("pingpong", pingPong ? 1.0 : 0.0, nullptr);
    pedal.appendChild(fx, nullptr);
    lane.appendChild(pedal, nullptr);
    lane.appendChild(makeNamBlockTree("blk-amp", 1, 100), nullptr);
    state.appendChild(lane, nullptr);
    start(rig);
    rig.restoreFromTree(state);
    EXPECT_TRUE(waitForChainLoaded(rig));
    processStereo(rig, std::vector<float>(48000, 0.0f));
    return processStereo(rig, burst(48000)).first;
  };
  const auto plain = echoes(false), pingPong = echoes(true);
  EXPECT_GT(rmsOf(plain, 15000, 18000), 1.0e-3);
  for (const size_t at : {15000u, 29400u})
    EXPECT_NEAR(rmsOf(pingPong, at, at + 3000) / rmsOf(plain, at, at + 3000), 1.0, 0.05) << at;
}

// The meter poll carries how hard the pedals that hold a level down are working.
TEST_F(FxChainTest, ReportsReductionOfCompressorAndLimiter) {
  for (const char* kind : {"compressor", "limiter"}) {
    const std::string id = add(kind);
    ASSERT_FALSE(id.empty());
    processStereo(proc, makeSine(24000, 220.0, 0.9f));
    const juce::var levels = proc.getMeterLevels()["blocks"][juce::Identifier(id)];
    EXPECT_GT(static_cast<double>(levels["reduction"]), 1.0) << kind;
    proc.removeChainBlock(id);
  }
}

TEST_F(FxChainTest, SwitchesWithPresets) {
  const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                       .getChildFile("resoniq-fx-preset-tests-" + juce::Uuid().toString());
  dir.createDirectory();
  {
    ChainTestProcessor rig;
    rig.setPresetStoreForTesting(dir);
    const std::string id = rig.addFxBlock("phaser");
    ASSERT_TRUE(rig.setBlockFxParam(id, "rate", 5.0));
    const juce::var saved = rig.savePreset("Swirl");
    ASSERT_TRUE(saved.isObject());
    letAudioGoIdle();
    ASSERT_TRUE(rig.setBlockFxParam(id, "rate", 0.1));
    ASSERT_TRUE(rig.loadPreset(saved["id"].toString()));
    ASSERT_TRUE(waitForChainLoaded(rig));
    EXPECT_NEAR(valueOf(firstBlock(rig), "rate"), 5.0, 1.0e-6);
  }
  dir.deleteRecursively();
}
