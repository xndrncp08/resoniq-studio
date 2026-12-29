// getPerformanceMetrics: per-block and whole-callback figures, clip counts,
// latency breakdown and reset.
#include "LoadMeter.h"
#include "chain_test_helpers.h"

#include <gtest/gtest.h>

namespace {

constexpr int kBlock = 256;

double number(const juce::var& v, const char* key) { return static_cast<double>(v[key]); }

void restoreAmpAndCab(ChainTestProcessor& proc, double rate = kFs) {
  proc.setPlayConfigDetails(2, 2, rate, kBlock);
  proc.prepareToPlay(rate, kBlock);
  juce::ValueTree snapshot("ChainSnapshot"), lane("ChainBlocks");
  lane.appendChild(makeNamBlockTree("amp", 1, 100), nullptr);
  lane.appendChild(makeIrBlockTree("cab", 2, 200), nullptr);
  snapshot.appendChild(lane, nullptr);
  proc.restoreFromTree(snapshot);
  ASSERT_TRUE(waitForChainLoaded(proc));
}

}  // namespace

TEST(LoadMeterTest, SmoothsKeepsThePeakAndCountsOverruns) {
  CallbackLoad load;
  for (int i = 0; i < 200; ++i)
    load.add(100.0, 1000.0);
  EXPECT_NEAR(load.time.getSmoothedMicros(), 100.0f, 1.0e-3f);
  EXPECT_NEAR(load.time.getSmoothedLoad(), 0.1f, 1.0e-6f);
  load.add(1500.0, 1000.0);
  EXPECT_FLOAT_EQ(load.time.getPeakMicros(), 1500.0f);
  EXPECT_FLOAT_EQ(load.time.getPeakLoad(), 1.5f);
  EXPECT_LT(load.time.getSmoothedMicros(), 110.0f) << "one slow callback must not swamp the readout";
  EXPECT_EQ(load.callbacks.load(), 201u);
  EXPECT_EQ(load.overBudget.load(), 1u);

  load.resetRequested.store(true);
  load.add(50.0, 1000.0);
  EXPECT_FLOAT_EQ(load.time.getPeakMicros(), 50.0f);
  EXPECT_EQ(load.callbacks.load(), 1u);
}

TEST(PerformanceMetricsTest, ReportsEveryBlockAndTheCallback) {
  ChainTestProcessor proc;
  restoreAmpAndCab(proc);
  proc.resetPerformanceMetrics();
  processStereo(proc, makeSine(100 * kBlock, 220.0, 0.1f), kBlock);

  const juce::var m = proc.getPerformanceMetrics();
  EXPECT_NEAR(number(m, "budgetUs"), 1.0e6 * kBlock / kFs, 1.0e-6);
  EXPECT_EQ(static_cast<int>(m["callback"]["callbacks"]), 100);
  EXPECT_GT(number(m["callback"], "smoothedUs"), 0.0);
  EXPECT_GE(number(m["callback"], "peakUs"), number(m["callback"], "smoothedUs"));
  EXPECT_NEAR(number(m["callback"], "peakPercent"),
              100.0 * number(m["callback"], "peakUs") / number(m, "budgetUs"), 1.0e-2);

  ASSERT_EQ(m["blocks"].size(), 2);
  double sum = 0.0;
  for (int i = 0; i < 2; ++i) {
    const juce::var block = m["blocks"][i];
    EXPECT_EQ(block["blockId"].toString(), juce::String(i == 0 ? "amp" : "cab"));
    EXPECT_EQ(block["lane"].toString(), juce::String("left"));
    EXPECT_GT(number(block, "smoothedUs"), 0.0);
    sum += number(block, "smoothedUs");
  }
  // A mono chain without oversampling runs its blocks inside the callback.
  EXPECT_LE(sum, number(m["callback"], "smoothedUs"));

  proc.resetPerformanceMetrics();
  const juce::var cleared = proc.getPerformanceMetrics();
  EXPECT_EQ(static_cast<int>(cleared["callback"]["callbacks"]), 0);
  EXPECT_EQ(number(cleared["callback"], "peakUs"), 0.0);
  EXPECT_EQ(number(cleared["blocks"][0], "peakUs"), 0.0);
}

TEST(PerformanceMetricsTest, CountsClipsWhereTheyHappen) {
  ChainTestProcessor proc;
  proc.setPlayConfigDetails(2, 2, kFs, kBlock);
  proc.prepareToPlay(kFs, kBlock);
  const std::string quiet = proc.addFxBlock("boost");
  const std::string loud = proc.addFxBlock("boost");
  proc.setBlockParam(quiet, "mix", 0.0);
  proc.setBlockParam(loud, "mix", 0.0);
  processStereo(proc, makeSine(48000, 220.0, 0.1f), kBlock);
  juce::var blocks = proc.getPerformanceMetrics()["blocks"];
  for (int i = 0; i < 2; ++i) {
    EXPECT_EQ(static_cast<int>(blocks[i]["inputClips"]), 0);
    EXPECT_EQ(static_cast<int>(blocks[i]["outputClips"]), 0);
  }

  // +24 dB on the way out of the first pedal: its output clips, so does the
  // second one's input, and the first one's input stays clean.
  proc.setBlockParam(quiet, "outputGain", 1.0);
  processStereo(proc, makeSine(48000, 220.0, 0.1f), kBlock);
  blocks = proc.getPerformanceMetrics()["blocks"];
  EXPECT_EQ(static_cast<int>(blocks[0]["inputClips"]), 0);
  EXPECT_GT(static_cast<int>(blocks[0]["outputClips"]), 100);
  EXPECT_GT(static_cast<int>(blocks[1]["inputClips"]), 100);
}

TEST(PerformanceMetricsTest, BreaksDownTheLatency) {
  ChainTestProcessor proc;
  proc.setPlayConfigDetails(2, 2, 44100.0, kBlock);
  proc.prepareToPlay(44100.0, kBlock);
  const juce::var plain = proc.getPerformanceMetrics()["latency"];
  EXPECT_GT(static_cast<int>(plain["resamplerSamples"]), 0);
  EXPECT_EQ(static_cast<int>(plain["pitchShiftSamples"]), 0);
  EXPECT_EQ(static_cast<int>(plain["samples"]), proc.getLatencySamples());

  proc.getParameters().getParameter("pitchEnabled")->setValueNotifyingHost(1.0f);
  proc.prepareToPlay(44100.0, kBlock);
  const juce::var shifted = proc.getPerformanceMetrics()["latency"];
  EXPECT_GT(static_cast<int>(shifted["pitchShiftSamples"]), 0);
  EXPECT_EQ(static_cast<int>(shifted["samples"]), proc.getLatencySamples());
  EXPECT_NEAR(number(shifted, "ms"), 1000.0 * proc.getLatencySamples() / 44100.0, 1.0e-6);
}
