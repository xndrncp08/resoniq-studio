// The branch's frequency split: the crossover on its own (FrequencySplit.h)
// and through the processor (plugin/docs/chain-merge-spec.md).
#include "FrequencySplit.h"
#include "chain_test_helpers.h"

#include <gtest/gtest.h>

namespace {

constexpr int kBlock = 512;

std::vector<double> testFrequencies(double top) {
  std::vector<double> f;
  for (double hz = 30.0; hz < top; hz *= 1.19)
    f.push_back(hz);
  return f;
}

// Magnitude of an impulse response at one frequency, in dB.
double responseDb(const std::vector<float>& h, double hz, double fs) {
  std::complex<double> sum;
  for (size_t i = 0; i < h.size(); ++i)
    sum += static_cast<double>(h[i]) * std::polar(1.0, -2.0 * kPi * hz * static_cast<double>(i) / fs);
  return 20.0 * std::log10(std::max(std::abs(sum), 1.0e-12));
}

struct Bands {
  std::vector<float> low, high;
  std::vector<float> sum() const {
    std::vector<float> s = low;
    for (size_t i = 0; i < s.size(); ++i)
      s[i] += high[i];
    return s;
  }
};

Bands impulseThrough(double fs, float hz) {
  FrequencySplit split;
  split.prepare(fs);
  split.snapTo(hz);
  Bands b;
  b.low.assign(static_cast<size_t>(fs / 2), 0.0f);
  b.high = b.low;
  b.low[0] = 1.0f;
  split.process(b.low.data(), b.high.data(), static_cast<int>(b.low.size()), hz);
  return b;
}

struct Config {
  double hostRate = kFs;
  int channels = 2;
  int blockSize = kBlock;
  bool oversample = false;
  bool merged = true;
};

void prepare(ChainTestProcessor& proc, const Config& c) {
  proc.setPlayConfigDetails(c.channels, c.channels, c.hostRate, c.blockSize);
  if (c.oversample) {
    proc.getParameters().getParameter("osEnabled")->setValueNotifyingHost(1.0f);
    proc.getParameters().getParameter("osFactor")->setValueNotifyingHost(1.0f);  // 8x
  }
  proc.prepareToPlay(c.hostRate, c.blockSize);
}

std::string firstSlot(TONE3000Processor& proc, const char* lane) {
  return proc.getChainState(-1)[lane][0]["blockId"].toString().toStdString();
}

// A stereo rig of empty chains, branched, and merged if asked.
void route(ChainTestProcessor& proc, bool merged) {
  proc.setStereoMode(true);
  ASSERT_TRUE(proc.setChainBranch("left", firstSlot(proc, "chain")));
  if (merged)
    ASSERT_TRUE(proc.setChainMerge("left", firstSlot(proc, "chain")));
}

// What an impulse leaves on the outputs, summed as the two speakers do.
std::vector<float> rigImpulse(const Config& c, bool split, double hz) {
  ChainTestProcessor proc;
  prepare(proc, c);
  // Only the split is under test, not the tone stack or the gate.
  proc.getParameters().getParameter("toneEqEnabled")->setValueNotifyingHost(0.0f);
  proc.getParameters().getParameter("gateEnabled")->setValueNotifyingHost(0.0f);
  route(proc, c.merged);
  if (split) {
    EXPECT_TRUE(proc.setBranchMode("split"));
    EXPECT_TRUE(proc.setBranchCrossover(hz));
  }
  juce::AudioBuffer<float> buffer(c.channels, c.blockSize);
  juce::MidiBuffer midi;
  const int settle = static_cast<int>(c.hostRate / c.blockSize) + 1;
  std::vector<float> out;
  for (int b = 0; b < 2 * settle; ++b) {
    buffer.clear();
    if (b == settle)
      for (int ch = 0; ch < c.channels; ++ch)
        for (int i : {0, 1})  // 96 kHz comes down to every other sample
          buffer.setSample(ch, i, 0.25f);
    proc.processBlock(buffer, midi);
    if (b >= settle)
      for (int i = 0; i < c.blockSize; ++i)
        out.push_back(buffer.getSample(0, i) + (c.channels > 1 ? buffer.getSample(1, i) : 0.0f));
  }
  return out;
}

}  // namespace

TEST(FrequencySplitTest, BandsAddUpFlatAtEveryRate) {
  for (const double fs : {48000.0, 96000.0, 384000.0})
    for (const float hz : {60.0f, 500.0f, 6000.0f}) {
      SCOPED_TRACE(juce::String(fs) + " Hz, crossover " + juce::String(hz));
      const auto sum = impulseThrough(fs, hz).sum();
      for (const double f : testFrequencies(20000.0))
        EXPECT_NEAR(responseDb(sum, f, fs), 0.0, 0.1) << f;
    }
}

