#include <algorithm>
#include <atomic>
#include <mutex>

#include "TestSession.h"
#include "studio/recording/IntegratedLoudness.h"
#include "studio/recording/Reamp.h"

using namespace resoniq;

namespace {

constexpr int kLatency = 700, kEcho = 4800;

// A gain, one echo a tenth of a second later at half the level, and a delay on everything.
struct FakeRig : RigRenderer {
  float gain{1.0f};
  std::vector<float> line;
  std::size_t at{0};
  static inline std::atomic<int> running{0}, most{0};

  bool prepare(const juce::var& rig, double, int, juce::String& error) override {
    if (rig.toString() == "broken") {
      error = "no such model";
      return false;
    }
    gain = static_cast<float>(static_cast<double>(rig));
    line.assign(kLatency + kEcho + 1, 0.0f);
    at = 0;
    return true;
  }
  int latencySamples() const override { return kLatency; }
  double tailSeconds() const override { return 0.1; }
  void process(juce::AudioBuffer<float>& b) override {
    const int now = ++running;
    for (int seen = most; now > seen && !most.compare_exchange_weak(seen, now);) {}
    for (int i = 0; i < b.getNumSamples(); ++i) {
      line[at] = b.getSample(0, i);
      const auto back = [&](std::size_t n) { return line[(at + line.size() - n) % line.size()]; };
      const float out = gain * (back(kLatency) + 0.5f * back(kLatency + kEcho));
      b.setSample(0, i, out);
      b.setSample(1, i, -out);
      at = (at + 1) % line.size();
    }
    --running;
  }
};

// A guitar track with one long take, heard from 1 s to 3 s of it.
struct Studio {
  static constexpr int kFrames = 480000;
  TempFolder temp;
  std::unique_ptr<Session> session = makeSession(temp / "s");
  juce::File audio = session->audioFolder();
  SessionData d;
  juce::String track, clip;

  Studio() {
    writeAudio(audio.getChildFile("di.wav"), 48000, 1, kFrames, [](int, int i) { return 0.5f * noiseAt(i); });
    writeAudio(audio.getChildFile("wet.wav"), 48000, 2, kFrames, [](int, int i) { return 0.1f * noiseAt(i); });
    track = addTrack(d, TrackKind::guitar, "Lead");
    clip = placeFile(d, track, "wet.wav", 0, 200000);
    auto& take = findClip(d, clip).second->takes[0];
    take.di = {"di.wav", 5000};
    take.wet.start = 5000;
    take.length = 400000;
    trimClip(d, clip, 144000, 240000);
  }
  float dry(std::int64_t i) const { return i < 0 ? 0.0f : 0.5f * noiseAt(i); }
  int audioFiles() const { return audio.getNumberOfChildFiles(juce::File::findFiles); }
};

}  // namespace

TEST(Reamp, AClipLinesUpKeepsItsTailAndItsOldTake) {
  Studio s;
  FakeRig rig;
  const auto done = reampClip(s.d, s.audio, s.clip, {"Clean", 0.8}, rig);
  ASSERT_TRUE(done.result.wasOk()) << done.result.getErrorMessage();
  EXPECT_EQ(done.take.at, 144000 - 96000);
  EXPECT_EQ(done.take.length, 96000 + 96000 + 96000);  // two seconds more on either side
  EXPECT_EQ(done.take.tail, kEcho);
  const auto wet = readAudio(s.audio.getChildFile(done.take.wet.file));
  ASSERT_EQ(wet.getNumSamples(), done.take.length + kEcho);
  float worst = 0.0f;
  for (int i = 0; i < wet.getNumSamples(); ++i) {
    // The echo of what was played before the clip is there as well.
    const auto file = done.take.di.start + i;
    const float now = i < done.take.length ? s.dry(file) : 0.0f;
    worst = std::max(worst, std::abs(wet.getSample(0, i) - 0.8f * (now + 0.5f * s.dry(file - kEcho))));
  }
  EXPECT_LT(worst, 1e-6f);

  auto after = s.d;
  ASSERT_TRUE(addReamped(after, s.clip, done));
  const auto& clip = *findClip(after, s.clip).second;
  ASSERT_EQ(clip.takes.size(), 2u);
  EXPECT_EQ(clip.takeId, done.take.id);
  EXPECT_EQ(jsonOf(s.d).contains(done.take.id), false);
  EXPECT_EQ(clip.takes[0].id, findClip(s.d, s.clip).second->takes[0].id);
  // Both takes hold the same dry sample at the same place on the timeline.
  EXPECT_EQ(clip.takes[1].di.start - clip.takes[1].at, clip.takes[0].di.start - clip.takes[0].at);
  EXPECT_EQ(clip.length, 96000);  // it stopped inside the take, so it still does
  SessionData back;
  EXPECT_TRUE(fromVar(toVar(after), back).wasOk());
  EXPECT_EQ(jsonOf(back), jsonOf(after));
}

