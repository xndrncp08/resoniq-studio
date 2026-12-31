// The workstation inside the engine: what is recorded, the rig kept with it, and
// playing that recording through that rig again.
#include <gtest/gtest.h>

#include "LiveRig.h"
#include "RigArchive.h"
#include "chain_test_helpers.h"
#include "studio/Workstation.h"
#include "studio/analysis/EqModel.h"

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;

// A correction auditioned in Lab must survive being applied to the actual rig.
// Compare the double precision preview with the float filters after preparation.
TEST(LabEqTest, PreviewMatchesBlockImpulseResponse) {
  for (double rate : {48000.0, 96000.0, 192000.0, 384000.0}) {
    for (bool cuts : {false, true}) {
      auto bands = resoniq::defaultEq();
      if (cuts) {
        bands.front().type = resoniq::EqBand::Type::lowCut;
        bands.back().type = resoniq::EqBand::Type::highCut;
      }
      BlockEq eq;
      for (int i = 0; i < BlockEq::kNumBands; ++i) {
        auto& b = bands[static_cast<size_t>(i)];
        if (!b.isCut()) b.gainDb = i % 2 == 0 ? 6.0f : -4.0f;
        ASSERT_TRUE(eq.setBand(i, {static_cast<BlockEq::BandType>(b.type), b.hz, b.gainDb, b.q}));
      }
      eq.prepare(rate);
      juce::AudioBuffer<float> live(1, 8192);
      live.clear();
      live.setSample(0, 0, 1.0f);
      auto preview = live;
      resoniq::applyEq(bands, preview, rate);
      eq.process(live);
      live.addFrom(0, 0, preview, 0, 0, live.getNumSamples(), -1.0f);
      EXPECT_LT(live.getMagnitude(0, live.getNumSamples()), 1.0e-4f) << rate << " Hz, cuts=" << cuts;
    }
  }
}

struct TempFolder {
  juce::File folder{juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("resoniq-test", {})};
  TempFolder() { folder.createDirectory(); }
  ~TempFolder() { folder.deleteRecursively(); }
};

juce::ValueTree ampAndCab() {
  juce::ValueTree snapshot("ChainSnapshot"), left("ChainBlocks");
  left.appendChild(makeNamBlockTree("amp", 1, 100), nullptr);
  left.appendChild(makeIrBlockTree("cab", 2, 200), nullptr);
  snapshot.appendChild(left, nullptr);
  return snapshot;
}

std::vector<float> readWav(const juce::File& file, int channel) {
  juce::AudioFormatManager formats;
  formats.registerBasicFormats();
  const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
  if (reader == nullptr) return {};
  juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
  reader->read(&audio, 0, audio.getNumSamples(), 0, true, true);
  const auto* x = audio.getReadPointer(std::min(channel, audio.getNumChannels() - 1));
  return {x, x + audio.getNumSamples()};
}

// A guitar of a kind: plucked decaying notes.
std::vector<float> plucks(int length) {
  std::vector<float> x(static_cast<size_t>(length));
  for (int i = 0; i < length; ++i) {
    const int note = i / 12000, t = i % 12000;
    const double hz = 110.0 * std::pow(2.0, (note * 5 % 12) / 12.0);
    x[static_cast<size_t>(i)] = static_cast<float>(0.3 * std::exp(-t / 6000.0) * std::sin(juce::MathConstants<double>::twoPi * hz * t / kRate));
  }
  return x;
}

struct WorkstationTest : ::testing::Test {
  WorkstationTest() {
    proc.setPlayConfigDetails(2, 2, kRate, kBlock);
    proc.openWorkstation();
    proc.prepareToPlay(kRate, kBlock);
    proc.restoreFromTree(ampAndCab());
    loaded = waitForChainLoaded(proc);
    run(std::vector<float>(48000));
  }

  // Plays `in` and returns the left of what is heard.
  std::vector<float> run(const std::vector<float>& in) {
    std::vector<float> out(in.size());
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    for (size_t at = 0; at + kBlock <= in.size(); at += kBlock) {
      for (int ch = 0; ch < 2; ++ch) buffer.copyFrom(ch, 0, in.data() + at, kBlock);
      proc.processBlock(buffer, midi);
      std::copy_n(buffer.getReadPointer(0), kBlock, out.begin() + static_cast<std::ptrdiff_t>(at));
      if (at / kBlock % 16 == 0) proc.workstation()->update();
    }
    return out;
  }

