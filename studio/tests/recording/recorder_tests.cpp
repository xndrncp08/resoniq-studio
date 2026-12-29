#include <sys/resource.h>

#include <csignal>
#include <thread>

#include "RealtimeGuard.h"
#include "TestSession.h"
#include "studio/recording/Recorder.h"
#include "studio/recording/WavFile.h"

using namespace resoniq;

namespace {

constexpr int kRoundTrip = 37, kWetLatency = 111;

// An audio device with a guitar plugged in. The dry input is noise that
// depends only on the time; the wet signal is that input, later and inverted
// on the right.
struct Device {
  Transport transport;
  Recorder recorder;
  std::int64_t now{0};  // samples since the device started
  int block{512};
  int heapCalls{0};
  juce::AudioBuffer<float> di{1, 4096}, wet{2, 4096};

  void run(std::int64_t frames) {
    while (frames > 0) {
      const int n = static_cast<int>(std::min<std::int64_t>(block, frames));
      for (int i = 0; i < n; ++i) {
        di.setSample(0, i, noiseAt(now + i));
        wet.setSample(0, i, noiseAt(now + i - kWetLatency));
        wet.setSample(1, i, -noiseAt(now + i - kWetLatency));
      }
      const RecordFeed feed{{di.getReadPointer(0)}, {wet.getReadPointer(0), wet.getReadPointer(1)}};
      {
        RealtimeGuard guard;
        transport.process(n, [&](const Segment& s) { recorder.process(s, &feed, 1); });
        heapCalls += guard.count();
      }
      now += n;
      frames -= n;
    }
  }

  // finish() waits for the callbacks that bring in the last samples.
  juce::Result finish(Session& session, juce::StringArray* clips = nullptr) {
    std::atomic<bool> stop{false};
    std::thread callbacks([&] {
      while (!stop.load()) {
        run(256);
        std::this_thread::sleep_for(std::chrono::microseconds(200));
      }
    });
    const auto result = recorder.finish(session, clips);
    stop.store(true);
    callbacks.join();
    return result;
  }
};

struct Studio {
  TempFolder temp;
  std::unique_ptr<Session> session = makeSession(temp / "s");
  juce::String track;
  Device device;

  Studio() {
    session->perform("Track", [&](SessionData& d) { track = addTrack(d, TrackKind::guitar, "Lead / Gtr"); return true; });
  }
  RecordOptions options() const {
    RecordOptions o;
    o.tracks = {{track, 1, 2, kWetLatency, juce::var("rig!")}};
    o.roundTripSamples = kRoundTrip;
    o.bufferSeconds = 20.0;
    return o;
  }
  juce::AudioBuffer<float> file(const juce::String& name) const { return readAudio(session->audioFolder().getChildFile(name)); }
};

// Checks that a take holds what was played while its stretch of the timeline
// was heard. `clock` is the device time at which the take's first timeline
// sample left the speakers.
void expectPlayed(const Studio& s, const Take& take, std::int64_t clock) {
  const auto di = s.file(take.di.file), wet = s.file(take.wet.file);
  ASSERT_GE(di.getNumSamples(), take.di.start + take.length);
  ASSERT_GE(wet.getNumSamples(), take.wet.start + take.length);
  std::int64_t wrong = 0;
  for (std::int64_t i = 0; i < take.length; ++i) {
    const float played = noiseAt(clock + i + kRoundTrip);
    const int d = static_cast<int>(take.di.start + i), w = static_cast<int>(take.wet.start + i);
    if (!same(di.getSample(0, d), played) || !same(wet.getSample(0, w), played) || !same(wet.getSample(1, w), -played)) ++wrong;
  }
  EXPECT_EQ(wrong, 0);
}

}  // namespace

class RecorderBlocks : public testing::TestWithParam<int> {};
INSTANTIATE_TEST_SUITE_P(Sizes, RecorderBlocks, testing::Values(1, 17, 64, 480, 512, 4096));

