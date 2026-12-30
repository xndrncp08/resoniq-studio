// The workstation inside the engine: what is recorded, the rig kept with it, and
// playing that recording through that rig again.
#include <gtest/gtest.h>

#include "LiveRig.h"
#include "RigArchive.h"
#include "chain_test_helpers.h"
#include "studio/Workstation.h"

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;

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

TEST_F(WorkstationTest, TheRigOfASnapshotLeavesWhatIsPlayedAlone) {
  ASSERT_TRUE(loaded);
  const auto pedal = proc.addFxBlock("overdrive");
  ASSERT_FALSE(pedal.empty());
  ASSERT_TRUE(proc.selectScene(1));
  ASSERT_TRUE(proc.setBlockParam(pedal, "enabled", 0.0));
  ASSERT_TRUE(proc.selectScene(0));
  juce::String error;
  const auto rig = proc.captureRig(error);
  const auto before = juce::JSON::toString(rig);
  const auto began = juce::Time::getMillisecondCounterHiRes();
  const auto other = rigAfter(rig, [](TONE3000Processor& engine) { return engine.selectScene(1); }, error);
  std::cout << "a snapshot's rig took " << juce::Time::getMillisecondCounterHiRes() - began << " ms\n";
  ASSERT_TRUE(other.isObject()) << error;
  EXPECT_EQ(juce::JSON::toString(proc.captureRig(error)), before);
  EXPECT_EQ(static_cast<int>(proc.getChainState(-1)["scenes"]["active"]), 0);

  const auto pedalIsOn = [&](const juce::var& json) {
    const auto tree = t3k::rig_archive::toTree(json, t3k::rig_archive::defaultStore());
    const std::function<juce::ValueTree(const juce::ValueTree&)> find = [&](const juce::ValueTree& node) {
      if (node.hasType("ChainBlock") && node["id"].toString() == juce::String(pedal)) return node;
      for (const auto& child : node)
        if (const auto hit = find(child); hit.isValid()) return hit;
      return juce::ValueTree();
    };
    return static_cast<bool>(find(tree.getChildWithName("ChainSnapshot"))["enabled"]);
  };
  EXPECT_TRUE(pedalIsOn(rig));
  EXPECT_FALSE(pedalIsOn(other));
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
