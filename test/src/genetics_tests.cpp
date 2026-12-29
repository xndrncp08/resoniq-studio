// Tone Genetics: the generator (RigGenetics.h) on its own, then the
// candidates in a rig (ProcessorGenetics.cpp).
#include "Processor.h"
#include "RigGenetics.h"
#include "live_control_test_helpers.h"

#include <gtest/gtest.h>

#include <limits>
#include <map>
#include <set>

namespace {

using Kind = BlockControl::Kind;

// The genes of a rig as the processor lists them, without a processor.
struct Rig {
  std::vector<Gene> genes;
  int blocks = 0;

  int add(ChainBlockType type, FxKind kind = FxKind::Compressor) {
    ChainBlock block("gene", type);
    if (type == ChainBlockType::FX) {
      block.fxKind = kind;
      block.fxValues = fxSpec(kind).defaults();
      block.mixNormalized = fxSpec(kind).defaultMix;
    }
    for (const auto control : block_controls::of(block)) {
      Gene gene{blocks, control, block_controls::spec(block, control)};
      if (control.kind == Kind::Fx) {
        gene.param = fxSpec(kind).params[static_cast<size_t>(control.index)].id;
        gene.unit = fxSpec(kind).params[static_cast<size_t>(control.index)].unit;
      }
      gene.isAmp = type == ChainBlockType::NAM;
      gene.a = gene.b = block_controls::get(block, control);
      genes.push_back(gene);
    }
    return blocks++;
  }
  size_t find(int block, BlockControl control) const {
    for (size_t i = 0; i < genes.size(); ++i)
      if (genes[i].block == block && genes[i].control == control)
        return i;
    ADD_FAILURE() << "no such gene";
    return 0;
  }
  Gene& at(int block, BlockControl control) { return genes[find(block, control)]; }
  std::vector<float> parent(bool b = false) const {
    std::vector<float> out;
    for (const auto& gene : genes)
      out.push_back(b ? gene.b : gene.a);
    return out;
  }
  static Rig typical() {
    Rig rig;
    rig.add(ChainBlockType::FX, FxKind::Overdrive);  // 0
    rig.add(ChainBlockType::NAM);                    // 1
    rig.add(ChainBlockType::IR);                     // 2
    rig.add(ChainBlockType::FX, FxKind::Delay);      // 3
    rig.add(ChainBlockType::FX, FxKind::Reverb);     // 4
    return rig;
  }
  float moved(size_t i, float to) const {
    return RigGenetics::travelOf(genes[i].spec, to) -
           RigGenetics::travelOf(genes[i].spec, genes[i].a);
  }
};

}  // namespace

TEST(RigGeneticsTest, TheSameSeedBreedsTheSame) {
  const Rig rig = Rig::typical();
  const RigGenetics genetics(rig.genes);
  std::set<std::vector<float>> children;
  for (const juce::uint32 seed : {0u, 1u, 2u, 0xffffffffu})
    for (int i = 0; i < 8; ++i) {
      const auto child = genetics.breed(seed, i, 0.5f);
      EXPECT_EQ(child, RigGenetics(rig.genes).breed(seed, i, 0.5f));
      children.insert(child);
    }
  EXPECT_EQ(children.size(), 32u) << "and every other child is another";
  EXPECT_EQ(genetics.breed(7, 0, 0.0f), rig.parent()) << "no amount, no change";
}

TEST(RigGeneticsTest, TheAmountBoundsEveryMove) {
  Rig rig = Rig::typical();
  rig.at(3, {Kind::Fx, 1}).a = rig.at(3, {Kind::Fx, 1}).b = 95.0f;  // feedback at its end
  for (const float amount : {0.1f, 0.5f, 1.0f, 5.0f})
    for (juce::uint32 seed = 0; seed < 100; ++seed) {
      const auto child = RigGenetics(rig.genes).breed(seed, 0, amount);
      for (size_t i = 0; i < child.size(); ++i) {
        const auto& gene = rig.genes[i];
        EXPECT_GE(child[i], gene.spec.min);
        EXPECT_LE(child[i], gene.spec.max);
        EXPECT_LE(std::abs(rig.moved(i, child[i])),
                  std::min(amount, 1.0f) * RigGenetics::reachOf(gene) + 1.0e-4f)
            << gene.param << " " << static_cast<int>(gene.control.kind);
        if (gene.spec.isSwitch)
          EXPECT_EQ(child[i], gene.a);
      }
    }
}