TEST_P(RecorderBlocks, ATakeIsTheInputBitForBitAndLinedUp) {
  Studio s;
  s.device.block = GetParam();
  s.device.run(1000);  // the device has been on for a while
  ASSERT_TRUE(s.device.recorder.start(*s.session, s.options()).wasOk());
  s.device.transport.seek(5000);
  s.device.transport.setRecording(true);
  s.device.run(20000);
  s.device.transport.stop();
  juce::StringArray clips;
  const auto result = s.device.finish(*s.session, &clips);
  EXPECT_TRUE(result.wasOk()) << result.getErrorMessage();
  EXPECT_EQ(s.device.heapCalls, 0);
  ASSERT_EQ(clips.size(), 1);
  const auto& clip = *findClip(*s.session->data(), clips[0]).second;
  EXPECT_EQ(clip.position, 5000);
  EXPECT_EQ(clip.length, 20000);
  ASSERT_EQ(clip.takes.size(), 1u);
  EXPECT_EQ(clip.takes[0].rig.toString(), "rig!");
  EXPECT_EQ(clip.takes[0].lostSamples, 0);
  expectPlayed(s, clip.takes[0], 1000);
  EXPECT_TRUE(Recorder::unfinished(*s.session).isEmpty());
}

TEST_P(RecorderBlocks, LoopTakesLoseNothingAtTheWrap) {
  Studio s;
  s.device.block = GetParam();
  s.device.transport.setLoop(2000, 5000);
  ASSERT_TRUE(s.device.recorder.start(*s.session, s.options()).wasOk());
  s.device.transport.seek(1500);
  s.device.transport.setRecording(true);
  s.device.run(3500 + 3000 + 3000 + 700);
  s.device.transport.stop();
  juce::StringArray clips;
  ASSERT_TRUE(s.device.finish(*s.session, &clips).wasOk());
  EXPECT_EQ(s.device.heapCalls, 0);
  ASSERT_EQ(clips.size(), 1);
  const auto& clip = *findClip(*s.session->data(), clips[0]).second;
  EXPECT_EQ(clip.position, 1500);
  EXPECT_EQ(clip.end(), 5000);
  ASSERT_EQ(clip.takes.size(), 4u);
  const std::int64_t starts[] = {0, 3500, 6500, 9500}, lengths[] = {3500, 3000, 3000, 700};
  for (std::size_t i = 0; i < 4; ++i) {
    EXPECT_EQ(clip.takes[i].length, lengths[i]);
    EXPECT_EQ(clip.takes[i].at, i == 0 ? 0 : 500);
    EXPECT_EQ(clip.takes[i].di.start, starts[i]);  // each pass follows the last one
    expectPlayed(s, clip.takes[i], starts[i]);
  }
}

TEST_P(RecorderBlocks, PunchRecordsExactlyTheRange) {
  Studio s;
  s.device.block = GetParam();
  s.session->perform("Punch", [](SessionData& d) { d.punch = {true, 3001, 7777}; return true; });
  ASSERT_TRUE(s.device.recorder.start(*s.session, s.options()).wasOk());
  s.device.transport.setLoop(0, 9000);
  s.device.transport.setRecording(true);
  s.device.run(9000 + 9000);
  juce::StringArray clips;  // still rolling: finish() ends the recording by itself
  ASSERT_TRUE(s.device.finish(*s.session, &clips).wasOk());
  EXPECT_EQ(s.device.heapCalls, 0);
  ASSERT_EQ(clips.size(), 1);
  const auto& clip = *findClip(*s.session->data(), clips[0]).second;
  EXPECT_EQ(clip.position, 3001);
  EXPECT_EQ(clip.end(), 7777);
  ASSERT_GE(clip.takes.size(), 2u);
  expectPlayed(s, clip.takes[0], 3001);
  expectPlayed(s, clip.takes[1], 9000 + 3001);
}

