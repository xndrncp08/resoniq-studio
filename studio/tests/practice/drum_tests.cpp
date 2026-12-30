#include "PracticeTest.h"
#include "studio/practice/DrumSequencer.h"

using namespace practice_test;
using resoniq::DrumPattern;
using resoniq::DrumProject;
using resoniq::DrumSequencer;
using resoniq::DrumVoice;
using resoniq::kDrumVoices;
using resoniq::Segment;
using resoniq::Transport;

namespace {
struct Rig {
  Transport transport;
  DrumSequencer drums;
  explicit Rig(double rate = 48000.0) {
    transport.prepare(rate);
    drums.prepare(rate, 4096);
    drums.setLevel(1.0f);
  }
  Audio run(int total, int block = 512, const std::vector<Event>& events = {}) {
    return host(total, block, events, [this](int n, float* const* out) {
      transport.process(n, [&](const Segment& s) { drums.process(s, out, 2); });
    });
  }
};

DrumPattern quarters(DrumVoice voice, std::initializer_list<int> velocities) {
  DrumPattern p;
  p.stepsPerBar = 4;
  int step = 0;
  for (int v : velocities) p.at(voice, 0, step++).velocity = static_cast<std::uint8_t>(v);
  return p;
}

// Upward zero crossings per second.
double frequency(const std::vector<float>& x, size_t from, size_t to, double rate) {
  double first = -1.0, last = 0.0;
  int cycles = -1;
  for (size_t i = from + 1; i < to; ++i)
    if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
      last = static_cast<double>(i) - x[i] / (x[i] - x[i - 1]);
      if (first < 0.0) first = last;
      ++cycles;
    }
  return cycles * rate / (last - first);
}
}  // namespace

TEST(DrumSequencer, HitsLandOnTheExactSampleWithSwing) {
  Rig rig;
  DrumProject project;
  auto p = quarters(DrumVoice::rim, {120, 120, 120, 120});
  p.swing = 0.5f;  // every second step a quarter of a step late
  project.patterns = {p};
  rig.drums.setProject(project);
  rig.transport.setTempo({61.7, 4, 4});
  rig.transport.play();
  const auto found = onsets(rig.run(48000 * 20).left, 1000);
  ASSERT_EQ(found.size(), 21u);
  for (size_t n = 0; n < found.size(); ++n) {
    const double beats = static_cast<double>(n) + (n % 2 == 1 ? 0.25 : 0.0);
    EXPECT_EQ(found[n], std::llround(beats * 48000.0 * 60.0 / 61.7)) << n;
  }
}

TEST(DrumSequencer, BlockSizeChangesNothingAndTheHeapStaysIdle) {
  auto project = DrumProject::factory();
  for (auto& voice : project.patterns[0].steps)
    for (auto& step : voice) step.chance = 70;
  project.patterns[0].swing = 0.3f;
  project.song = {{0, 1}, {15, 2}, {8, 1}};
  auto louder = project;
  louder.kit[1].level = 1.7f;
  std::vector<float> first;
  for (int block : kBlocks) {
    Rig rig;
    rig.drums.setProject(project);
    rig.transport.setTempo({157.3, 4, 4});
    rig.transport.setLoop(33333, 411111);
    rig.transport.play();
    const auto audio = rig.run(600000, block, {{50001, [&] { rig.drums.selectPattern(8); }},
                                               {200000, [&] { rig.drums.setProject(louder); }},
                                               {250007, [&] { rig.drums.setSongMode(true); }},
                                               {300000, [&] { rig.transport.seek(350001); }}});
    EXPECT_EQ(audio.heapCalls, 0) << block;
    EXPECT_GT(peak(audio.left), 0.1f);
    if (first.empty()) first = audio.left;
    EXPECT_EQ(audio.left, first) << block;
  }
}