// Little for a level, a lot for a drive, a tone and a time.
TEST(RigGeneticsTest, EachKindOfSettingHasItsOwnReach) {
  const Rig rig = Rig::typical();
  const auto spreadOf = [&](int block, BlockControl control) {
    const size_t i = rig.find(block, control);
    float low = 0.0f, high = 0.0f;
    for (juce::uint32 seed = 0; seed < 300; ++seed) {
      const float by = rig.moved(i, RigGenetics(rig.genes).breed(seed, 0, 1.0f)[i]);
      low = std::min(low, by);
      high = std::max(high, by);
    }
    EXPECT_LT(low, 0.0f);
    EXPECT_GT(high, 0.0f) << "both ways";
    return high - low;
  };
  const float level = spreadOf(1, {Kind::OutputGain});
  EXPECT_LE(level * 48.0f, 6.0f) << "dB";
  EXPECT_GT(spreadOf(0, {Kind::Fx, 0}), 3.0f * level) << "drive";
  EXPECT_GT(spreadOf(0, {Kind::Fx, 1}), 3.0f * level) << "tone";
  EXPECT_GT(spreadOf(3, {Kind::Fx, 0}), 3.0f * level) << "time";
  EXPECT_GT(spreadOf(1, {Kind::InputGain}), 1.5f * level) << "an amp's input is drive";
}

TEST(RigGeneticsTest, WhatIsNotHeardStays) {
  Rig rig = Rig::typical();
  rig.at(4, {Kind::Enabled}).a = 0.0f;   // the reverb is off
  rig.at(1, {Kind::EqEnabled}).a = 0.0f;  // the amp's EQ too
  rig.at(2, {Kind::EqGain, 3}).a = 4.0f;  // the cab uses one band
  for (auto& gene : rig.genes)
    gene.b = gene.a;
  bool cabBandMoved = false;
  for (juce::uint32 seed = 0; seed < 50; ++seed) {
    const auto child = RigGenetics(rig.genes).breed(seed, 0, 1.0f);
    for (size_t i = 0; i < child.size(); ++i) {
      const auto& gene = rig.genes[i];
      const bool isEq = RigGenetics::groupOf(gene.control) == RigGenetics::Group::Eq;
      if (gene.block == 4 || (gene.block == 1 && isEq) ||
          (gene.block == 2 && isEq && gene.control.index != 3) ||
          (gene.control.kind == Kind::Mix && gene.a == 1.0f))
        EXPECT_EQ(child[i], gene.a);
    }
    const size_t band = rig.find(2, {Kind::EqGain, 3});
    cabBandMoved = cabBandMoved || child[band] != rig.genes[band].a;
  }
  EXPECT_TRUE(cabBandMoved);
}

TEST(RigGeneticsTest, LocksHoldAndMoveNothingElseElsewhere) {
  const Rig free = Rig::typical();
  Rig locked = free;
  for (auto& gene : locked.genes)
    gene.locked = gene.block == 1 || RigGenetics::groupOf(gene.control) == RigGenetics::Group::Gains;
  for (juce::uint32 seed = 0; seed < 50; ++seed) {
    const auto all = RigGenetics(free.genes).breed(seed, 0, 0.7f);
    const auto some = RigGenetics(locked.genes).breed(seed, 0, 0.7f);
    for (size_t i = 0; i < all.size(); ++i) {
      if (locked.genes[i].locked) {
        EXPECT_EQ(some[i], locked.genes[i].a);
      } else {
        // The guard may leave it more room, but it goes the same way.
        EXPECT_GE(free.moved(i, all[i]) * free.moved(i, some[i]), 0.0f);
      }
    }
  }
}