TEST(Reamp, AClipAtTheEndOfItsTakeOpensUpForTheTail) {
  Studio s;
  trimClip(s.d, s.clip, 300000, 400000);
  FakeRig rig;
  const auto done = reampClip(s.d, s.audio, s.clip, {"Clean", 1.0}, rig);
  auto after = s.d;
  ASSERT_TRUE(addReamped(after, s.clip, done));
  EXPECT_EQ(findClip(after, s.clip).second->end(), 400000 + kEcho);
  auto crowded = s.d;
  placeFile(crowded, s.track, "wet.wav", 401000, 1000);
  ASSERT_TRUE(addReamped(crowded, s.clip, done));
  EXPECT_EQ(findClip(crowded, s.clip).second->end(), 401000);
}

TEST(Reamp, ARangeRunsAcrossClips) {
  Studio s;
  duplicateClip(s.d, s.clip, 300000);  // [144000, 240000) and [300000, 396000)
  FakeRig rig;
  const auto done = reampRange(s.d, s.audio, s.track, 200000, 350000, {"Crunch", 1.0}, rig);
  ASSERT_TRUE(done.result.wasOk()) << done.result.getErrorMessage();
  const auto di = readAudio(s.audio.getChildFile(done.take.di.file)), wet = readAudio(s.audio.getChildFile(done.take.wet.file));
  EXPECT_EQ(di.getNumSamples(), 150000);
  EXPECT_EQ(wet.getNumSamples(), 150000 + kEcho);
  EXPECT_EQ(di.getSample(0, 1000), s.dry(5000 + 201000));
  EXPECT_EQ(di.getSample(0, 60000), 0.0f);
  EXPECT_NEAR(wet.getSample(0, 120000), s.dry(5000 + 164000) + 0.5f * s.dry(5000 + 164000 - kEcho), 1e-6f);
  auto after = s.d;
  const auto placed = placeReamped(after, s.track, 200000, done);
  ASSERT_TRUE(placed.isNotEmpty());
  EXPECT_EQ(findClip(after, placed).second->take()->name, "Crunch");
  EXPECT_EQ(findClip(after, placed).second->position, 200000);
  EXPECT_EQ(findClip(after, s.clip).second->takes.size(), 1u);
  EXPECT_TRUE(reampRange(s.d, s.audio, s.track, 250000, 290000, {"x", 1.0}, rig).result.failed());  // nothing there
  // What lay outside the range is still there on both sides.
  const auto& clips = findTrack(after, s.track)->clips;
  ASSERT_EQ(clips.size(), 3u);
  EXPECT_EQ(findClip(after, s.clip).second->position, 144000);
  EXPECT_EQ(after.end(), 396000);
}

TEST(Reamp, FailuresAndCancellingLeaveNoFiles) {
  Studio s;
  FakeRig rig;
  const int before = s.audioFiles();
  const auto broken = reampClip(s.d, s.audio, s.clip, {"Bad", "broken"}, rig);
  EXPECT_TRUE(broken.result.getErrorMessage().contains("no such model"));
  EXPECT_TRUE(reampClip(s.d, s.audio, s.clip, {"Loud", 1e39}, rig).result.failed());  // infinite
  EXPECT_TRUE(reampClip(s.d, s.audio, s.clip, {"Stop", 1.0}, rig, [](double p) { return p < 0.5; }).result.failed());
  EXPECT_TRUE(reampRange(s.d, s.audio, s.track, 150000, 200000, {"Stop", 1.0}, rig, [](double p) { return p < 0.5; }).result.failed());
  {
    const FullDisk disk(100000);
    EXPECT_TRUE(reampClip(s.d, s.audio, s.clip, {"Full", 1.0}, rig).result.failed());
    EXPECT_TRUE(reampRange(s.d, s.audio, s.track, 150000, 200000, {"Full", 1.0}, rig).result.failed());
  }
  EXPECT_EQ(s.audioFiles(), before);
  EXPECT_FALSE(addReamped(s.d, s.clip, broken));
}