  ChainTestProcessor proc;
  TempFolder temp;
  bool loaded{false};
};

double rms(const std::vector<float>& x, size_t from, size_t to) {
  double sum = 0.0;
  for (size_t i = from; i < to; ++i) sum += static_cast<double>(x[i]) * x[i];
  return std::sqrt(sum / static_cast<double>(to - from));
}

}  // namespace

TEST(RigArchiveTest, ARigSurvivesJsonAndItsFilesAreKeptOnce) {
  TempFolder temp;
  const auto store = temp.folder.getChildFile("files");
  auto rig = ampAndCab();
  rig.setProperty("merged", true, nullptr);
  rig.setProperty("position", 0.1 + 0.2, nullptr);
  rig.setProperty("large", static_cast<juce::int64>(1) << 40, nullptr);
  juce::String error;
  const auto text = juce::JSON::toString(t3k::rig_archive::fromTree(rig, store, error));
  ASSERT_TRUE(error.isEmpty()) << error;
  EXPECT_LT(text.length(), 10000) << "the captures are in the text";
  EXPECT_EQ(store.getNumberOfChildFiles(juce::File::findFiles), 2);
  t3k::rig_archive::fromTree(rig, store, error);
  EXPECT_EQ(store.getNumberOfChildFiles(juce::File::findFiles), 2);

  juce::StringArray missing;
  auto back = t3k::rig_archive::toTree(juce::JSON::parse(text), store, &missing);
  EXPECT_TRUE(missing.isEmpty());
  EXPECT_TRUE(back.isEquivalentTo(rig)) << back.toXmlString() << rig.toXmlString();

  for (const auto& file : store.findChildFiles(juce::File::findFiles, false, "*")) file.deleteFile();
  back = t3k::rig_archive::toTree(juce::JSON::parse(text), store, &missing);
  EXPECT_EQ(missing.size(), 2);
  EXPECT_TRUE(back.getChildWithName("ChainBlocks").getChild(0).isValid());
}

TEST(RigArchiveTest, OnlyFilesOfTheStoreAreRead) {
  TempFolder temp;
  const auto secret = temp.folder.getChildFile("abc-1");
  secret.replaceWithText("private");
  const auto store = temp.folder.getChildFile("files");
  store.createDirectory();
  for (const auto& name : {juce::String("../abc-1"), secret.getFullPathName(), juce::String("..")}) {
    const auto tree = t3k::rig_archive::toTree(
        juce::JSON::parse(R"({"node":"Block","data":{"file":)" + juce::JSON::toString(name) + "}}"), store);
    EXPECT_TRUE(tree.isValid());
    EXPECT_FALSE(tree.hasProperty("data")) << name;
  }
  for (const auto* wrong : {"[]", "3", "{}", R"({"node":"no such <name>"})", R"({"node":{"a":1}})"})
    EXPECT_FALSE(t3k::rig_archive::toTree(juce::JSON::parse(wrong), store).isValid()) << wrong;
}

TEST_F(WorkstationTest, TheMetronomeIsHeardButIsNotInTheRecording) {
  ASSERT_TRUE(loaded);
  auto& studio = *proc.workstation();
  ASSERT_TRUE(studio.create(temp.folder.getChildFile("Song")).wasOk());
  studio.metronome.setOn(true);
  studio.metronome.setCountInBars(0);
  ASSERT_TRUE(studio.record({}).wasOk());
  const auto heard = run(std::vector<float>(96000));
  studio.stop();
  EXPECT_GT(rms(heard, 0, heard.size() - kBlock), 1.0e-3);
  const auto data = studio.session()->data();
  ASSERT_EQ(data->tracks.size(), 1u);
  ASSERT_EQ(data->tracks[0].clips.size(), 1u);
  const auto* take = data->tracks[0].clips[0].take();
  ASSERT_NE(take, nullptr);
  const auto wet = readWav(studio.session()->audioFolder().getChildFile(take->wet.file), 0);
  ASSERT_GT(wet.size(), 48000u);
  EXPECT_LT(rms(wet, 0, wet.size()), 1.0e-4);
}