TEST(FrequencySplitTest, EachBandFallsAwayAtFourthOrder) {
  const auto bands = impulseThrough(kFs, 500.0f);
  EXPECT_NEAR(responseDb(bands.low, 500.0, kFs), -6.02, 0.1);
  EXPECT_NEAR(responseDb(bands.high, 500.0, kFs), -6.02, 0.1);
  EXPECT_NEAR(responseDb(bands.low, 60.0, kFs), 0.0, 0.1);
  EXPECT_NEAR(responseDb(bands.high, 6000.0, kFs), 0.0, 0.1);
  EXPECT_LT(responseDb(bands.low, 2000.0, kFs), -47.0);   // two octaves above
  EXPECT_LT(responseDb(bands.high, 125.0, kFs), -47.0);  // two octaves below
}

TEST(FrequencySplitTest, CrossoverGlidesWithoutSteps) {
  for (const int block : {1, 32, 333}) {
    SCOPED_TRACE(block);
    FrequencySplit split;
    split.prepare(kFs);
    split.snapTo(60.0f);
    auto low = makeSine(48000, 300.0, 0.5f);
    std::vector<float> high(low.size());
    const float ownStep = 0.5f * static_cast<float>(2.0 * kPi * 300.0 / kFs);
    for (size_t at = 0; at < low.size(); at += static_cast<size_t>(block)) {
      const int n = std::min(block, static_cast<int>(low.size() - at));
      // Full travel and back, a jump every quarter second.
      const float hz = (at / 12000) % 2 == 0 ? 60.0f : 6000.0f;
      split.process(low.data() + at, high.data() + at, n, hz);
    }
    for (size_t i = 9600; i < low.size(); ++i) {
      ASSERT_LE(std::abs(low[i] - low[i - 1]), 1.3f * ownStep) << i;
      ASSERT_LE(std::abs(high[i] - high[i - 1]), 1.3f * ownStep) << i;
    }
    EXPECT_EQ(FrequencySplit::sanitize(std::nan("")), FrequencySplit::kDefaultHz);
    EXPECT_EQ(FrequencySplit::sanitize(1.0), 60.0f);
    EXPECT_EQ(FrequencySplit::sanitize(1.0e9), 6000.0f);
  }
}

// Empty chains, default pans: the split costs nothing but phase, at the same
// level as the plain branch. Checked against the plain branch so the
// resampler's own top end stays out of it.
TEST(BranchSplitTest, EmptyChainsAddUpFlat) {
  for (const Config& c : {Config{}, Config{44100.0}, Config{96000.0}, Config{48000.0, 2, 77},
                          Config{48000.0, 2, kBlock, true}, Config{48000.0, 1},
                          Config{48000.0, 1, kBlock, false, false}}) {
    SCOPED_TRACE(juce::String(c.hostRate) + " Hz, " + juce::String(c.channels) + " channels, " +
                 juce::String(c.blockSize) + " samples, " + (c.oversample ? "8x" : "1x") +
                 (c.merged ? ", merged" : ""));
    const auto plain = rigImpulse(c, false, 0.0);
    for (const double hz : {60.0, 700.0, 6000.0}) {
      const auto split = rigImpulse(c, true, hz);
      // In stereo the plain branch is the same signal from both speakers.
      const double same = c.channels > 1 ? -6.02 : 0.0;
      for (const double f : testFrequencies(16000.0))
        ASSERT_NEAR(responseDb(split, f, c.hostRate), responseDb(plain, f, c.hostRate) + same, 0.1)
            << f << " Hz, crossover " << hz;
    }
  }
}

TEST(BranchSplitTest, LowGoesLeftAndHighGoesRight) {
  ChainTestProcessor proc;
  prepare(proc, {});
  route(proc, false);
  ASSERT_TRUE(proc.setBranchMode("split"));
  ASSERT_TRUE(proc.setBranchCrossover(1000.0));
  const auto levels = [&](double hz) {
    const auto out = processStereo(proc, makeSine(48000 - 48000 % kBlock, hz, 0.25f));
    const auto rms = [](const std::vector<float>& x) {
      double sum = 0.0;
      for (size_t i = x.size() / 2; i < x.size(); ++i)
        sum += static_cast<double>(x[i]) * x[i];
      return std::sqrt(sum / static_cast<double>(x.size() / 2));
    };
    return std::pair{rms(out.first), rms(out.second)};
  };
  levels(100.0);
  const auto bass = levels(100.0), treble = levels(9000.0);
  EXPECT_GT(bass.first, 100.0 * bass.second);
  EXPECT_GT(treble.second, 100.0 * treble.first);
}

