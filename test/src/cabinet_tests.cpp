// Cabinet microphones: the kernel maths (CabBlend.h) and the IR block that
// uses them (ProcessorCabinet.cpp).
#include "CabBlend.h"
#include "ChainDomain.h"
#include "chain_test_helpers.h"

#include <gtest/gtest.h>

namespace {

using cab_blend::Ir;
using cab_blend::Mic;
using Buffer = juce::AudioBuffer<float>;
using Irs = std::vector<std::optional<Ir>>;

constexpr int kBlock = 512;

std::vector<uint8_t> bytesOf(const juce::File& file) {
  juce::MemoryBlock data;
  EXPECT_TRUE(file.loadFileAsData(data));
  const auto* bytes = static_cast<const uint8_t*>(data.getData());
  return {bytes, bytes + data.getSize()};
}

Ir irOf(const char* name) {
  const auto ir = cab_blend::decode(bytesOf(testFile(name)));
  EXPECT_TRUE(ir.has_value()) << name;
  return *ir;
}

// An IR of a few decaying partials, `lateBy` seconds into the file.
Ir partials(double rate, double lateBy, int channels = 1) {
  Ir ir;
  ir.sampleRate = rate;
  ir.samples.setSize(channels, static_cast<int>(rate * 0.1));
  ir.samples.clear();
  for (int i = 0; i < ir.samples.getNumSamples(); ++i) {
    const double t = i / rate - lateBy;
    if (t < 0.0)
      continue;
    double x = 0.0;
    for (const double f : {180.0, 950.0, 2700.0, 5200.0})
      x += std::sin(2.0 * kPi * f * t) * (1.0 - std::exp(-t * 2500.0)) * std::exp(-t * 160.0);
    for (int ch = 0; ch < channels; ++ch)
      ir.samples.setSample(ch, i, static_cast<float>(0.2 * x));
  }
  ir.unitGain = cab_blend::unitEnergyGain(ir.samples, rate);
  return ir;
}

std::complex<double> response(const Buffer& kernel, double hz, int channel = 0) {
  std::complex<double> sum;
  for (int i = 0; i < kernel.getNumSamples(); ++i)
    sum += static_cast<double>(kernel.getSample(channel, i)) *
           std::polar(1.0, -2.0 * kPi * hz * i / kFs);
  return sum;
}

double ratioDb(std::complex<double> a, std::complex<double> b) {
  return 20.0 * std::log10(std::abs(a) / std::abs(b));
}

float peak(const Buffer& b) { return b.getMagnitude(0, b.getNumSamples()); }

// ---- the block ----

juce::var cabRow(const TONE3000Processor& proc, const juce::String& id = "cab") {
  const juce::var state = proc.getChainState(-1);
  for (const char* lane : {"chainHead", "chain", "chainRight", "chainTail"})
    if (const auto* rows = state[lane].getArray())
      for (const auto& row : *rows)
        if (row["blockId"].toString() == id)
          return row;
  return {};
}

bool waitForCabinet(TONE3000Processor& proc, const juce::String& id = "cab") {
  if (!waitForChainLoaded(proc))
    return false;
  for (int tries = 0; tries < 500; ++tries) {
    const juce::var row = cabRow(proc, id);
    bool busy = static_cast<bool>(row["micsBuilding"]) || static_cast<bool>(row["modelLoading"]);
    for (int i = 0; i < row["mics"].size(); ++i)
      busy = busy || static_cast<bool>(row["mics"][i]["loading"]);
    if (!busy)
      return true;
    juce::Thread::sleep(20);
  }
  return false;
}

struct Config {
  double rate = kFs;
  int blockSize = kBlock;
  bool stereoRig = false;
  bool oversample = false;
};

void prepare(ChainTestProcessor& proc, const Config& c = {}) {
  proc.setPlayConfigDetails(2, 2, c.rate, c.blockSize);
  if (c.oversample) {
    proc.getParameters().getParameter("osEnabled")->setValueNotifyingHost(1.0f);
    proc.getParameters().getParameter("osFactor")->setValueNotifyingHost(1.0f);
  }
  proc.prepareToPlay(c.rate, c.blockSize);
}

void loadCab(ChainTestProcessor& proc, const char* file = "cab-ir-test.wav", bool stereoRig = false) {
  juce::ValueTree snapshot("ChainSnapshot"), lane("ChainBlocks");
  snapshot.setProperty("stereoEnabled", stereoRig, nullptr);
  lane.appendChild(makeIrBlockTree("cab", 1, 100, file, "cab"), nullptr);
  snapshot.appendChild(lane, nullptr);
  proc.restoreFromTree(snapshot);
  ASSERT_TRUE(waitForCabinet(proc));
}

void addMic(ChainTestProcessor& proc, const char* file) {
  const juce::var result = proc.loadCabMicFile("cab", -1, testFile(file));
  ASSERT_FALSE(result.hasProperty("error")) << result["error"].toString();
}

using StereoOut = std::pair<std::vector<float>, std::vector<float>>;

StereoOut play(ChainTestProcessor& proc, int blockSize = kBlock) {
  return processStereo(proc, makeNoise(120 * kBlock, 77, 0.25f), blockSize);
}

float worst(const std::vector<float>& a, const std::vector<float>& b, size_t from = 24000) {
  float most = 0.0f;
  for (size_t i = from; i < std::min(a.size(), b.size()) - 2048; ++i)
    most = std::max(most, std::abs(a[i] - b[i]));
  return most;
}

bool set(TONE3000Processor& proc, int slot, const char* param, const juce::var& value) {
  return proc.setCabMicParam("cab", slot, param, value);
}

}  // namespace