TEST(Recorder, CountsAndMarksWhatASlowDiskLoses) {
  Studio s;
  auto options = s.options();
  options.bufferSeconds = 0.05;  // 2400 samples
  ASSERT_TRUE(s.device.recorder.start(*s.session, options).wasOk());
  s.device.transport.setRecording(true);
  s.device.run(48000);  // a second of audio at once: no disk keeps up with that
  const auto lost = s.device.recorder.lostSamples();
  EXPECT_GT(lost, 0);
  for (int i = 0; i < 20; ++i) {  // and then at a pace it can follow
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    s.device.run(512);
  }
  EXPECT_EQ(s.device.recorder.lostSamples(), lost);
  s.device.transport.stop();
  juce::StringArray clips;
  EXPECT_TRUE(s.device.finish(*s.session, &clips).wasOk());
  ASSERT_EQ(clips.size(), 1);
  const auto& take = *findClip(*s.session->data(), clips[0]).second->take();
  EXPECT_EQ(take.length, 48000 + 20 * 512);
  EXPECT_NEAR(static_cast<double>(take.lostSamples), static_cast<double>(lost), kWetLatency + kRoundTrip);
  // Every sample is either the one that was played or silence, so what came
  // after the loss is still in time.
  const auto di = s.file(take.di.file);
  std::int64_t silent = 0, wrong = 0;
  for (int i = 0; i < take.length; ++i) {
    const float sample = di.getSample(0, static_cast<int>(take.di.start) + i);
    if (same(sample, 0.0f)) ++silent;
    else if (!same(sample, noiseAt(i + kRoundTrip))) ++wrong;
  }
  EXPECT_EQ(wrong, 0);
  EXPECT_LE(silent, lost);
  EXPECT_EQ(di.getSample(0, static_cast<int>(take.length) - 1), noiseAt(take.length - 1 + kRoundTrip));
}

TEST(Recorder, AFullDiskReportsAnErrorAndKeepsWhatItHolds) {
  Studio s;
  ASSERT_TRUE(s.device.recorder.start(*s.session, s.options()).wasOk());
  // The system now refuses to let any file grow past this, as a full disk would.
  rlimit before{};
  getrlimit(RLIMIT_FSIZE, &before);
  const auto old = std::signal(SIGXFSZ, SIG_IGN);
  rlimit small = before;
  small.rlim_cur = 200001;
  setrlimit(RLIMIT_FSIZE, &small);
  s.device.transport.setRecording(true);
  s.device.run(100000);
  s.device.transport.stop();
  juce::StringArray clips;
  const auto result = s.device.finish(*s.session, &clips);
  setrlimit(RLIMIT_FSIZE, &before);
  std::signal(SIGXFSZ, old);
  EXPECT_TRUE(result.failed());
  EXPECT_TRUE(result.getErrorMessage().contains("Could not write")) << result.getErrorMessage();
  ASSERT_EQ(clips.size(), 1);
  const auto& take = *findClip(*s.session->data(), clips[0]).second->take();
  const auto di = s.file(take.di.file), wet = s.file(take.wet.file);
  EXPECT_EQ(di.getNumSamples(), (200001 - 80) / 4);
  EXPECT_EQ(wet.getNumSamples(), (200001 - 80) / 8);
  EXPECT_EQ(take.length, di.getNumSamples());
  int wrong = 0;
  for (int i = 0; i < di.getNumSamples(); ++i) wrong += !same(di.getSample(0, i), noiseAt(i + kRoundTrip));
  for (int i = 0; i < wet.getNumSamples(); ++i) wrong += !same(wet.getSample(1, i), -noiseAt(i + kRoundTrip));
  EXPECT_EQ(wrong, 0);
}