TEST(DrumSequencer, FactoryPatternsAreBalancedAndNeverClip) {
  const auto project = DrumProject::factory();
  ASSERT_GE(project.patterns.size(), 12u);
  ASSERT_LE(project.patterns.size(), 16u);
  for (double rate : {44100.0, 48000.0, 96000.0}) {
    for (size_t i = 0; i < project.patterns.size(); ++i) {
      Rig rig(rate);
      const auto& p = project.patterns[i];
      EXPECT_TRUE(p.name.isNotEmpty());
      rig.drums.setProject(project);
      rig.drums.selectPattern(static_cast<int>(i));
      rig.transport.setTempo({120, p.beatsPerBar, p.beatUnit});
      rig.transport.play();
      const auto audio = rig.run(static_cast<int>(rate * 0.5 * p.quartersPerBar() * p.bars));
      ASSERT_TRUE(allFinite(audio.left) && allFinite(audio.right));
      const float most = std::max(peak(audio.left), peak(audio.right));
      double energy = 0.0;
      for (float v : audio.left) energy += v * v;
      const double rms = 10.0 * std::log10(energy / static_cast<double>(audio.left.size()));
      EXPECT_LT(most, 1.0f) << p.name << rate;
      EXPECT_GT(rms, -31.0) << p.name << rate;
      EXPECT_LT(rms, -15.0) << p.name << rate;
    }
  }
}

TEST(DrumSequencer, ClosedHatChokesTheOpenHat) {
  const auto tail = [](bool closes) {
    Rig rig;
    DrumProject project;
    auto p = quarters(DrumVoice::openHat, {127, 0, 0, 0});
    p.stepsPerBar = 16;
    if (closes) p.at(DrumVoice::closedHat, 0, 1).velocity = 1;  // too soft to hear itself
    project.patterns = {p};
    rig.drums.setProject(project);
    rig.transport.play();
    return peak(rig.run(48000).left, 6000 + 720, 12000);  // 15 ms after the second step
  };
  EXPECT_GT(tail(false), 0.02f);
  EXPECT_LT(tail(true), 0.001f);
}

TEST(DrumSequencer, ChanceDecidesHowOftenAStepPlays) {
  const auto hits = [](int chance) {
    Rig rig;
    DrumProject project;
    auto p = quarters(DrumVoice::rim, {120, 120, 120, 120});
    for (int step = 0; step < 4; ++step) p.at(DrumVoice::rim, 0, step).chance = static_cast<std::uint8_t>(chance);
    project.patterns = {p};
    rig.drums.setProject(project);
    rig.transport.setTempo({300, 4, 4});  // 9600 samples a step
    rig.transport.play();
    return onsets(rig.run(9600 * 400).left, 1000).size();
  };
  EXPECT_EQ(hits(100), 400u);
  EXPECT_EQ(hits(0), 0u);
  EXPECT_NEAR(static_cast<double>(hits(50)), 200.0, 40.0);
}

TEST(DrumSequencer, SongPlaysItsPartsInOrderAndStartsAgain) {
  Rig rig;
  DrumProject project;
  project.patterns = {quarters(DrumVoice::rim, {120, 0, 0, 0}), quarters(DrumVoice::rim, {0, 120, 0, 0})};
  project.patterns[1].beatsPerBar = 3;  // three quarters in four steps
  project.song = {{0, 2}, {1, 1}};
  rig.drums.setProject(project);
  rig.drums.setSongMode(true);
  rig.transport.play();  // 24000 samples a quarter
  const auto audio = rig.run(24000 * 22 + 1);  // two passes of eleven quarters and one sample
  EXPECT_EQ(onsets(audio.left, 1000), (std::vector<int>{0, 96000, 192000 + 18000, 264000, 360000, 456000 + 18000, 528000}));
  EXPECT_EQ(rig.drums.currentPart(), 0);
  EXPECT_EQ(rig.drums.currentPattern(), 0);
}

TEST(DrumSequencer, ANewPatternWaitsForTheBar) {
  Rig rig;
  DrumProject project;
  project.patterns = {quarters(DrumVoice::rim, {120, 120, 120, 120}), quarters(DrumVoice::rim, {120, 0, 0, 0})};
  rig.drums.setProject(project);
  rig.transport.play();
  const auto audio = rig.run(24000 * 12, 512, {{30000, [&] { rig.drums.selectPattern(1); }}});
  EXPECT_EQ(onsets(audio.left, 1000), (std::vector<int>{0, 24000, 48000, 72000, 96000, 192000}));
  EXPECT_EQ(rig.drums.currentPattern(), 1);
  EXPECT_EQ(rig.drums.currentStep(), 3);
}