// #############################
// KERNEL MATHS
// #############################

TEST(CabBlendTest, OppositePolarityNulls) {
  const Ir ir = irOf("cab-ir-test.wav");
  for (const float delay : {0.0f, 1.0f, 0.3137f}) {
    Mic a, b;
    a.delayMs = b.delayMs = delay;
    b.invert = true;
    EXPECT_LT(peak(cab_blend::blend({a, b}, {ir, ir}).mono), 1.0e-6f) << delay;
  }
}

// A delay moves the phase and nothing else, to a fraction of a sample.
TEST(CabBlendTest, DelayIsExactBelowASample) {
  for (const Ir& ir : {partials(kFs, 0.002), irOf("cab-ir-test.wav")}) {
    const Buffer still = cab_blend::blend({Mic{}}, {ir}).mono;
    for (const float ms : {0.02f, 0.25f, 0.5104f, 1.0f, 3.337f, 50.0f}) {
      Mic mic;
      mic.delayMs = ms;
      const Buffer moved = cab_blend::blend({mic}, {ir}).mono;
      for (const double hz : {90.0, 440.0, 1300.0, 3100.0, 5200.0}) {
        const auto expected = std::polar(1.0, -2.0 * kPi * hz * ms * 0.001);
        EXPECT_LT(std::abs(response(moved, hz) / response(still, hz) - expected), 2.0e-3)
            << ms << " ms at " << hz << " Hz";
      }
    }
  }
}

// One IR against itself 0.5 ms later is a comb with its notches at odd
// multiples of 1 kHz.
TEST(CabBlendTest, TwoMicsMakeTheCombTheyShould) {
  const Ir ir = irOf("cab-ir-test.wav");
  Mic late;
  late.delayMs = 0.5f;
  const Buffer one = cab_blend::blend({Mic{}}, {ir}).mono;
  const Buffer both = cab_blend::blend({Mic{}, late}, {ir, ir}).mono;
  for (double hz = 100.0; hz < 9000.0; hz += 130.0) {
    const double expected = std::abs(1.0 + std::polar(1.0, -2.0 * kPi * hz * 0.0005));
    if (expected > 0.05)
      EXPECT_NEAR(ratioDb(response(both, hz), response(one, hz)), 20.0 * std::log10(expected), 0.05)
          << hz;
  }
  for (const double notch : {1000.0, 3000.0, 5000.0})
    EXPECT_LT(ratioDb(response(both, notch), response(one, notch)), -55.0) << notch;
}