TEST_F(WorkstationTest, ATakePlayedThroughItsRigAgainIsTheSame) {
  ASSERT_TRUE(loaded);
  auto& studio = *proc.workstation();
  ASSERT_TRUE(studio.create(temp.folder.getChildFile("Song")).wasOk());
  studio.metronome.setCountInBars(0);
  auto* bass = proc.parameters.getParameter("toneBass");
  ASSERT_NE(bass, nullptr);
  bass->setValueNotifyingHost(0.8f);
  run(std::vector<float>(4800));

  juce::String error;
  resoniq::Workstation::Source source;
  source.rigLatencySamples = proc.getLatencySamples();
  source.rig = proc.captureRig(error);
  ASSERT_TRUE(error.isEmpty()) << error;
  ASSERT_TRUE(studio.record(source).wasOk());
  const auto guitar = plucks(48000 * 3);
  run(guitar);
  studio.stop();

  // The rig in use changes: the take keeps its own.
  bass->setValueNotifyingHost(0.1f);
  ASSERT_TRUE(proc.resetToDefault());

  const auto data = studio.session()->data();
  const auto audio = studio.session()->audioFolder();
  ASSERT_EQ(data->tracks.at(0).clips.size(), 1u);
  const auto& clip = data->tracks[0].clips[0];
  const auto* take = clip.take();
  ASSERT_NE(take, nullptr);
  const auto dry = readWav(audio.getChildFile(take->di.file), 0);
  const auto wet = readWav(audio.getChildFile(take->wet.file), 0);
  ASSERT_GT(dry.size(), 96000u);

  auto* log = juce::Logger::getCurrentLogger();
  resoniq::Reamped again;
  {
    LiveRig rig;
    const auto rigOfTake = juce::JSON::parse(juce::JSON::toString(take->rig));
    std::thread([&] { again = resoniq::reampClip(*data, audio, clip.id, {"Again", rigOfTake}, rig); }).join();
  }
  EXPECT_EQ(juce::Logger::getCurrentLogger(), log);
  ASSERT_TRUE(again.result.wasOk()) << again.result.getErrorMessage();
  const auto wetAgain = readWav(audio.getChildFile(again.take.wet.file), 0);

  // Both files begin at the take's first sample.
  const auto a = static_cast<size_t>(take->wet.start), b = static_cast<size_t>(again.take.wet.start);
  const size_t from = 12000, to = 120000;
  ASSERT_GT(wet.size(), a + to);
  ASSERT_GT(wetAgain.size(), b + to);
  std::vector<float> difference(to);
  for (size_t i = from; i < to; ++i) difference[i] = wet[a + i] - wetAgain[b + i];
  const double level = rms(wet, a + from, a + to), left = rms(difference, from, to);
  EXPECT_GT(level, 1.0e-3);
  EXPECT_LT(juce::Decibels::gainToDecibels(left / level), -60.0);
}

TEST_F(WorkstationTest, GoingBackToARigIsAStepToUndo) {
  ASSERT_TRUE(loaded);
  juce::String error;
  auto* bass = proc.parameters.getParameter("toneBass");
  bass->setValueNotifyingHost(0.8f);
  const auto rig = juce::JSON::parse(juce::JSON::toString(proc.captureRig(error)));
  bass->setValueNotifyingHost(0.2f);
  proc.setInputMode(TONE3000Processor::InputMode::Left);
  ASSERT_FALSE(proc.addFxBlock("chorus").empty());
  const auto toneBlocks = [&] {
    int n = 0;
    const auto state = proc.getChainState(-1);
    for (const auto& item : *state["chain"].getArray()) n += item["kind"].toString() != "insert";
    return n;
  };
  EXPECT_EQ(toneBlocks(), 3);
  ASSERT_TRUE(proc.applyRig(rig).wasOk());
  EXPECT_TRUE(waitForChainLoaded(proc));
  EXPECT_EQ(toneBlocks(), 2);
  EXPECT_NEAR(bass->getValue(), 0.8f, 1.0e-3f);
  EXPECT_EQ(proc.getInputMode(), TONE3000Processor::InputMode::Left);
  ASSERT_TRUE(proc.undoChain());
  EXPECT_EQ(toneBlocks(), 3);
  EXPECT_TRUE(proc.applyRig(juce::JSON::parse("{}")).failed());
  EXPECT_EQ(toneBlocks(), 3);
}

TEST(LiveRigTest, ARigWhoseCaptureIsGoneSaysWhich) {
  auto snapshot = ampAndCab();
  snapshot.getChildWithName("ChainBlocks").getChild(0).removeAllChildren(nullptr);
  juce::ValueTree state("TONE3000State");
  state.appendChild(snapshot, nullptr);
  juce::String error;
  TempFolder temp;
  const auto rig = t3k::rig_archive::fromTree(state, temp.folder, error);
  LiveRig engine;
  EXPECT_FALSE(engine.prepare(rig, kRate, kBlock, error));
  EXPECT_TRUE(error.contains("not here any more")) << error;
}