TEST(DrumSequencer, MixControlsDoWhatTheySay) {
  const auto play = [](DrumVoice voice, DrumProject::Mix mix) {
    Rig rig;
    DrumProject project;
    project.patterns = {quarters(voice, {127, 0, 0, 0})};
    project.kit[static_cast<size_t>(voice)] = mix;
    rig.drums.setProject(project);
    rig.transport.play();
    return rig.run(90000);
  };
  const auto plain = play(DrumVoice::lowTom, {});
  EXPECT_EQ(plain.left, plain.right);
  EXPECT_EQ(peak(play(DrumVoice::lowTom, {0.0f, 0, 0, 1}).left), 0.0f);
  const auto hard = play(DrumVoice::lowTom, {1, -1, 0, 1});
  EXPECT_LT(peak(hard.right), 1.0e-6f);
  EXPECT_NEAR(peak(hard.left) / peak(plain.left), 1.414f, 0.01f);
  const double low = frequency(plain.left, 9600, 24000, 48000), high = frequency(play(DrumVoice::lowTom, {1, 0, 12, 1}).left, 9600, 24000, 48000);
  EXPECT_NEAR(low, 84.0, 3.0);
  EXPECT_NEAR(high / low, 2.0, 0.03);
  EXPECT_GT(peak(play(DrumVoice::lowTom, {1, 0, 0, 2}).left, 24000, 30000), 3.0f * peak(plain.left, 24000, 30000));
}

TEST(DrumSequencer, StoppingAndEditingNeverClick) {
  Rig rig;
  auto project = DrumProject::factory();
  rig.drums.setProject(project);
  rig.drums.selectPattern(2);
  for (auto& m : project.kit) m = {0.3f, 0.8f, 3.0f, 0.5f};
  rig.transport.play();
  // Between two hits, while the crash is still ringing.
  const auto audio = rig.run(48000, 512, {{10000, [&] { rig.drums.setProject(project); }},
                                          {11000, [&] { rig.transport.stop(); }}});
  EXPECT_LT(steepest(audio.left, 9990, 11500), 1.2f * steepest(audio.left, 9000, 9990));
  EXPECT_GT(peak(audio.left, 11200, 12000), 0.005f);  // rings out
  EXPECT_EQ(rig.drums.currentStep(), -1);
}

TEST(DrumSequencer, OffAndEmptyAreSilent) {
  Rig rig;
  rig.transport.play();
  EXPECT_EQ(peak(rig.run(24000).left), 0.0f);  // no project yet
  rig.drums.setProject({});
  EXPECT_EQ(peak(rig.run(24000).left), 0.0f);
  rig.drums.setProject(DrumProject::factory());
  rig.drums.setOn(false);
  EXPECT_EQ(peak(rig.run(48000).left), 0.0f);
}

TEST(DrumSequencer, APadSoundsAtOnceWhetherOrNotTheSequenceRuns) {
  Rig rig;
  rig.drums.setProject(DrumProject::factory());
  rig.drums.setOn(false);
  const auto audio = rig.run(48000, 512, {{4096, [&] { rig.drums.hit(DrumVoice::snare, 110); }},
                                          {30000, [&] { rig.drums.hit(DrumVoice::kick, 0); }}});
  EXPECT_EQ(audio.heapCalls, 0);
  EXPECT_EQ(peak(audio.left, 0, 4096), 0.0f);
  EXPECT_GT(peak(audio.left, 4096, 6000), 0.05f);
  EXPECT_LT(peak(audio.left, 30000), 0.001f) << "played once, and velocity 0 is no hit";
  EXPECT_LT(rig.drums.currentStep(), 0);
}