TEST(CabBlendTest, CutsAreSecondOrderButterworth) {
  const Ir ir = irOf("cab-ir-test.wav");
  const Buffer open = cab_blend::blend({Mic{}}, {ir}).mono;
  Mic low, high;
  low.lowCutHz = 200.0f;
  high.highCutHz = 4000.0f;
  const Buffer lowCut = cab_blend::blend({low}, {ir}).mono;
  const Buffer highCut = cab_blend::blend({high}, {ir}).mono;
  EXPECT_NEAR(ratioDb(response(lowCut, 200.0), response(open, 200.0)), -3.01, 0.05);
  EXPECT_NEAR(ratioDb(response(lowCut, 50.0), response(open, 50.0)), -24.1, 0.3);
  EXPECT_NEAR(ratioDb(response(lowCut, 2000.0), response(open, 2000.0)), 0.0, 0.05);
  EXPECT_NEAR(ratioDb(response(highCut, 4000.0), response(open, 4000.0)), -3.01, 0.05);
  EXPECT_NEAR(ratioDb(response(highCut, 400.0), response(open, 400.0)), 0.0, 0.05);
  EXPECT_LT(ratioDb(response(highCut, 8000.0), response(open, 8000.0)), -12.0);
}

TEST(CabBlendTest, PansLevelsAndSwitches) {
  const Ir ir = irOf("cab-ir-test.wav"), other = irOf("cab-ir-test-2.wav");
  // Centred, or one-sided files: a mono kernel, at the file's unit energy.
  const auto centre = cab_blend::blend({Mic{}}, {ir});
  EXPECT_EQ(centre.stereo.getNumSamples(), 0);
  EXPECT_NEAR(cab_blend::unitEnergyGain(centre.mono, kFs), 1.0f, 1.0e-3f);

  Mic left;
  left.pan = 0.0f;
  const auto panned = cab_blend::blend({left, Mic{}}, {ir, other});
  ASSERT_EQ(panned.stereo.getNumChannels(), 2);
  const auto otherAlone = cab_blend::blend({Mic{}}, {other});
  for (const double hz : {200.0, 1000.0, 3000.0}) {
    // Right: only the centred microphone, as loud as alone.
    EXPECT_NEAR(std::abs(response(panned.stereo, hz, 1)), std::abs(response(otherAlone.mono, hz)),
                1.0e-4);
    // Left: the other one with the 3 dB its missing side leaves behind.
    const auto hard = cab_blend::blend({left}, {ir});
    EXPECT_NEAR(ratioDb(response(hard.stereo, hz, 0), response(centre.mono, hz)), 3.01, 0.01);
    EXPECT_EQ(hard.stereo.getMagnitude(1, 0, hard.stereo.getNumSamples()), 0.0f);
    EXPECT_NEAR(std::abs(response(hard.mono, hz) - response(centre.mono, hz)), 0.0, 1.0e-6);
  }

  Mic off, quiet, solo;
  off.on = false;
  quiet.levelDb = -20.0f;
  solo.solo = true;
  EXPECT_EQ(peak(cab_blend::blend({off}, {ir}).mono), 0.0f);
  EXPECT_NEAR(peak(cab_blend::blend({quiet}, {ir}).mono), 0.1f * peak(centre.mono), 1.0e-6f);
  EXPECT_NEAR(std::abs(response(cab_blend::blend({solo, Mic{}}, {ir, other}).mono, 700.0) -
                       response(cab_blend::blend({Mic{}, off}, {ir, other}).mono, 700.0)),
              0.0, 1.0e-6);
  // A microphone whose file is missing is left out.
  EXPECT_NEAR(peak(cab_blend::blend({Mic{}, Mic{}}, {ir, std::nullopt}).mono), peak(centre.mono),
              1.0e-6f);
  EXPECT_EQ(peak(cab_blend::blend({Mic{}}, {std::nullopt}).mono), 0.0f);
}

// The same hit recorded at two rates, one starting later in its file: only
// the start they share goes, and what is left lines up to a fraction of a
// sample.
TEST(CabBlendTest, FilesKeepTheirDistanceAcrossSampleRates) {
  for (const double rate : {44100.0, 48000.0, 96000.0}) {
    SCOPED_TRACE(rate);
    const auto lined = cab_blend::align({partials(kFs, 0.0102), partials(rate, 0.0127), std::nullopt});
    ASSERT_EQ(lined.size(), 3u);
    EXPECT_EQ(lined[2].getNumSamples(), 0);
    EXPECT_LT(lined[0].getNumSamples(), 4400);  // the shared 10 ms are gone
    for (const double hz : {180.0, 950.0}) {
      const auto turn = response(lined[1], hz) / response(lined[0], hz);
      const double wanted = std::remainder(-2.0 * kPi * hz * 0.0025, 2.0 * kPi);
      // Within half a sample; the resampler itself reads a little early or late.
      EXPECT_LT(std::abs(std::remainder(std::arg(turn) - wanted, 2.0 * kPi)) / (2.0 * kPi * hz),
                0.55 / kFs)
          << hz;
    }
  }
}