TEST(Recorder, AReadOnlyDiskIsReportedBeforeRecordingStarts) {
  Studio s;
  s.session->audioFolder().setReadOnly(true);
  const auto result = s.device.recorder.start(*s.session, s.options());
  EXPECT_TRUE(result.failed());
  EXPECT_TRUE(result.getErrorMessage().isNotEmpty());
  EXPECT_FALSE(s.device.recorder.isRunning());
  s.session->audioFolder().setReadOnly(false);
  EXPECT_EQ(s.session->audioFolder().getNumberOfChildFiles(juce::File::findFiles), 0);
}

TEST(Recorder, FindsAndRebuildsARecordingAfterACrash) {
  Studio s;
  ASSERT_TRUE(s.session->save().wasOk());
  ASSERT_TRUE(s.device.recorder.start(*s.session, s.options()).wasOk());
  s.device.transport.setLoop(1000, 11000);
  s.device.transport.seek(1000);
  s.device.transport.setRecording(true);
  s.device.run(25000);
  std::this_thread::sleep_for(std::chrono::milliseconds(700));  // the headers are brought up to date
  s.device.run(3000);
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  // The folder as a crash would leave it at this moment.
  const auto crashed = s.temp / "crashed";
  ASSERT_TRUE(s.session->folder().copyDirectoryTo(crashed));
  s.device.finish(*s.session);

  for (const auto& f : crashed.getChildFile("Audio").findChildFiles(juce::File::findFiles, false, "*.wav"))
    EXPECT_GE(readAudio(f).getNumSamples(), 24000);  // readable even before the repair
  std::unique_ptr<Session> session;
  ASSERT_TRUE(Session::open(crashed, session).wasOk());
  EXPECT_TRUE(findTrack(*session->data(), s.track)->clips.empty());
  const auto found = Recorder::unfinished(*session);
  ASSERT_EQ(found.size(), 1);
  // Cut one file in the middle of a sample, as a power cut might.
  {
    const auto di = crashed.getChildFile("Audio").findChildFiles(juce::File::findFiles, false, "* DI*.wav")[0];
    juce::FileOutputStream out(di);
    out.setPosition(80 + 4 * 24000 + 3);
    ASSERT_TRUE(out.truncate().wasOk());
  }
  juce::StringArray clips;
  const auto result = Recorder::recover(*session, found[0], &clips);
  EXPECT_TRUE(result.wasOk()) << result.getErrorMessage();
  ASSERT_EQ(clips.size(), 1);
  const auto& clip = *findClip(*session->data(), clips[0]).second;
  ASSERT_EQ(clip.takes.size(), 3u);
  EXPECT_EQ(clip.position, 1000);
  EXPECT_EQ(clip.takes[1].di.start, 10000);
  EXPECT_EQ(clip.takes[1].length, 10000);
  EXPECT_GE(clip.takes[2].length, 4800);  // all but what came after the last flush
  EXPECT_EQ(clip.takes[2].rig.toString(), "rig!");
  const auto di = readAudio(session->audioFolder().getChildFile(clip.takes[0].di.file));
  const auto wet = readAudio(session->audioFolder().getChildFile(clip.takes[0].wet.file));
  EXPECT_EQ(di.getNumSamples(), 24000);
  int wrong = 0;
  for (int i = 0; i < di.getNumSamples(); ++i) wrong += !same(di.getSample(0, i), noiseAt(i + kRoundTrip));
  for (int i = 0; i < wet.getNumSamples(); ++i) wrong += !same(wet.getSample(0, i), noiseAt(i + kRoundTrip));
  EXPECT_EQ(wrong, 0);
  EXPECT_TRUE(Recorder::unfinished(*session).isEmpty());
}

TEST(Recorder, FinishesWithoutADevice) {
  Studio s;
  ASSERT_TRUE(s.device.recorder.start(*s.session, s.options()).wasOk());
  EXPECT_TRUE(s.device.recorder.start(*s.session, s.options()).failed());  // one at a time
  s.device.transport.setRecording(true);
  s.device.run(9000);
  juce::StringArray clips;  // unplugged: no more callbacks
  ASSERT_TRUE(s.device.recorder.finish(*s.session, &clips).wasOk());
  ASSERT_EQ(clips.size(), 1);
  const auto& take = *findClip(*s.session->data(), clips[0]).second->take();
  EXPECT_EQ(take.length, 9000 - kRoundTrip);
  EXPECT_FALSE(s.device.recorder.isRunning());
}