TEST(BranchSplitTest, NeedsABranchAndKnownValues) {
  ChainTestProcessor proc;
  EXPECT_FALSE(proc.setBranchMode("split"));
  EXPECT_FALSE(proc.setBranchCrossover(300.0));
  route(proc, false);
  EXPECT_EQ(proc.getChainState(-1)["branch"]["mode"].toString(), juce::String("full"));
  EXPECT_FALSE(proc.setBranchMode("full"));
  EXPECT_FALSE(proc.setBranchMode("sideways"));
  EXPECT_FALSE(proc.setBranchCrossover(std::nan("")));
  EXPECT_TRUE(proc.setBranchMode("split"));
  EXPECT_TRUE(proc.setBranchCrossover(20000.0));
  EXPECT_DOUBLE_EQ(static_cast<double>(proc.getChainState(-1)["branch"]["crossoverHz"]), 6000.0);
  // A branch made again starts over.
  ASSERT_TRUE(proc.clearChainBranch());
  ASSERT_TRUE(proc.setChainBranch("left", firstSlot(proc, "chain")));
  EXPECT_EQ(proc.getChainState(-1)["branch"]["mode"].toString(), juce::String("full"));
  EXPECT_DOUBLE_EQ(static_cast<double>(proc.getChainState(-1)["branch"]["crossoverHz"]), 500.0);
}

TEST(BranchSplitTest, TravelsWithUndoSwapStateAndPresets) {
  ChainTestProcessor proc;
  const auto branch = [](TONE3000Processor& p) {
    const juce::var b = p.getChainState(-1)["branch"];
    return b["mode"].toString() + " " + b["crossoverHz"].toString();
  };
  route(proc, true);
  proc.setBranchMode("split");
  // One drag, one undo step.
  proc.setBranchCrossover(300.0);
  proc.setBranchCrossover(800.0);
  EXPECT_EQ(branch(proc), "split 800.0");
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(branch(proc), "split 500.0");
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(branch(proc), "full 500.0");
  ASSERT_TRUE(proc.redoChain());
  ASSERT_TRUE(proc.redoChain());
  EXPECT_EQ(branch(proc), "split 800.0");
  ASSERT_TRUE(proc.swapChains());
  EXPECT_EQ(branch(proc), "split 800.0");

  juce::MemoryBlock state;
  proc.getStateInformation(state);
  ChainTestProcessor restored;
  restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  EXPECT_EQ(branch(restored), "split 800.0");

  const auto store = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("split-tests-" + juce::Uuid().toString());
  store.createDirectory();
  proc.setPresetStoreForTesting(store);
  const juce::String id = proc.savePreset("Split")["id"].toString();
  proc.setBranchMode("full");
  proc.setBranchCrossover(100.0);
  ASSERT_TRUE(proc.loadPreset(id));
  EXPECT_EQ(branch(proc), "split 800.0");
  store.deleteRecursively();

  // A rig saved before the split existed, and one with rubbish in it.
  juce::ValueTree old("ChainSnapshot");
  old.setProperty("stereoEnabled", true, nullptr);
  old.setProperty("branched", true, nullptr);
  old.setProperty("branchSide", "left", nullptr);
  proc.restoreFromTree(old);
  EXPECT_EQ(branch(proc), "full 500.0");
  old.setProperty("branchMode", "split", nullptr);
  old.setProperty("branchCrossover", std::numeric_limits<double>::quiet_NaN(), nullptr);
  proc.restoreFromTree(old);
  EXPECT_EQ(branch(proc), "split 500.0");
}

TEST(BranchSplitTest, ModeAndCrossoverChangeWithoutClicks) {
  ChainTestProcessor proc;
  prepare(proc, {});
  route(proc, true);
  ClickWatch watch(proc);
  EXPECT_LE(watch.during([&] {
    EXPECT_TRUE(proc.setBranchMode("split"));
    juce::Thread::sleep(100);
    for (const double hz : {6000.0, 60.0, 250.0, 3000.0}) {
      EXPECT_TRUE(proc.setBranchCrossover(hz));
      juce::Thread::sleep(30);
    }
    EXPECT_TRUE(proc.setBranchMode("full"));
  }), 1.5f * watch.steady);
}