TEST(CabBlendTest, RubbishIsRefused) {
  EXPECT_FALSE(cab_blend::decode({}).has_value());
  EXPECT_FALSE(cab_blend::decode({1, 2, 3, 4, 5}).has_value());
  Mic mic;
  EXPECT_FALSE(mic.set("level", std::nan("")));
  EXPECT_FALSE(mic.set("wobble", 1.0));
  EXPECT_TRUE(mic.set("level", 99.0));
  EXPECT_EQ(mic.levelDb, 12.0f);
  EXPECT_TRUE(mic.set("lowCut", 3.0));
  EXPECT_EQ(mic.lowCutHz, 20.0f);
  EXPECT_TRUE(mic.set("lowCut", 0.0));
  EXPECT_TRUE(mic.set("level", 0.0));
  EXPECT_TRUE(mic == Mic{});
}

// #############################
// THE BLOCK
// #############################

// Two microphones on one block are two blocks side by side, at every rate,
// buffer size and in either kind of rig.
TEST(CabinetTest, BlendsWhatSeparateBlocksWouldAddUpTo) {
  for (const Config& c : {Config{}, Config{44100.0}, Config{96000.0}, Config{48000.0, 77},
                          Config{48000.0, 1024}, Config{48000.0, kBlock, true},
                          Config{48000.0, kBlock, false, true}}) {
    SCOPED_TRACE(juce::String(c.rate) + " Hz, " + juce::String(c.blockSize) + " samples" +
                 (c.stereoRig ? ", stereo rig" : "") + (c.oversample ? ", 8x" : ""));
    StereoOut alone[2], both;
    for (int i = 0; i < 2; ++i) {
      ChainTestProcessor proc;
      prepare(proc, c);
      loadCab(proc, i == 0 ? "cab-ir-test.wav" : "cab-ir-test-2.wav", c.stereoRig);
      alone[i] = play(proc, c.blockSize);
    }
    ChainTestProcessor proc;
    prepare(proc, c);
    loadCab(proc, "cab-ir-test.wav", c.stereoRig);
    addMic(proc, "cab-ir-test-2.wav");
    ASSERT_TRUE(waitForCabinet(proc));
    both = play(proc, c.blockSize);

    float loudest = 0.0f;
    for (size_t i = 24000; i < both.first.size() - 2048; ++i) {
      ASSERT_NEAR(both.first[i], alone[0].first[i] + alone[1].first[i], 1.0e-4f) << i;
      loudest = std::max(loudest, std::abs(both.first[i]));
    }
    EXPECT_GT(loudest, 0.01f);
  }
}

// One microphone left at its defaults is the block of old, bit for bit, also
// after a detour; and the blended route agrees with it.
TEST(CabinetTest, OneUntouchedMicChangesNothing) {
  ChainTestProcessor plain, proc;
  prepare(plain);
  prepare(proc);
  loadCab(plain);
  loadCab(proc);
  const auto before = play(plain);
  EXPECT_FALSE(static_cast<bool>(cabRow(proc)["micsBuilding"]));

  addMic(proc, "cab-ir-test-2.wav");
  ASSERT_TRUE(set(proc, 1, "on", false));
  ASSERT_TRUE(waitForCabinet(proc));
  EXPECT_LT(worst(play(proc).first, before.first), 2.0e-6f);

  ASSERT_TRUE(proc.removeCabMic("cab", 1));
  ASSERT_TRUE(waitForCabinet(proc));
  play(proc);  // the tail of what played before the swap
  plain.reset();
  const auto again = play(proc), expected = play(plain);
  for (size_t i = 24000; i < again.first.size(); ++i)
    ASSERT_EQ(again.first[i], expected.first[i]) << i;
}