TEST(RigGeneticsTest, ACrossTakesAfterBothParents) {
  Rig rig = Rig::typical();
  for (auto& gene : rig.genes)
    if (!gene.spec.isSwitch)
      gene.b = gene.spec.between(gene.spec.min, gene.spec.max,
                                 std::abs(RigGenetics::travelOf(gene.spec, gene.a) - 0.1f));
  rig.at(2, {Kind::OutputGain}).locked = true;
  for (juce::uint32 seed = 0; seed < 100; ++seed) {
    const auto child = RigGenetics(rig.genes).breed(seed, 0, 0.0f);
    std::map<int, std::set<bool>> origins;  // per block, its EQ apart
    int fromA = 0, fromB = 0;
    for (size_t i = 0; i < child.size(); ++i) {
      const auto& gene = rig.genes[i];
      ASSERT_TRUE(child[i] == gene.a || child[i] == gene.b);
      if (gene.locked)
        EXPECT_EQ(child[i], gene.a);
      if (gene.locked || gene.a == gene.b)
        continue;
      const bool isB = child[i] == gene.b;
      origins[gene.block * 2 +
              (RigGenetics::groupOf(gene.control) == RigGenetics::Group::Eq ? 1 : 0)]
          .insert(isB);
      ++(isB ? fromB : fromA);
    }
    for (const auto& [unit, origin] : origins)
      EXPECT_EQ(origin.size(), 1u) << "a block's settings stay together";
    EXPECT_GT(fromA, 0);
    EXPECT_GT(fromB, 0);
  }
}

TEST(RigGeneticsTest, TheLevelStaysWithinTheGuard) {
  constexpr float limit = RigGenetics::kLevelGuardDb + 0.01f;
  const Rig rig = Rig::typical();
  const RigGenetics genetics(rig.genes);
  for (juce::uint32 seed = 0; seed < 300; ++seed) {
    const auto [up, down] = genetics.levelShift(rig.parent(), genetics.breed(seed, 0, 1.0f));
    EXPECT_LE(up, limit) << seed;
    EXPECT_LE(down, limit) << seed;
  }

  // One parent loud in front, the other loud behind: no child is both.
  Rig pair;
  pair.add(ChainBlockType::FX, FxKind::Boost);
  pair.add(ChainBlockType::FX, FxKind::Boost);
  pair.at(0, {Kind::Fx, 0}).a = 24.0f;
  pair.at(0, {Kind::Fx, 0}).b = 0.0f;
  pair.at(1, {Kind::Fx, 0}).a = 0.0f;
  pair.at(1, {Kind::Fx, 0}).b = 24.0f;
  for (juce::uint32 seed = 0; seed < 50; ++seed) {
    const auto child = RigGenetics(pair.genes).breed(seed, 0, 0.0f);
    const float total = child[pair.find(0, {Kind::Fx, 0})] + child[pair.find(1, {Kind::Fx, 0})];
    EXPECT_LE(total, 28.0f);
    EXPECT_GE(total, 20.0f);
  }
}

namespace {

using Request = TONE3000Processor::VariationRequest;

struct VariationTest : LiveControlTest {
  juce::String settings() const { return settingsOf(proc); }
  static juce::String settingsOf(const TONE3000Processor& p) {
    const juce::var state = stateOf(p);
    juce::String all;
    for (const auto& item : *state["chain"].getArray())
      all << item["blockId"].toString() << juce::JSON::toString(item["params"], true)
          << juce::JSON::toString(item["fx"]["values"], true) << "\n";
    return all;
  }
  juce::var table() const { return stateOf(proc)["variations"]; }
  juce::var lineage(int scene) const { return stateOf(proc)["scenes"]["lineage"][scene]; }
  static Request request(int seed, float amount = 0.6f) {
    Request r;
    r.seed = seed;
    r.amount = amount;
    return r;
  }
  juce::String hear(int index) {
    EXPECT_TRUE(proc.auditionVariation(index));
    run(2);
    return settings();
  }
};

}  // namespace

TEST_F(VariationTest, TryingThemChangesNothingForGood) {
  const auto original = settings();
  ASSERT_TRUE(proc.generateVariations(request(5)));
  EXPECT_EQ(settings(), original);
  ASSERT_EQ(table()["items"].size(), 4);
  EXPECT_EQ(static_cast<int>(table()["auditioning"]), -1);
  std::set<juce::String> heard{original};
  std::vector<juce::String> each;
  for (int i = 0; i < 4; ++i) {
    each.push_back(hear(i));
    heard.insert(each.back());
    EXPECT_EQ(static_cast<int>(table()["auditioning"]), i);
  }
  EXPECT_EQ(heard.size(), 5u);
  EXPECT_EQ(hear(1), each[1]) << "they stay as they are on the table";

  // An edit while one plays is that one's.
  proc.setBlockFxParam(drive, "drive", 7.77);
  const auto edited = settings();
  EXPECT_EQ(hear(-1), original);
  EXPECT_EQ(hear(1), edited);

  proc.discardVariations();
  EXPECT_EQ(settings(), original);
  EXPECT_FALSE(stateOf(proc).hasProperty("variations"));
  EXPECT_FALSE(proc.auditionVariation(0));

  ASSERT_TRUE(proc.generateVariations(request(5)));
  EXPECT_EQ(hear(2), each[2]) << "the same seed on the same rig";
}

