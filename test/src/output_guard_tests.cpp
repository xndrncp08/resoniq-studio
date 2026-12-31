// Output safety: the silent start, non-finite samples and runaway levels
// (OutputGuard.h), on its own and through the whole processor.
#include "OutputGuard.h"
#include "chain_test_helpers.h"

#include <gtest/gtest.h>

#include <limits>

#include "json.hpp"

namespace {

constexpr int kBlock = 256;
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

// Streams `x` through the guard on two equal channels.
std::vector<float> guarded(OutputGuard& guard, std::vector<float> x, int block = kBlock,
                           bool ready = true) {
  std::vector<float> other = x;
  for (size_t at = 0; at < x.size(); at += static_cast<size_t>(block)) {
    const int n = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), x.size() - at));
    float* channels[2] = {x.data() + at, other.data() + at};
    guard.process(channels, 2, n, ready);
  }
  EXPECT_EQ(x, other);
  return x;
}

float peakOf(const std::vector<float>& x, size_t from = 0, size_t to = SIZE_MAX) {
  float peak = 0.0f;
  for (size_t i = from; i < std::min(to, x.size()); ++i)
    peak = std::max(peak, std::abs(x[i]));
  return peak;
}

OutputGuard& opened(OutputGuard& guard) {
  guard.prepare(kFs, /*openAtOnce=*/true);
  return guard;
}

int events(TONE3000Processor& proc) {
  return static_cast<int>(proc.getPerformanceMetrics()["output"]["nonFiniteEvents"]);
}

void prepare(ChainTestProcessor& proc, double rate = kFs) {
  proc.setPlayConfigDetails(2, 2, rate, kBlock);
  proc.prepareToPlay(rate, kBlock);
}

void restoreLane(ChainTestProcessor& proc, const std::vector<juce::ValueTree>& blocks) {
  juce::ValueTree snapshot("ChainSnapshot"), lane("ChainBlocks");
  for (const auto& block : blocks)
    lane.appendChild(block, nullptr);
  snapshot.appendChild(lane, nullptr);
  proc.restoreFromTree(snapshot);
  ASSERT_TRUE(waitForChainLoaded(proc));
}

}  // namespace

TEST(OutputGuardTest, StartsSilentThenRampsIn) {
  for (const int block : {1, 37, 256, 4096}) {
    SCOPED_TRACE(block);
    OutputGuard guard;
    guard.prepare(kFs, false);
    const auto out = guarded(guard, std::vector<float>(9600, 1.0f), block);
    const auto settle = static_cast<size_t>(OutputGuard::kSettleSeconds * kFs);
    const auto ramp = static_cast<size_t>(OutputGuard::kRampSeconds * kFs);
    EXPECT_EQ(peakOf(out, 0, settle), 0.0f);
    for (size_t i = 1; i < out.size(); ++i)
      ASSERT_LE(std::abs(out[i] - out[i - 1]), 1.01f / static_cast<float>(ramp));
    EXPECT_EQ(out[settle + ramp + static_cast<size_t>(block) + 1], 1.0f);
  }
}

TEST(OutputGuardTest, WaitsForTheEngineButNotForever) {
  OutputGuard guard;
  guard.prepare(kFs, false);
  EXPECT_EQ(peakOf(guarded(guard, std::vector<float>(90000, 1.0f), kBlock, false)), 0.0f);
  EXPECT_EQ(guarded(guard, std::vector<float>(24000, 1.0f), kBlock, false).back(), 1.0f);
}

TEST(OutputGuardTest, HotSignalPassesBitForBit) {
  OutputGuard guard;
  // A full-scale sine through the main output knob at its +24 dB maximum.
  const auto in = makeSine(5 * 48000, 82.4, 15.85f);
  EXPECT_EQ(guarded(opened(guard), in, 64), in);
  EXPECT_FALSE(guard.isRunaway());
  // One enormous click is not a runaway either.
  std::vector<float> click(48000, 0.1f);
  click[1000] = 1.0e6f;
  EXPECT_EQ(guarded(guard, click), click);
  EXPECT_FALSE(guard.isRunaway());
}

TEST(OutputGuardTest, RunawayRampsToSilenceUntilCleared) {
  OutputGuard guard;
  const auto out = guarded(opened(guard), std::vector<float>(48000, 200.0f));
  EXPECT_TRUE(guard.isRunaway());
  EXPECT_EQ(guard.getRunawayEvents(), 1u);
  EXPECT_EQ(peakOf(out, 12000), 0.0f) << "still sounding after a quarter of a second";
  for (size_t i = 1; i < out.size(); ++i)
    ASSERT_LE(std::abs(out[i] - out[i - 1]), 0.2f) << "at " << i;

  const std::vector<float> normal(24000, 0.5f);
  EXPECT_EQ(peakOf(guarded(guard, normal)), 0.0f) << "must wait for the player";
  guard.clear();
  EXPECT_EQ(guarded(guard, normal).back(), 0.5f);
  EXPECT_FALSE(guard.isRunaway());
}