TEST(CabinetTest, PannedMicsAreStereoOnlyWhereThereIsStereo) {
  for (const bool stereoRig : {false, true}) {
    ChainTestProcessor proc;
    prepare(proc);
    loadCab(proc, "cab-ir-test.wav", stereoRig);
    addMic(proc, "cab-ir-test-2.wav");
    ASSERT_TRUE(set(proc, 0, "pan", 0.0));
    ASSERT_TRUE(set(proc, 1, "pan", 1.0));
    ASSERT_TRUE(waitForCabinet(proc));
    const auto out = play(proc);
    if (stereoRig) {
      EXPECT_EQ(cabRow(proc)["irImage"].toString(), juce::String("mono-stereo-chains"));
    } else {
      EXPECT_EQ(cabRow(proc)["irImage"].toString(), juce::String("stereo"));
      EXPECT_GT(settledMaxChannelDiff(out.first, out.second, 24000), 0.01f);
    }
  }
}

TEST(CabinetTest, RowsAndControls) {
  ChainTestProcessor proc;
  loadCab(proc);
  juce::var mics = cabRow(proc)["mics"];
  ASSERT_EQ(mics.size(), 1);
  EXPECT_EQ(mics[0]["tone"]["title"].toString(), juce::String("Test IR"));
  EXPECT_TRUE(static_cast<bool>(mics[0]["loaded"]));

  // The first slot can't go, and slots fill up in order to four.
  EXPECT_FALSE(proc.removeCabMic("cab", 0));
  EXPECT_TRUE(proc.loadCabMicFile("cab", 2, testFile("cab-ir-test.wav")).hasProperty("error"));
  EXPECT_TRUE(proc.loadCabMicFile("cab", -1, testFile("a2-amp-test.nam")).hasProperty("error"));
  EXPECT_TRUE(proc.loadCabMic("nobody", -1, "{}").hasProperty("error"));
  for (int slot = 1; slot < 4; ++slot)
    EXPECT_EQ(static_cast<int>(
                  proc.loadCabMicFile("cab", -1, testFile("cab-ir-test-2.wav"))["slot"]),
              slot);
  EXPECT_TRUE(proc.loadCabMicFile("cab", -1, testFile("cab-ir-test.wav")).hasProperty("error"));

  EXPECT_TRUE(set(proc, 2, "name", " Ribbon "));
  EXPECT_TRUE(set(proc, 2, "position", "edge, 4 in"));
  EXPECT_TRUE(set(proc, 2, "level", -6.5));
  EXPECT_TRUE(set(proc, 2, "delay", 900.0));
  EXPECT_TRUE(set(proc, 2, "invert", true));
  EXPECT_FALSE(set(proc, 2, "wobble", 1.0));
  EXPECT_FALSE(set(proc, 7, "level", 1.0));
  // Another file on the same stand keeps the settings.
  EXPECT_FALSE(proc.loadCabMicFile("cab", 2, testFile("cab-ir-test.wav")).hasProperty("error"));
  ASSERT_TRUE(waitForCabinet(proc));
  mics = cabRow(proc)["mics"];
  ASSERT_EQ(mics.size(), 4);
  EXPECT_EQ(mics[2]["name"].toString(), juce::String("Ribbon"));
  EXPECT_EQ(mics[2]["position"].toString(), juce::String("edge, 4 in"));
  EXPECT_EQ(mics[2]["tone"]["title"].toString(), juce::String("cab-ir-test"));
  EXPECT_DOUBLE_EQ(static_cast<double>(mics[2]["level"]), -6.5);
  EXPECT_DOUBLE_EQ(static_cast<double>(mics[2]["delay"]), 50.0);
  EXPECT_TRUE(static_cast<bool>(mics[2]["invert"]));
  EXPECT_TRUE(static_cast<bool>(mics[2]["loaded"]));

  const auto irs = proc.getCabMicIrs("cab");
  ASSERT_EQ(irs.size(), 4u);
  for (const auto& ir : irs)
    EXPECT_GT(ir.getNumSamples(), 1000);
  EXPECT_TRUE(proc.getCabMicIrs("nobody").empty());

  // Without the first, the second is the block's own tone.
  ASSERT_TRUE(proc.removeCabMic("cab", 0));
  ASSERT_TRUE(waitForCabinet(proc));
  const juce::var row = cabRow(proc);
  EXPECT_EQ(row["mics"].size(), 3);
  EXPECT_EQ(row["tone"]["title"].toString(), juce::String("cab-ir-test-2"));
  EXPECT_EQ(row["mics"][1]["name"].toString(), juce::String("Ribbon"));
}