TEST(ReampRoom, MatchesTheRigsInLoudnessAndKeepsToItsWorkers) {
  Studio s;
  FakeRig::most = 0;
  int made = 0;
  double last = 0.0;
  const auto results = reampRoom(s.d, s.audio, s.clip, {{"Quiet", 0.05}, {"Loud", 0.9}, {"Missing", "broken"}, {"Middle", 0.3}, {"Soft", 0.1}},
                                 [&] { ++made; return std::make_unique<FakeRig>(); }, 2, [&](double p) { EXPECT_GE(p, last); last = p; return true; });
  EXPECT_EQ(made, 2);
  EXPECT_LE(FakeRig::most.load(), 2);
  ASSERT_EQ(results.size(), 5u);
  EXPECT_TRUE(results[2].result.failed());
  EXPECT_EQ(results[3].name, "Middle");
  double level = 0.0;
  for (const std::size_t i : {0u, 1u, 3u, 4u}) {
    ASSERT_TRUE(results[i].result.wasOk()) << results[i].result.getErrorMessage();
    ASSERT_TRUE(results[i].lufs.has_value());
    const double matched = *results[i].lufs + results[i].take.gainDb;
    if (i > 0) EXPECT_NEAR(matched, level, 1e-9);
    level = matched;
    EXPECT_LE(static_cast<double>(results[i].peakDb) + results[i].take.gainDb, -0.999);
  }
  EXPECT_NEAR(*results[1].lufs - *results[0].lufs, 20.0 * std::log10(0.9 / 0.05), 0.01);
  // One at a time, as they come in, they end up no louder than the take.
  std::vector<Reamped> one{results[0]};
  const auto heard = matchLoudness(s.d, s.audio, s.clip, one);
  ASSERT_TRUE(heard.has_value());
  EXPECT_LE(*one[0].lufs + one[0].take.gainDb, *heard + 1e-9);

  const int files = s.audioFiles();
  const auto stopped = reampRoom(s.d, s.audio, s.clip, {{"A", 1.0}, {"B", 1.0}}, [] { return std::make_unique<FakeRig>(); }, 8, [](double p) { return p < 0.6; });
  EXPECT_TRUE(stopped[0].result.failed() && stopped[1].result.failed());
  EXPECT_EQ(s.audioFiles(), files);
}

namespace {

double loudnessOfTone(double rate, double hz, std::vector<std::pair<double, double>> secondsAndDb, bool bothSides) {
  rec::IntegratedLoudness meter(rate);
  std::int64_t at = 0;
  for (const auto& [seconds, db] : secondsAndDb) {
    std::vector<float> tone(static_cast<std::size_t>(seconds * rate)), silence(tone.size(), 0.0f);
    for (auto& x : tone) x = static_cast<float>(std::pow(10.0, db / 20.0) * std::sin(2.0 * juce::MathConstants<double>::pi * hz * static_cast<double>(at++) / rate));
    meter.add(tone.data(), bothSides ? tone.data() : silence.data(), static_cast<int>(tone.size()));
  }
  return meter.lufs().value_or(-200.0);
}

}  // namespace

TEST(IntegratedLoudness, MeetsTheStandardsReference) {
  // BS.1770: 997 Hz at 0 dBFS in one front channel reads -3.01 LKFS.
  for (const double rate : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0})
    EXPECT_NEAR(loudnessOfTone(rate, 997.0, {{5.0, 0.0}}, false), -3.01, 0.01) << rate;
}

TEST(IntegratedLoudness, PassesTheGatingCasesOfEbuTech3341) {
  EXPECT_NEAR(loudnessOfTone(48000, 1000.0, {{20.0, -23.0}}, true), -23.0, 0.1);
  EXPECT_NEAR(loudnessOfTone(48000, 1000.0, {{20.0, -33.0}}, true), -33.0, 0.1);
  EXPECT_NEAR(loudnessOfTone(48000, 1000.0, {{10.0, -36.0}, {60.0, -23.0}, {10.0, -36.0}}, true), -23.0, 0.1);
  EXPECT_NEAR(loudnessOfTone(48000, 1000.0, {{10.0, -72.0}, {10.0, -36.0}, {60.0, -23.0}, {10.0, -36.0}, {10.0, -72.0}}, true), -23.0, 0.1);
  EXPECT_NEAR(loudnessOfTone(48000, 1000.0, {{20.0, -26.0}, {20.1, -20.0}, {20.0, -26.0}}, true), -23.0, 0.1);
}

TEST(IntegratedLoudness, SilenceAndScrapsHaveNone) {
  rec::IntegratedLoudness meter(48000);
  const std::vector<float> silence(96000, 0.0f), scrap(9600, 0.5f);
  meter.add(silence.data(), silence.data(), 96000);
  EXPECT_FALSE(meter.lufs().has_value());
  rec::IntegratedLoudness brief(48000);
  brief.add(scrap.data(), scrap.data(), 9600);
  EXPECT_FALSE(brief.lufs().has_value());
}