TEST(Recorder, NothingRecordedLeavesNothingBehind) {
  Studio s;
  s.session->perform("Punch", [](SessionData& d) { d.punch = {true, 90000, 99000}; return true; });
  ASSERT_TRUE(s.device.recorder.start(*s.session, s.options()).wasOk());
  s.device.transport.setRecording(true);
  s.device.run(3000);
  juce::StringArray clips;
  EXPECT_TRUE(s.device.finish(*s.session, &clips).wasOk());
  EXPECT_TRUE(clips.isEmpty());
  EXPECT_EQ(s.session->audioFolder().getNumberOfChildFiles(juce::File::findFiles), 0);
}

TEST(Recorder, RecordsSeveralTracksAtOnce) {
  Studio s;
  juce::String vocal;
  s.session->perform("Track", [&](SessionData& d) { vocal = addTrack(d, TrackKind::audio, "Vocal"); return true; });
  auto options = s.options();
  options.tracks.push_back({vocal, 0, 1, 0, {}});
  options.roundTripSamples = 0;
  ASSERT_TRUE(s.device.recorder.start(*s.session, options).wasOk());
  s.device.transport.setRecording(true);
  std::vector<float> a(512, 0.25f), b(512, -0.5f);
  const RecordFeed feeds[2] = {{{a.data()}, {a.data(), nullptr}}, {{}, {b.data()}}};
  for (int i = 0; i < 10; ++i) s.device.transport.process(512, [&](const Segment& seg) { s.device.recorder.process(seg, feeds, 2); });
  juce::StringArray clips;
  ASSERT_TRUE(s.device.recorder.finish(*s.session, &clips).wasOk());
  ASSERT_EQ(clips.size(), 2);
  const auto* guitar = findTrack(*s.session->data(), s.track)->clips[0].take();
  const auto* voice = findTrack(*s.session->data(), vocal)->clips[0].take();
  EXPECT_TRUE(voice->di.file.isEmpty());
  EXPECT_EQ(s.file(voice->wet.file).getSample(0, 100), -0.5f);
  EXPECT_EQ(s.file(guitar->di.file).getSample(0, 100), 0.25f);
  EXPECT_EQ(s.file(guitar->wet.file).getSample(1, 100), 0.0f);
}

TEST(WavFile, GrowsPastFourGigabytes) {
  TempFolder temp;
  const auto file = temp / "big.wav";
  {
    rec::WavWriter wav;
    ASSERT_TRUE(wav.open(file, 48000, 2).wasOk());
    const float first[2] = {0.5f, -0.5f};
    ASSERT_TRUE(wav.write(first, 1));
  }
  constexpr std::int64_t kFrames = 600'000'000;  // 4.8 GB, nearly all of it a hole that takes no disk
  {
    juce::FileOutputStream out(file);
    out.setPosition(80 + 8 * (kFrames - 1));
    out.writeFloat(0.25f);
    out.writeFloat(0.125f);
  }
  std::int64_t frames = 0;
  ASSERT_TRUE(rec::repairWav(file, 48000, 2, frames).wasOk());
  EXPECT_EQ(frames, kFrames);
  juce::WavAudioFormat format;
  const std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(file.createInputStream().release(), true));
  ASSERT_NE(reader, nullptr);
  EXPECT_EQ(reader->lengthInSamples, kFrames);
  juce::AudioBuffer<float> last(2, 1);
  reader->read(last.getArrayOfWritePointers(), 2, kFrames - 1, 1);
  EXPECT_EQ(last.getSample(0, 0), 0.25f);
  EXPECT_EQ(last.getSample(1, 0), 0.125f);
}