// What aligning found goes in at once: one step to undo, or not at all.
TEST(CabinetTest, TimingsAreOneStep) {
  ChainTestProcessor proc;
  loadCab(proc);
  addMic(proc, "cab-ir-test-2.wav");
  const auto mic = [&](int slot) { return cabRow(proc)["mics"][slot]; };
  EXPECT_FALSE(proc.setCabMicTimings("cab", {{0.5, true}}));
  EXPECT_FALSE(proc.setCabMicTimings("cab", {{0.5, true}, {std::nan(""), false}}));
  EXPECT_DOUBLE_EQ(static_cast<double>(mic(0)["delay"]), 0.0);
  ASSERT_TRUE(proc.setCabMicTimings("cab", {{0.5, false}, {0.0, true}}));
  EXPECT_DOUBLE_EQ(static_cast<double>(mic(0)["delay"]), 0.5);
  EXPECT_TRUE(static_cast<bool>(mic(1)["invert"]));
  ASSERT_TRUE(proc.undoChain());
  EXPECT_DOUBLE_EQ(static_cast<double>(mic(0)["delay"]), 0.0);
  EXPECT_FALSE(static_cast<bool>(mic(1)["invert"]));
}

// Everything that carries a block carries its microphones: undo, projects
// (with the files inside), presets switched while playing, copies, auditions.
TEST(CabinetTest, TravelsWithTheBlock) {
  ChainTestProcessor proc;
  prepare(proc);
  loadCab(proc);
  addMic(proc, "cab-ir-test-2.wav");
  ASSERT_TRUE(set(proc, 1, "level", -4.0));
  ASSERT_TRUE(set(proc, 1, "delay", 0.7));
  ASSERT_TRUE(set(proc, 0, "highCut", 5000.0));
  ASSERT_TRUE(waitForCabinet(proc));
  play(proc);
  const auto sound = play(proc).first;
  const auto soundsRight = [&](ChainTestProcessor& p, const juce::String& id = "cab") {
    if (!waitForCabinet(p, id) || cabRow(p, id)["mics"].size() != 2)
      return false;
    play(p);
    const float off = worst(play(p).first, sound);
    EXPECT_LT(off, 1.0e-6f);
    return off < 1.0e-6f;
  };

  // The switch itself runs on the message thread once its engines are ready.
  // (A preset just saved is the active one before that.)
  const auto switchTo = [&](const juce::String& preset) {
    if (!proc.loadPreset(preset))
      return false;
    for (int tries = 0; tries < 1000; ++tries) {
      juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
      if (cabRow(proc)["mics"].size() == 2)
        return true;
    }
    return false;
  };

  // Undo and redo, one step per edit and per drag.
  ASSERT_TRUE(proc.removeCabMic("cab", 1));
  ASSERT_TRUE(waitForCabinet(proc));
  ASSERT_TRUE(proc.undoChain());
  EXPECT_TRUE(soundsRight(proc));
  set(proc, 1, "level", -1.0);
  set(proc, 1, "level", 2.0);
  ASSERT_TRUE(waitForCabinet(proc));
  ASSERT_TRUE(proc.undoChain());
  EXPECT_TRUE(soundsRight(proc));

  // A project on a machine that never had the files.
  juce::MemoryBlock state;
  proc.getStateInformation(state);
  {
    juce::ValueTree tree = juce::ValueTree::readFromData(static_cast<const char*>(state.getData()) + 4,
                                                         state.getSize() - 4);
    juce::ValueTree mic = tree.getChildWithName("ChainSnapshot")
                              .getChildWithName("ChainBlocks")
                              .getChildWithProperty("id", "cab")
                              .getChildWithName("Mics")
                              .getChild(1);
    ASSERT_TRUE(mic.isValid());
    ASSERT_TRUE(mic.hasProperty("data"));
    mic.setProperty("toneJson",
                    mic.getProperty("toneJson").toString().replace("LocalModels", "Elsewhere"),
                    nullptr);
    ChainTestProcessor other;
    prepare(other);
    other.restoreFromTree(tree.getChildWithName("ChainSnapshot"));
    EXPECT_TRUE(soundsRight(other));
  }

  // A preset, switched to from the bare cabinet with audio running.
  const auto store = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("cabinet-tests-" + juce::Uuid().toString());
  store.createDirectory();
  proc.setPresetStoreForTesting(store);
  const juce::String preset = proc.savePreset("Two mics")["id"].toString();
  ASSERT_TRUE(proc.removeCabMic("cab", 1));
  ASSERT_TRUE(waitForCabinet(proc));
  play(proc);
  ASSERT_TRUE(switchTo(preset));
  EXPECT_TRUE(soundsRight(proc));
  // Switching to the preset already up keeps the engine.
  ASSERT_TRUE(switchTo(preset));
  EXPECT_TRUE(soundsRight(proc));
  store.deleteRecursively();

  // Copies: next to it (so the original is powered off first), and by clipboard.
  ASSERT_TRUE(proc.copyChainBlock("cab"));
  const std::string twin = proc.duplicateChainBlock("cab", "left", 1);
  ASSERT_FALSE(twin.empty());
  ASSERT_TRUE(proc.removeChainBlock("cab"));
  EXPECT_TRUE(soundsRight(proc, juce::String(twin)));
  const std::string pasted = proc.pasteChainBlock("left", 1);
  ASSERT_FALSE(pasted.empty());
  ASSERT_TRUE(proc.removeChainBlock(twin));
  EXPECT_TRUE(soundsRight(proc, juce::String(pasted)));

  // An amp auditioned in its place has no microphones; cancelling brings
  // them back.
  const juce::var amp = juce::JSON::parse(
      makeNamBlockTree("x", 5, 500).getProperty("toneJson").toString().replace(
          "https://test.invalid/amp.nam",
          juce::URL(testFile("a2-amp-test.nam")).toString(false)));
  ASSERT_TRUE(proc.beginAudition(juce::JSON::toString(amp), pasted));
  ASSERT_TRUE(waitForChainLoaded(proc));
  for (int tries = 0; tries < 200 && !cabRow(proc, pasted)["mics"].isVoid(); ++tries)
    juce::Thread::sleep(20);
  EXPECT_TRUE(cabRow(proc, pasted)["mics"].isVoid());
  ASSERT_TRUE(proc.cancelAudition());
  for (int tries = 0; tries < 200 && cabRow(proc, pasted)["mics"].isVoid(); ++tries)
    juce::Thread::sleep(20);
  EXPECT_TRUE(soundsRight(proc, juce::String(pasted)));
}