TEST_F(VariationTest, KeepingOneIsOneUndoStepWithItsLineage) {
  const auto original = settings();
  proc.setBlockFxParam(drive, "drive", 3.0);
  const auto before = settings();
  ASSERT_TRUE(proc.generateVariations(request(11, 0.5f)));
  hear(0);
  const auto second = hear(1);
  EXPECT_TRUE(lineage(0).isVoid());
  ASSERT_TRUE(proc.keepVariation(1, 0));
  EXPECT_EQ(settings(), second);
  EXPECT_EQ(static_cast<int>(lineage(0)["seed"]), 11);
  EXPECT_EQ(static_cast<int>(lineage(0)["index"]), 1);
  EXPECT_NEAR(static_cast<double>(lineage(0)["amount"]), 0.5, 1.0e-6);
  EXPECT_EQ(lineage(0)["parentA"].toString(), juce::String("scene:0"));
  EXPECT_TRUE(lineage(0)["parentB"].toString().isEmpty());

  letAudioGoIdle();
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(settings(), before);
  EXPECT_TRUE(lineage(0).isVoid());
  letAudioGoIdle();
  ASSERT_TRUE(proc.redoChain());
  EXPECT_EQ(settings(), second);
  EXPECT_EQ(static_cast<int>(lineage(0)["seed"]), 11);

  juce::MemoryBlock saved;
  proc.getStateInformation(saved);
  ChainTestProcessor reopened;
  reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
  EXPECT_EQ(settingsOf(reopened), second);
  EXPECT_EQ(juce::JSON::toString(stateOf(reopened)["scenes"]["lineage"]),
            juce::JSON::toString(stateOf(proc)["scenes"]["lineage"]));

  ASSERT_TRUE(proc.undoChain());
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(settings(), original) << "trying them left no steps";
}

TEST_F(VariationTest, OneCanBeKeptInAnotherSnapshot) {
  const auto original = settings();
  ASSERT_TRUE(proc.generateVariations(request(3)));
  const auto third = hear(2);
  ASSERT_TRUE(proc.keepVariation(2, 3));
  EXPECT_EQ(settings(), third) << "still listening";
  EXPECT_EQ(hear(-1), original) << "and the first snapshot is as it was";
  ASSERT_TRUE(proc.selectScene(3));
  EXPECT_EQ(settings(), third);
  EXPECT_EQ(static_cast<int>(lineage(3)["index"]), 2);

  // Two parents: the snapshots just made.
  auto cross = request(8, 0.0f);
  cross.parentA = 0;
  cross.parentB = 3;
  ASSERT_TRUE(proc.generateVariations(cross));
  EXPECT_EQ(table()["items"][0]["parentA"].toString(), juce::String("scene:0"));
  EXPECT_EQ(table()["items"][0]["parentB"].toString(), juce::String("scene:3"));
  EXPECT_NE(hear(0), original);
  EXPECT_NE(settings(), third);

  // A child of a child.
  auto next = request(9);
  next.parentA = TONE3000Processor::kParentVariation + 1;
  ASSERT_TRUE(proc.generateVariations(next));
  EXPECT_EQ(table()["items"][0]["parentA"].toString(), juce::String("variation:8.1@0.00"));
  EXPECT_EQ(settings(), third) << "a new table starts from the rig as it is";
}

TEST_F(VariationTest, SavingMeanwhileSavesTheRig) {
  ASSERT_TRUE(proc.setMacroAssignment(0, drive, "fx.drive", 0.0, 10.0));
  turn("macro1", 0.3f);
  const auto original = settings();
  ASSERT_TRUE(proc.generateVariations(request(4)));
  hear(1);
  turn("macro1", 0.9f);
  juce::MemoryBlock saved;
  proc.getStateInformation(saved);
  ChainTestProcessor reopened;
  reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
  EXPECT_EQ(settingsOf(reopened), original);
  EXPECT_NEAR(reopened.parameters.getParameter("macro1")->getValue(), 0.3f, 1.0e-4f);
  EXPECT_EQ(hear(-1), original);
  EXPECT_NEAR(knob("macro1"), 0.3f, 1.0e-4f) << "the knob goes back with what it turned";
}