// What Blind plays: the same playing through each snapshot and preset, without
// touching the rig in use.
TEST_F(WorkstationTest, SnapshotsAndPresetsCanBePlayedWithoutLoadingThem) {
  ASSERT_TRUE(loaded);
  proc.setPresetStoreForTesting(temp.folder);
  ASSERT_TRUE(proc.selectScene(1));
  ASSERT_TRUE(proc.setBlockParam("cab", "outputGain", 0.25));  // 12 dB down
  ASSERT_TRUE(proc.selectScene(0));
  auto* level = proc.parameters.getParameter("outputLevel");
  const float before = level->getValue();
  level->setValueNotifyingHost(0.375f);  // 6 dB down
  const auto id = proc.savePreset("Quiet")["id"].toString();
  ASSERT_TRUE(id.isNotEmpty());
  level->setValueNotifyingHost(before);

  juce::Thread::sleep(600);  // for the last edit to settle
  const auto revision = proc.getCurrentChainRevision();
  juce::String error;
  const auto guitar = plucks(48000);
  const auto loudness = [&](const juce::var& rig) {
    LiveRig engine;
    EXPECT_TRUE(error.isEmpty()) << error;
    EXPECT_TRUE(engine.prepare(juce::JSON::parse(juce::JSON::toString(rig)), kRate, kBlock, error)) << error;
    juce::AudioBuffer<float> block(2, kBlock);
    std::vector<float> out;
    for (size_t at = 0; at + kBlock <= guitar.size(); at += kBlock) {
      for (int c = 0; c < 2; ++c) block.copyFrom(c, 0, guitar.data() + at, kBlock);
      engine.process(block);
      out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + kBlock);
    }
    return juce::Decibels::gainToDecibels(rms(out, 12000, out.size()));
  };
  const double now = loudness(proc.captureRig(error));
  EXPECT_NEAR(loudness(proc.captureSceneRig(0, error)), now, 0.1);
  EXPECT_NEAR(loudness(proc.captureSceneRig(1, error)), now - 12.0, 0.2);
  EXPECT_NEAR(loudness(proc.capturePresetRig(id, error)), now - 6.0, 0.2);
  EXPECT_EQ(proc.getCurrentChainRevision(), revision);
  EXPECT_TRUE(proc.capturePresetRig("user:none", error).isVoid());
  EXPECT_TRUE(error.isNotEmpty());
}

TEST_F(WorkstationTest, AGroupOfEditsIsOneStepToUndo) {
  ASSERT_TRUE(loaded);
  const auto cab = [&] {
    const auto state = proc.getChainState(-1);
    for (const auto& item : *state["chain"].getArray())
      if (item["blockId"].toString() == "cab") return item["params"];
    return juce::var();
  };
  const auto band = [](double gain) {
    return juce::JSON::parse(R"({"type":"peak","freqHz":800,"q":1.2,"gainDb":)" + juce::String(gain) + "}");
  };
  ASSERT_TRUE(proc.setBlockEqEnabled("cab", false));
  ASSERT_TRUE(proc.setBlockParam("cab", "mix", 0.9));
  const auto before = proc.getCurrentChainRevision();
  proc.asOneEdit([&] {
    EXPECT_TRUE(proc.setBlockEqBand("cab", 2, band(4.0)));
    EXPECT_TRUE(proc.setBlockEqBand("cab", 3, band(-3.0)));
    EXPECT_TRUE(proc.setBlockEqEnabled("cab", true));
    EXPECT_TRUE(proc.setBlockParam("cab", "outputGain", 0.4));
  });
  EXPECT_GT(proc.getCurrentChainRevision(), before) << "seen at once";
  const auto settled = proc.getCurrentChainRevision();
  juce::Thread::sleep(600);
  EXPECT_EQ(proc.getCurrentChainRevision(), settled) << "and only once";
  EXPECT_NEAR(static_cast<double>(cab()["eq"]["bands"][2]["gainDb"]), 4.0, 1.0e-4);

  ASSERT_TRUE(proc.undoChain());
  EXPECT_FALSE(static_cast<bool>(cab()["eq"]["enabled"]));
  EXPECT_NEAR(static_cast<double>(cab()["eq"]["bands"][3]["gainDb"]), 0.0, 1.0e-4);
  EXPECT_NEAR(static_cast<double>(cab()["outputGain"]), 0.5, 1.0e-4);
  EXPECT_NEAR(static_cast<double>(cab()["mix"]), 0.9, 1.0e-4) << "what came before stays";
  ASSERT_TRUE(proc.redoChain());
  EXPECT_NEAR(static_cast<double>(cab()["eq"]["bands"][2]["gainDb"]), 4.0, 1.0e-4);
  EXPECT_NEAR(static_cast<double>(cab()["outputGain"]), 0.4, 1.0e-4);
}