TEST(CabinetTest, ADragRebuildsWithoutClicks) {
  ChainTestProcessor proc;
  prepare(proc);
  loadCab(proc);
  addMic(proc, "cab-ir-test.wav");
  ASSERT_TRUE(waitForCabinet(proc));
  ClickWatch watch(proc);
  const float step = watch.during([&] {
    for (int i = 0; i < 40; ++i) {
      EXPECT_TRUE(set(proc, 1, "level", -0.5 * i));
      juce::Thread::sleep(12);
    }
    EXPECT_TRUE(set(proc, 1, "on", false));
    EXPECT_TRUE(waitForCabinet(proc));
  });
  EXPECT_LE(step, 1.5f * watch.steady);
  // The last value is what plays.
  EXPECT_DOUBLE_EQ(static_cast<double>(cabRow(proc)["mics"][1]["level"]), -19.5);
}

// The cab / reverb verdict, and with it 18 dB, is the block's own file's:
// a long low cut or a room microphone must not flip it.
TEST(CabinetTest, OtherMicsDoNotTurnACabIntoAReverb) {
  ChainTestProcessor proc;
  prepare(proc);
  juce::ValueTree snapshot("ChainSnapshot"), lane("ChainBlocks");
  lane.appendChild(makeIrBlockTree("cab", 1, 100), nullptr);  // no gear tag: length decides
  snapshot.appendChild(lane, nullptr);
  proc.restoreFromTree(snapshot);
  ASSERT_TRUE(waitForCabinet(proc));
  const auto before = play(proc).first;
  addMic(proc, "reverb-ir-mono-test.wav");
  ASSERT_TRUE(set(proc, 1, "level", -60.0));
  ASSERT_TRUE(waitForCabinet(proc));
  EXPECT_FALSE(static_cast<bool>(cabRow(proc)["irLong"]));
  play(proc);
  EXPECT_LT(worst(play(proc).first, before), 0.02f);
}