// Whatever else changes the rig ends the audition first.
TEST_F(VariationTest, TheRestOfTheRigLeavesAnAudition) {
  const auto original = settings();
  const auto audition = [&] {
    ASSERT_TRUE(proc.generateVariations(request(6)));
    ASSERT_NE(hear(0), original);
  };
  audition();
  ASSERT_TRUE(proc.selectScene(0));
  EXPECT_EQ(settings(), original) << "the active snapshot, as it is";
  audition();
  ASSERT_TRUE(proc.selectScene(1));
  EXPECT_EQ(settings(), original) << "a new one starts as a copy of the rig";
  ASSERT_TRUE(proc.selectScene(0));
  audition();
  ASSERT_TRUE(proc.startMorph(0, 1));
  EXPECT_EQ(settings(), original);
  EXPECT_FALSE(proc.generateVariations(request(7))) << "not during a morph";
  EXPECT_FALSE(proc.auditionVariation(0));
  EXPECT_FALSE(proc.keepVariation(0, 0));
  ASSERT_TRUE(proc.selectScene(0));

  audition();
  proc.setBlockFxParam(drive, "drive", 9.0);  // recorded over the rig as it is
  letAudioGoIdle();
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(settings(), original);
  EXPECT_EQ(static_cast<int>(table()["auditioning"]), -1);

  hear(2);
  letAudioGoIdle();
  ASSERT_TRUE(proc.removeChainBlock(delay));
  hear(3);
  hear(-1);
  letAudioGoIdle();
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(settings(), original);
  letAudioGoIdle();
  ASSERT_TRUE(proc.resetToDefault());
  EXPECT_FALSE(stateOf(proc).hasProperty("variations")) << "nothing of them is left";
}

TEST_F(VariationTest, HonoursLocksAndRefusesNonsense) {
  auto locked = request(2, 1.0f);
  locked.lockedBlocks = {delay};
  locked.lockGains = true;
  ASSERT_TRUE(proc.generateVariations(locked));
  const auto delayBefore = juce::JSON::toString(block(delay));
  const double out = param(drive, "outputGain"), driven = fx(drive, "drive");
  bool moved = false;
  for (int i = 0; i < 4; ++i) {
    hear(i);
    EXPECT_EQ(juce::JSON::toString(block(delay)["params"]),
              juce::JSON::toString(juce::JSON::parse(delayBefore)["params"]));
    EXPECT_EQ(param(drive, "outputGain"), out);
    moved = moved || fx(drive, "drive") != driven;
  }
  EXPECT_TRUE(moved);
  proc.discardVariations();

  auto bad = request(1);
  bad.count = 0;
  EXPECT_FALSE(proc.generateVariations(bad));
  bad.count = 9;
  EXPECT_FALSE(proc.generateVariations(bad));
  bad = request(1, std::numeric_limits<float>::quiet_NaN());
  EXPECT_FALSE(proc.generateVariations(bad));
  bad = request(1);
  bad.parentA = 2;  // a snapshot never stored
  EXPECT_FALSE(proc.generateVariations(bad));
  bad.parentA = TONE3000Processor::kParentVariation;
  EXPECT_FALSE(proc.generateVariations(bad));
  EXPECT_FALSE(proc.keepVariation(0, 0));
  ASSERT_TRUE(proc.generateVariations(request(1)));
  EXPECT_FALSE(proc.keepVariation(4, 0));
  EXPECT_FALSE(proc.keepVariation(0, 4));
  ChainTestProcessor empty;
  EXPECT_FALSE(empty.generateVariations(request(1)));
}