// The state worked out for another snapshot is the one an engine that goes
// there has, and what is being played stays as it is.
TEST_F(WorkstationTest, TheRigOfASnapshotIsTheOneSelectingItMakes) {
  ASSERT_TRUE(loaded);
  proc.setPresetStoreForTesting(temp.folder);
  const auto pedal = proc.addFxBlock("overdrive");
  ASSERT_FALSE(pedal.empty());
  juce::String error;
  const auto same = [&](const juce::var& rig, int scene) {
    TONE3000Processor engine;
    EXPECT_TRUE(engine.becomeRig(rig).wasOk());
    EXPECT_TRUE(engine.selectScene(scene));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);  // the knobs follow
    const auto store = t3k::rig_archive::defaultStore();
    const auto worked = t3k::rig_archive::toTree(proc.captureSceneRig(scene, error), store), gone = t3k::rig_archive::toTree(engine.captureRig(error), store);
    for (const char* part : {"ChainSnapshot", "PARAMETERS"})
      EXPECT_TRUE(worked.getChildWithName(part).isEquivalentTo(gone.getChildWithName(part)))
          << "snapshot " << scene << "\n" << worked.getChildWithName(part).toXmlString().substring(0, 6000) << "\n" << gone.getChildWithName(part).toXmlString().substring(0, 6000);
  };
  same(proc.captureRig(error), 0);
  same(proc.captureRig(error), 2);  // never visited
  ASSERT_TRUE(proc.renameScene(1, "Verse"));
  ASSERT_TRUE(proc.selectScene(1));
  ASSERT_TRUE(proc.setBlockParam(pedal, "enabled", 0.0));
  ASSERT_TRUE(proc.setBlockParam("cab", "outputGain", 0.25));
  ASSERT_TRUE(proc.selectScene(0));
  const auto rig = proc.captureRig(error);
  const auto before = juce::JSON::toString(rig);
  for (int scene = 0; scene < TONE3000Processor::kNumScenes; ++scene) same(rig, scene);
  EXPECT_EQ(juce::JSON::toString(proc.captureRig(error)), before);
  EXPECT_EQ(static_cast<int>(proc.getChainState(-1)["scenes"]["active"]), 0);
  EXPECT_TRUE(proc.captureSceneRig(TONE3000Processor::kNumScenes, error).isVoid());
  EXPECT_TRUE(error.isNotEmpty());

  // Put to use, it is that snapshot with the others still behind it.
  const auto pedalIsOn = [&] {
    const auto chain = proc.getChainState(-1)["chain"];
    for (const auto& block : *chain.getArray())
      if (block["blockId"].toString() == juce::String(pedal)) return static_cast<bool>(block["params"]["enabled"]);
    return false;
  };
  error = {};
  ASSERT_TRUE(pedalIsOn());
  ASSERT_TRUE(proc.applyRig(proc.captureSceneRig(1, error)).wasOk()) << error;
  EXPECT_EQ(static_cast<int>(proc.getChainState(-1)["scenes"]["active"]), 1);
  EXPECT_FALSE(pedalIsOn());
  ASSERT_TRUE(proc.selectScene(0));
  EXPECT_TRUE(pedalIsOn());

  const auto id = proc.savePreset("Quiet")["id"].toString();
  const auto preset = proc.capturePresetRig(id, error);
  EXPECT_EQ(preset["activePresetId"].toString(), id);
  EXPECT_EQ(preset["activePresetName"].toString(), "Quiet");
}

TEST(LiveRigTest, LoadingCanBeGivenUp) {
  auto snapshot = ampAndCab();
  juce::ValueTree state("TONE3000State");
  state.appendChild(snapshot, nullptr);
  juce::String error;
  TempFolder temp;
  const auto rig = t3k::rig_archive::fromTree(state, t3k::rig_archive::defaultStore(), error);
  LiveRig engine;
  engine.cancel();
  EXPECT_FALSE(engine.prepare(rig, kRate, kBlock, error));
  EXPECT_EQ(error, "Cancelled.");
}