TEST(OutputGuardTest, NonFiniteBlockIsSilencedAndCountedOnce) {
  for (const float bad : {kNan, std::numeric_limits<float>::infinity(), -1.0e30f}) {
    OutputGuard guard;
    std::vector<float> in(24000, 0.5f);
    in[4 * kBlock + 7] = bad;
    in[5 * kBlock + 9] = bad;
    const auto out = guarded(opened(guard), in);
    EXPECT_EQ(peakOf(out, 0, 4 * kBlock), 0.5f);
    EXPECT_EQ(peakOf(out, 4 * kBlock, 6 * kBlock), 0.0f);
    EXPECT_EQ(guard.getNonFiniteEvents(), 1u);
    EXPECT_EQ(out.back(), 0.5f);
    for (const float x : out)
      ASSERT_TRUE(std::isfinite(x));
  }
}

TEST(OutputSafetyTest, StartNeverJumpsAboveTheSettledLevel) {
  for (const double rate : {44100.0, 48000.0, 96000.0}) {
    SCOPED_TRACE(rate);
    ChainTestProcessor proc;
    prepare(proc, rate);
    auto amp = makeNamBlockTree("amp", 1, 100);
    amp.setProperty("outputGain", 0.0f, nullptr);  // -24 dB
    restoreLane(proc, {amp, makeIrBlockTree("cab", 2, 200)});
    // The device restarts with the rig loaded.
    prepare(proc, rate);
    const auto out =
        processStereo(proc, makeSine(static_cast<int>(rate) * 2, 220.0, 0.3f, rate), kBlock).first;
    const auto second = static_cast<size_t>(rate);
    EXPECT_EQ(peakOf(out, 0, second / 25), 0.0f);
    EXPECT_GT(peakOf(out, second), 0.0f);
    EXPECT_LE(peakOf(out, 0, second), 1.1f * peakOf(out, second, second * 19 / 10));
  }
}

TEST(OutputSafetyTest, OfflineRenderKeepsItsFirstSamples) {
  ChainTestProcessor proc;
  proc.setNonRealtime(true);
  prepare(proc);
  const auto in = makeSine(4800, 1000.0, 0.25f);
  EXPECT_GT(peakOf(processStereo(proc, in, kBlock).first, 0, 480), 0.05f);
}

// The oversampling factor changed while the device was stopped, so its start
// finds the amp being rebuilt: the un-amped signal must not come through.
TEST(OutputSafetyTest, StaysSilentWhileTheAmpIsRebuilt) {
  ChainTestProcessor proc;
  prepare(proc);
  std::vector<juce::ValueTree> amps;
  for (int i = 0; i < 3; ++i) {
    amps.push_back(makeNamBlockTree("amp" + juce::String(i), i, 100 + i));
    amps.back().setProperty("slimSize", 1.0, nullptr);
  }
  restoreLane(proc, amps);
  proc.getParameters().getParameter("osEnabled")->setValueNotifyingHost(1.0f);
  proc.getParameters().getParameter("osFactor")->setValueNotifyingHost(1.0f);
  const auto loaded = [&] {
    const juce::var chain = proc.getChainState(-1)["chain"];
    for (int i = 0; i < 3; ++i)
      if (!static_cast<bool>(chain[i]["loaded"]))
        return false;
    return true;
  };
  const auto in = makeSine(kBlock, 1000.0, 0.25f);
  int waited = 0;
  // On a busy machine a rebuild can be over before the first callback: try again.
  for (int attempt = 0; waited == 0 && attempt < 20; ++attempt) {
    prepare(proc);
    while (waited < 300) {
      const auto out = processStereo(proc, in, kBlock).first;
      if (loaded())
        break;
      ++waited;
      ASSERT_EQ(peakOf(out), 0.0f);
      juce::Thread::sleep(1);
    }
  }
  EXPECT_GT(waited, 0) << "every rebuild was over before the first callback";
  EXPECT_TRUE(waitForChainLoaded(proc));
  EXPECT_GT(peakOf(processStereo(proc, makeSine(24000, 1000.0, 0.25f), kBlock).first, 12000), 0.0f);
}

TEST(OutputSafetyTest, BadInputLeavesNoTrace) {
  ChainTestProcessor proc, reference;
  for (auto* p : {&proc, &reference}) {
    prepare(*p);
    restoreLane(*p, {makeNamBlockTree("amp", 1, 100), makeIrBlockTree("cab", 2, 200)});
    p->setBlockEqBand("cab", 2, eqBandVar("bell", 700.0, 6.0, 1.0));
  }
  auto in = makeSine(3 * 48000, 220.0, 0.2f);
  const auto want = processStereo(reference, in, kBlock).first;
  in[48000] = kNan;
  const auto got = processStereo(proc, in, kBlock).first;
  for (const float x : got)
    ASSERT_TRUE(std::isfinite(x));
  EXPECT_EQ(events(proc), 1);
  EXPECT_EQ(events(reference), 0);
  EXPECT_EQ(static_cast<int>(proc.getPerformanceMetrics()["blocks"][0]["faults"]), 0);
  for (size_t i = 2 * 48000; i + kBlock < want.size(); ++i)
    ASSERT_NEAR(got[i], want[i], 1.0e-4f) << "at " << i;
}