namespace {

// Plucked notes, open strings one after the other.
std::vector<float> plucks(double seconds) {
  std::vector<float> x(static_cast<size_t>(seconds * kFs));
  const double notes[] = {82.4, 110.0, 146.8, 196.0, 246.9, 329.6};
  for (size_t i = 0; i < x.size(); ++i) {
    const double t = static_cast<double>(i) / kFs, u = std::fmod(t, 0.25);
    double v = 0.0;
    for (int h = 1; h < 9; ++h)
      v += std::sin(juce::MathConstants<double>::twoPi * notes[static_cast<int>(t / 0.25) % 6] *
                    h * t) /
           h * std::exp(-u * (3 + h));
    x[i] = static_cast<float>(0.12 * v);
  }
  return x;
}

double loudness(const std::vector<float>& x) {
  double sum = 0.0;
  for (size_t i = x.size() / 3; i < x.size(); ++i)
    sum += static_cast<double>(x[i]) * x[i];
  return 10.0 * std::log10(sum / static_cast<double>(x.size() - x.size() / 3) + 1.0e-20);
}

}  // namespace

// The guard's estimates against what is really heard, through an amp.
TEST(VariationSound, ChildrenStayNearTheParentsLevel) {
  ChainTestProcessor proc;
  proc.setPlayConfigDetails(2, 2, kFs, 512);
  proc.prepareToPlay(kFs, 512);
  juce::ValueTree snapshot("ChainSnapshot"), left("ChainBlocks");
  left.appendChild(makeNamBlockTree("amp", 1, 100), nullptr);
  snapshot.appendChild(left, nullptr);
  proc.restoreFromTree(snapshot);
  ASSERT_TRUE(waitForChainLoaded(proc));
  for (const char* kind : {"overdrive", "delay", "reverb"})
    proc.addFxBlock(kind);
  const auto in = plucks(1.5);
  processStereo(proc, in);
  const double parent = loudness(processStereo(proc, in).first);
  double furthest = 0.0, total = 0.0;
  for (int seed = 0; seed < 4; ++seed) {
    Request request;
    request.seed = seed;
    request.amount = 1.0f;
    request.count = 8;
    ASSERT_TRUE(proc.generateVariations(request));
    for (int i = 0; i < 8; ++i) {
      ASSERT_TRUE(proc.auditionVariation(i));
      processStereo(proc, in);
      const double shift = loudness(processStereo(proc, in).first) - parent;
      furthest = std::max(furthest, std::abs(shift));
      total += std::abs(shift);
    }
  }
  std::cout << "  level at full amount: furthest " << furthest << " dB, mean " << total / 32.0
            << " dB\n";
  EXPECT_LT(furthest, 6.0);
}

// Gains, mix, EQ and delay lines all at once. The pedals here are ones whose
// knobs glide; a few others (the reverb's decay, the wah's resonance) step
// once per FxEngine control block however they are moved.
TEST(VariationSound, SwitchingBetweenThemDoesNotClick) {
  for (const int blockSize : {32, 441, 4096}) {
    ChainTestProcessor proc;
    proc.setPlayConfigDetails(2, 2, kFs, blockSize);
    proc.prepareToPlay(kFs, blockSize);
    const auto first = proc.addFxBlock("distortion");
    proc.addFxBlock("chorus");
    proc.setBlockFxParam(first, "drive", 1.0);
    proc.setBlockEqBand(first, 1, eqBandVar("bell", 300.0, 6.0, 1.0));
    Request request;
    request.amount = 1.0f;
    ASSERT_TRUE(proc.generateVariations(request));
    const int blocks = 24000 / blockSize;
    std::vector<float> out;
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    size_t at = 0;
    float worst = 0.0f, rest = 0.0f;
    for (const int index : {-1, 0, 1, 2, 3, -1}) {
      ASSERT_TRUE(proc.auditionVariation(index));
      const size_t start = out.size();
      for (int b = 0; b < blocks; ++b, at += static_cast<size_t>(blockSize)) {
        for (int ch = 0; ch < 2; ++ch)
          for (int i = 0; i < blockSize; ++i)
            buffer.setSample(ch, i,
                             0.1f * static_cast<float>(std::sin(
                                        juce::MathConstants<double>::twoPi * 220.0 *
                                        static_cast<double>(at + static_cast<size_t>(i)) / kFs)));
        proc.processBlock(buffer, midi);
        out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + blockSize);
      }
      if (start > 0) {
        worst = std::max(worst, roughness(out, start - 2, start + (out.size() - start) / 2));
        rest = std::max(rest, roughness(out, start + (out.size() - start) * 3 / 4, out.size()));
      }
    }
    EXPECT_LT(worst, 3.0f * rest) << blockSize;
  }
}