TEST(DrumSequencer, WildValuesAreBroughtIntoRange) {
  Rig rig;
  const float nan = std::nanf("");
  DrumProject project;
  project.patterns = {quarters(DrumVoice::snare, {255, 127, 127, 127})};
  project.patterns[0].swing = nan;
  project.song = {{99, -5}, {-1, 1000}};
  for (auto& m : project.kit) m = {nan, nan, nan, nan};
  rig.drums.setLevel(nan);
  rig.drums.setProject(project);
  rig.drums.setLevel(5.0f);
  rig.drums.setSongMode(true);
  rig.drums.selectPattern(-3);
  rig.transport.play();
  EXPECT_TRUE(allFinite(rig.run(100000).left));
}

TEST(DrumProject, SurvivesTheTripThroughAFile) {
  auto project = DrumProject::factory();
  project.song = {{3, 2}, {1, 4}};
  project.kit[0] = {0.7f, -0.2f, 1.5f, 0.8f};
  project.patterns[0].at(DrumVoice::snare, 1, 4).chance = 35;
  const juce::TemporaryFile temp(".json");
  ASSERT_TRUE(project.save(temp.getFile()).wasOk());
  DrumProject back;
  ASSERT_TRUE(DrumProject::load(temp.getFile(), back).wasOk());
  ASSERT_EQ(back.patterns.size(), project.patterns.size());
  for (size_t i = 0; i < back.patterns.size(); ++i) {
    const auto &a = project.patterns[i], &b = back.patterns[i];
    EXPECT_EQ(a.name, b.name);
    EXPECT_EQ(a.bars, b.bars);
    for (int v = 0; v < kDrumVoices; ++v)
      for (int step = 0; step < a.bars * a.stepsPerBar; ++step)
        EXPECT_EQ(a.at(static_cast<DrumVoice>(v), step / a.stepsPerBar, step % a.stepsPerBar).velocity,
                  b.at(static_cast<DrumVoice>(v), step / a.stepsPerBar, step % a.stepsPerBar).velocity);
  }
  EXPECT_EQ(back.patterns[0].at(DrumVoice::snare, 1, 4).chance, 35);
  EXPECT_EQ(back.song[1].repeats, 4);
  EXPECT_FLOAT_EQ(back.kit[0].tune, 1.5f);
}

TEST(DrumProject, KeepsFieldsItDoesNotKnow) {
  const auto json = juce::JSON::parse(R"({"version":1,"author":"D","kit":{"cowbell":{"level":1},"kick":{"level":0.5,"mic":"in"}},
    "patterns":[{"name":"A","bars":1,"colour":"red","voices":{"cowbell":{"velocity":[1]},"kick":{"velocity":[100]}}}]})");
  DrumProject project;
  ASSERT_TRUE(DrumProject::fromJson(json, project).wasOk());
  EXPECT_EQ(project.patterns[0].at(DrumVoice::kick, 0, 0).velocity, 100);
  project.patterns[0].name = "B";
  const auto saved = project.toJson();
  EXPECT_EQ(saved["author"].toString(), "D");
  EXPECT_EQ(saved["kit"]["kick"]["mic"].toString(), "in");
  EXPECT_TRUE(saved["kit"]["cowbell"].isObject());
  EXPECT_EQ(saved["patterns"][0]["colour"].toString(), "red");
  EXPECT_EQ(saved["patterns"][0]["name"].toString(), "B");
  EXPECT_TRUE(saved["patterns"][0]["voices"]["cowbell"].isObject());
}

TEST(DrumProject, DamagedFilesAreReportedAndChangeNothing) {
  DrumProject project;
  project.patterns = {quarters(DrumVoice::kick, {1})};
  const juce::TemporaryFile temp(".json");
  EXPECT_TRUE(DrumProject::load(temp.getFile(), project).failed());
  for (const char* text : {"", "{\"version\":1,\"patt", "[]", "{\"version\":1}", "{\"version\":99,\"patterns\":[]}", "{\"version\":1,\"patterns\":[3]}"}) {
    temp.getFile().replaceWithText(text);
    const auto result = DrumProject::load(temp.getFile(), project);
    EXPECT_TRUE(result.failed()) << text;
    EXPECT_TRUE(result.getErrorMessage().isNotEmpty());
  }
  EXPECT_EQ(project.patterns.size(), 1u);
}