// A level only a broken signal has overflows inside the first cabinet. That
// block is silenced and reset, the ones after it never hear of it.
TEST(OutputSafetyTest, OnlyTheFaultyBlockIsReset) {
  ChainTestProcessor proc, reference;
  for (auto* p : {&proc, &reference}) {
    prepare(*p);
    restoreLane(*p, {makeIrBlockTree("first", 1, 100), makeIrBlockTree("second", 2, 200)});
    p->setBlockParam("first", "inputGain", 1.0);
    p->setBlockEqBand("first", 2, eqBandVar("bell", 700.0, 6.0, 1.0));
  }
  auto in = makeSine(4 * 48000, 220.0, 0.02f);
  const auto want = processStereo(reference, in, kBlock).first;
  for (size_t i = 0; i < kBlock; ++i)
    in[187 * kBlock + i] *= 2.5e19f;
  const auto got = processStereo(proc, in, kBlock).first;
  for (const float x : got)
    ASSERT_TRUE(std::isfinite(x));
  const juce::var blocks = proc.getPerformanceMetrics()["blocks"];
  EXPECT_GT(static_cast<int>(blocks[0]["faults"]), 0);
  EXPECT_EQ(static_cast<int>(blocks[1]["faults"]), 0);
  EXPECT_EQ(events(proc), 1);
  EXPECT_FALSE(proc.isOutputRunaway());
  for (size_t i = 3 * 48000; i + kBlock < want.size(); ++i)
    ASSERT_NEAR(got[i], want[i], 1.0e-4f) << "at " << i;
}

// A damaged capture whose output is never a number: silent at first, then
// taken out like one that throws.
TEST(OutputSafetyTest, CaptureThatNeverRecoversIsTakenOut) {
  auto model = nlohmann::json::parse(
      testFile("../../plugin/NeuralAmpModelerCore/example_models/lstm.nam")
          .loadFileAsString()
          .toStdString());
  model["weights"].back() = 1.0e39;
  const std::string bytes = model.dump();
  auto amp = makeNamBlockTree("amp", 1, 100);
  amp.getChildWithName("ModelCache")
      .getChild(0)
      .setProperty("data", juce::MemoryBlock(bytes.data(), bytes.size()), nullptr);

  ChainTestProcessor proc;
  prepare(proc);
  restoreLane(proc, {amp});
  const auto in = makeSine(24000, 1000.0, 0.1f);
  EXPECT_EQ(peakOf(processStereo(proc, in, kBlock).first), 0.0f);
  EXPECT_EQ(events(proc), 1);
  for (int i = 0; i < 2; ++i)
    processStereo(proc, in, kBlock);
  EXPECT_FALSE(static_cast<bool>(proc.getChainState(-1)["chain"][0]["loaded"]));
  EXPECT_NEAR(peakOf(processStereo(proc, in, kBlock).first, 12000), 0.1f, 0.01f);
  // Asked for again, it is on its way like any other load.
  EXPECT_TRUE(proc.retryModelLoad("amp"));
  EXPECT_TRUE(static_cast<bool>(proc.getChainState(-1)["chain"][0]["modelLoading"]));
  EXPECT_FALSE(proc.retryModelLoad("amp"));
}

TEST(OutputSafetyTest, RunawayIsShownAndCleared) {
  ChainTestProcessor proc;
  prepare(proc);
  processStereo(proc, std::vector<float>(24000, 0.1f), kBlock);
  processStereo(proc, makeSine(48000, 220.0, 2000.0f), kBlock);
  EXPECT_TRUE(proc.isOutputRunaway());
  EXPECT_TRUE(static_cast<bool>(proc.getMeterLevels()["runaway"]));
  EXPECT_FLOAT_EQ(static_cast<float>(proc.getMeterLevels()["output"][0]), -60.0f);
  const auto in = makeSine(48000, 220.0, 0.1f);
  EXPECT_EQ(peakOf(processStereo(proc, in, kBlock).first), 0.0f);
  proc.clearOutputRunaway();
  EXPECT_GT(peakOf(processStereo(proc, in, kBlock).first, 24000), 0.05f);
  EXPECT_FALSE(proc.isOutputRunaway());
  EXPECT_EQ(static_cast<int>(proc.getPerformanceMetrics()["output"]["runawayEvents"]), 1);
}