TEST(CabinetTest, ASwappedInAmpLeavesTheMicsBehind) {
  ChainTestProcessor proc;
  loadCab(proc);
  addMic(proc, "cab-ir-test-2.wav");
  ASSERT_TRUE(waitForCabinet(proc));
  ASSERT_FALSE(proc.loadLocalTonePath(testFile("a2-amp-test.nam"), "cab").hasProperty("error"));
  for (int tries = 0; tries < 200 && !cabRow(proc)["mics"].isVoid(); ++tries)
    juce::Thread::sleep(20);
  EXPECT_TRUE(cabRow(proc)["mics"].isVoid());
  EXPECT_FALSE(set(proc, 0, "level", 1.0));
  ASSERT_TRUE(proc.undoChain());
  // The stand-in cabinet's own file has a made-up address, so only its
  // microphones are checked here.
  EXPECT_EQ(cabRow(proc)["mics"].size(), 2);
}

// A file that has gone: the cabinet plays on without that microphone and
// offers a retry. One that comes over the network joins when it arrives.
TEST(CabinetTest, MissingAndLateFiles) {
  ChainTestProcessor proc;
  prepare(proc);
  loadCab(proc);
  const auto tone = [](const juce::String& url) {
    return "{\"id\":9,\"title\":\"Room\",\"format\":\"ir\",\"models\":[{\"id\":900,\"name\":\"room\","
           "\"model_url\":\"" + url + "\"}]}";
  };
  ASSERT_FALSE(proc.loadCabMic("cab", -1, tone("file:///nowhere/at-all.wav")).hasProperty("error"));
  ASSERT_TRUE(waitForCabinet(proc));
  juce::var row = cabRow(proc);
  EXPECT_TRUE(static_cast<bool>(row["loaded"]));
  EXPECT_FALSE(static_cast<bool>(row["loadFailed"]));
  EXPECT_TRUE(static_cast<bool>(row["mics"][1]["failed"]));
  EXPECT_GT(peak([&] {
              const auto out = play(proc).first;
              Buffer b(1, static_cast<int>(out.size()));
              b.copyFrom(0, 0, out.data(), b.getNumSamples());
              return b;
            }()),
            0.01f);
  EXPECT_TRUE(proc.retryModelLoad("cab"));
  ASSERT_TRUE(waitForCabinet(proc));
  EXPECT_TRUE(static_cast<bool>(cabRow(proc)["mics"][1]["failed"]));
  EXPECT_TRUE(proc.removeCabMic("cab", 1));
  EXPECT_FALSE(proc.retryModelLoad("cab"));

  // A one-shot local web server that takes its time.
  juce::StreamingSocket server;
  ASSERT_TRUE(server.createListener(0, "127.0.0.1"));
  std::thread serve([&] {
    const std::unique_ptr<juce::StreamingSocket> client(server.waitForNextConnection());
    if (client == nullptr)
      return;
    char request[4096];
    client->read(request, sizeof(request), false);
    juce::Thread::sleep(300);
    const auto body = bytesOf(testFile("cab-ir-test-2.wav"));
    const juce::String head = "HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nContent-Length: " +
                              juce::String(body.size()) + "\r\nConnection: close\r\n\r\n";
    client->write(head.toRawUTF8(), static_cast<int>(head.getNumBytesAsUTF8()));
    client->write(body.data(), static_cast<int>(body.size()));
    juce::Thread::sleep(100);
  });
  ASSERT_FALSE(proc.loadCabMic("cab", -1,
                               tone("http://127.0.0.1:" + juce::String(server.getBoundPort()) +
                                    "/room.wav"))
                   .hasProperty("error"));
  juce::Thread::sleep(150);
  row = cabRow(proc);
  EXPECT_TRUE(static_cast<bool>(row["loaded"]));
  EXPECT_TRUE(static_cast<bool>(row["mics"][1]["loading"]));
  ASSERT_TRUE(waitForCabinet(proc));
  server.close();
  serve.join();
  EXPECT_TRUE(static_cast<bool>(cabRow(proc)["mics"][1]["loaded"]));

  ChainTestProcessor both;
  prepare(both);
  loadCab(both);
  addMic(both, "cab-ir-test-2.wav");
  ASSERT_TRUE(waitForCabinet(both));
  play(proc);
  play(both);
  EXPECT_LT(worst(play(proc).first, play(both).first), 1.0e-6f);
}
