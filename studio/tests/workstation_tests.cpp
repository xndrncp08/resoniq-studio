#include "studio/Workstation.h"

#include <thread>

#include "RealtimeGuard.h"
#include "recording/TestSession.h"

using namespace resoniq;

namespace {

// An interface with a guitar in it and a rig that halves and delays, on a
// thread of its own. What it plays is noise that never repeats, so a sample
// says where in time it came from.
struct Device {
  static constexpr int kBlock = 128, kRigLatency = 37;
  Workstation& studio;
  std::atomic<bool> quit{false};
  std::atomic<int> heapCalls{0};
  std::atomic<float> loudest{0.0f};
  std::thread thread;

  explicit Device(Workstation& w) : studio(w) {
    studio.prepare(48000, kBlock);
    thread = std::thread([this] {
      std::array<float, kBlock> in, left, right;
      for (std::int64_t now = 0; !quit.load(); now += kBlock) {
        {
          RealtimeGuard guard;
          for (int i = 0; i < kBlock; ++i) {
            const auto at = static_cast<std::size_t>(i);
            in[at] = noiseAt(now + i);
            left[at] = right[at] = 0.5f * noiseAt(now + i - kRigLatency);
          }
          const float* const from[]{in.data()};
          float* const to[]{left.data(), right.data()};
          studio.captureInput(from, 1, kBlock);
          studio.process(to, 2, kBlock);
          float peak = 0.0f;
          for (const float v : left) peak = std::max(peak, std::abs(v));
          loudest.store(std::max(loudest.load(), peak));
          heapCalls += guard.count();
        }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
      }
    });
  }
  ~Device() { stop(); }
  void stop() {
    quit.store(true);
    if (thread.joinable()) thread.join();
  }
  void until(const std::function<bool()>& done) {
    for (int i = 0; i < 10000 && !done(); ++i) {
      studio.update();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(done());
  }
};

const Take& firstTake(const Workstation& w) { return w.session()->data()->tracks.front().clips.front().takes.front(); }

}  // namespace

TEST(Workstation, RecordsTheGuitarAndTheRigInLineAndPlaysThemBack) {
  TempFolder temp;
  Workstation studio;
  Device device(studio);
  int changes = 0;
  studio.onChange = [&] { ++changes; };
  EXPECT_TRUE(studio.record({}).failed()) << "there is nowhere to record to";
  ASSERT_TRUE(studio.create(temp / "Song").wasOk());

  Workstation::Source source;
  source.rigLatencySamples = Device::kRigLatency;
  source.rig = "a rig";
  ASSERT_TRUE(studio.record(source).wasOk());
  EXPECT_TRUE(studio.isRecording());
  device.until([&] { return studio.transport.position() > 24000; });
  studio.stop();
  EXPECT_FALSE(studio.isRecording());
  EXPECT_FALSE(studio.transport.isPlaying());
  EXPECT_GT(changes, 0);

  ASSERT_EQ(studio.session()->data()->tracks.size(), 1u);
  ASSERT_EQ(studio.session()->data()->tracks.front().clips.size(), 1u);
  const auto& take = firstTake(studio);
  EXPECT_GE(take.length, 24000);
  EXPECT_EQ(take.rig.toString(), "a rig");
  const auto di = readAudio(studio.session()->audioFolder().getChildFile(take.di.file));
  const auto wet = readAudio(studio.session()->audioFolder().getChildFile(take.wet.file));
  int wrong = 0;
  for (int i = 0; i < 20000; ++i)
    wrong += !same(0.5f * di.getSample(0, static_cast<int>(take.di.start) + i), wet.getSample(0, static_cast<int>(take.wet.start) + i));
  EXPECT_EQ(wrong, 0) << "the two files do not line up";

  studio.seek(0);
  device.until([&] { return studio.transport.position() == 0; });
  studio.play();
  device.loudest.store(0.0f);
  device.until([&] { return studio.transport.position() > 12000; });
  EXPECT_GT(device.loudest.load(), 0.3f) << "only the live rig is heard";  // the rig alone peaks at 0.25
  studio.stop();
  device.stop();
  EXPECT_EQ(device.heapCalls.load(), 0);
}

TEST(Workstation, KeepsTheWorkWhenItEndsMidRecording) {
  TempFolder temp;
  {
    Workstation studio;
    Device device(studio);
    ASSERT_TRUE(studio.create(temp / "Song").wasOk());
    ASSERT_TRUE(studio.record({}).wasOk());
    device.until([&] { return studio.transport.position() > 9600; });
    device.stop();  // the interface is pulled out
  }
  Workstation again;
  ASSERT_TRUE(again.open(temp / "Song").wasOk());
  EXPECT_GE(firstTake(again).length, 9600);
  EXPECT_TRUE(again.session()->missingAudio().isEmpty());
}

TEST(Workstation, CountsInAndCanBeStoppedBeforeItStarts) {
  TempFolder temp;
  Workstation studio;
  Device device(studio);
  ASSERT_TRUE(studio.create(temp / "Song").wasOk());
  studio.setTempo({400.0, 4, 4});
  studio.metronome.setCountInBars(1);
  ASSERT_TRUE(studio.record({}).wasOk());
  device.until([&] { return studio.metronome.isCountingIn(); });
  EXPECT_FALSE(studio.transport.isPlaying());
  studio.stop();
  device.until([&] { return !studio.metronome.isCountingIn(); });
  EXPECT_EQ(studio.transport.position(), 0);
  EXPECT_TRUE(studio.session()->data()->tracks.front().clips.empty());

  ASSERT_TRUE(studio.record({}).wasOk());
  device.until([&] { return studio.transport.position() > 4800; });
  studio.stop();
  EXPECT_EQ(studio.session()->data()->tracks.front().clips.front().position, 0) << "the count-in is not part of the take";
}

TEST(Workstation, TempoAndLoopFollowTheSessionAndItsUndo) {
  TempFolder temp;
  Workstation studio;
  Device device(studio);
  studio.setTempo({90.0, 3, 4});
  studio.setLoop({true, 0, 48000});
  ASSERT_TRUE(studio.create(temp / "Song").wasOk());
  EXPECT_EQ(studio.session()->data()->tempo.bpm, 90.0);
  EXPECT_TRUE(studio.loop().on);

  studio.setTempo({140.0, 4, 4});
  EXPECT_EQ(studio.transport.tempo().bpm, 140.0);
  ASSERT_TRUE(studio.session()->undo());
  EXPECT_EQ(studio.transport.tempo().bpm, 90.0);
  EXPECT_EQ(studio.transport.tempo().beatsPerBar, 3);

  studio.setLoop({true, 0, 4800});
  studio.play();
  device.until([&] { return studio.transport.isPlaying(); });
  for (int i = 0; i < 100; ++i) {
    studio.update();
    EXPECT_LT(studio.transport.position(), 4800);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

TEST(Workstation, RefusesToRecordAtTheWrongRate) {
  TempFolder temp;
  makeSession(temp / "Song", 44100.0);
  Workstation studio;
  studio.prepare(48000, 256);
  ASSERT_TRUE(studio.open(temp / "Song").wasOk());
  EXPECT_TRUE(studio.takeNotice().contains("44100"));
  EXPECT_TRUE(studio.record({}).failed());
  EXPECT_FALSE(studio.transport.isPlaying());
}

TEST(Workstation, TapsTheGuitarAndTheRigInLine) {
  Workstation studio;
  Device device(studio);
  std::array<std::vector<float>, AudioTap::kChannels> got;
  for (auto& c : got) c.resize(8192);
  float* const to[]{got[0].data(), got[1].data(), got[2].data(), got[3].data()};
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  EXPECT_EQ(studio.tap.read(to, 8192), 0) << "off until it is asked for";
  studio.tap.setEnabled(true);
  int have = 0;
  device.until([&] {
    float* const next[]{to[0] + have, to[1] + have, to[2] + have, to[3] + have};
    return (have += studio.tap.read(next, 8192 - have)) == 8192;
  });
  device.stop();
  int wrong = 0;
  for (std::size_t i = Device::kRigLatency; i < 8192; ++i) wrong += got[0][i] != 0.5f * got[2][i - Device::kRigLatency];
  EXPECT_EQ(wrong, 0);
  EXPECT_EQ(device.heapCalls.load(), 0);
}

TEST(Workstation, LooksAtTheOutputOrAtTheInput) {
  Workstation studio;
  Device device(studio);
  studio.microscope.setEnabled(true);
  const auto level = [&] {
    for (int i = 0; i < 4000; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      if (studio.microscope.update() && studio.microscope.reading().rmsDb) return *studio.microscope.reading().rmsDb;
    }
    return 0.0f;
  };
  const float out = level();
  EXPECT_FALSE(studio.isWatchingInput());
  studio.watchInput(true);
  while (studio.microscope.update() && studio.microscope.reading().rmsDb) {}
  EXPECT_NEAR(level() - out, 6.0f, 0.5f) << "the rig halves what comes in";
  device.stop();
  EXPECT_EQ(device.heapCalls.load(), 0);
}

TEST(Workstation, ShowsARecordingAsItGrows) {
  TempFolder temp;
  Workstation studio;
  Device device(studio);
  EXPECT_TRUE(studio.recordingSoFar().tracks.empty());
  ASSERT_TRUE(studio.create(temp / "Song").wasOk());
  studio.setLoop({true, 0, 24000});
  ASSERT_TRUE(studio.record({}).wasOk());
  device.until([&] { return studio.recordingSoFar().passes.size() > 2; });
  const auto now = studio.recordingSoFar();
  ASSERT_EQ(now.tracks.size(), 1u);
  EXPECT_EQ(now.tracks[0].trackId, studio.session()->data()->tracks.front().id);
  EXPECT_TRUE(studio.session()->audioFolder().getChildFile(now.tracks[0].di).existsAsFile());
  EXPECT_TRUE(studio.session()->audioFolder().getChildFile(now.tracks[0].wet).existsAsFile());
  EXPECT_EQ(now.passes[0].length, 24000);
  EXPECT_EQ(now.passes[1].position, 0);
  EXPECT_EQ(now.passes[1].file, now.passes[0].file + 24000);
  EXPECT_EQ(now.passes.back().length, -1);
  studio.stop();
  EXPECT_TRUE(studio.recordingSoFar().passes.empty());
}

TEST(Workstation, AuditionsAnotherVersionAndLeavesTheSessionAlone) {
  TempFolder temp;
  Workstation studio;
  Device device(studio);
  ASSERT_TRUE(studio.create(temp / "Song").wasOk());
  ASSERT_TRUE(studio.record({}).wasOk());
  device.until([&] { return studio.transport.position() > 48000; });
  studio.stop();
  const auto session = studio.session()->data();
  auto muted = std::make_shared<SessionData>(*session);
  muted->tracks[0].mute = true;
  muted->loop = {true, 0, 24000};
  const auto loudest = [&] {
    studio.seek(0);
    studio.play();
    device.until([&] { return studio.transport.isPlaying() && studio.transport.position() > 4800; });
    device.loudest.store(0.0f);
    device.until([&] { return studio.transport.position() > 14400; });
    return device.loudest.load();
  };
  EXPECT_GT(loudest(), 0.3f);  // the live rig alone peaks at 0.25
  studio.audition(muted);
  EXPECT_LT(loudest(), 0.26f) << "the session is still heard";
  EXPECT_EQ(studio.session()->data(), session);
  studio.audition(nullptr);
  EXPECT_GT(loudest(), 0.3f);
  EXPECT_FALSE(studio.session()->data()->loop.on);
}

TEST(Workstation, GoesBackToABackupAndKeepsWhatItReplaced) {
  TempFolder temp;
  Workstation studio;
  ASSERT_TRUE(studio.create(temp / "Song").wasOk());
  ASSERT_TRUE(studio.session()->perform("Track", [](SessionData& d) { return addTrack(d, TrackKind::guitar, "Guitar").isNotEmpty(); }));
  const auto name = [&](const juce::String& now) {
    ASSERT_TRUE(studio.session()->perform("Rename", [&](SessionData& d) {
      d.tracks.front().name = now;
      return true;
    }));
    ASSERT_TRUE(studio.session()->save().wasOk());
  };
  name("First");
  name("Second");
  const auto folder = temp / "Song";
  juce::File first;
  for (const auto& file : Session::backups(folder))
    if (file.loadFileAsString().contains("First")) first = file;
  ASSERT_TRUE(first.existsAsFile());
  name("Third");
  EXPECT_TRUE(studio.open(folder, temp / "none.json").failed());
  ASSERT_TRUE(studio.open(folder, first).wasOk());
  EXPECT_EQ(studio.session()->data()->tracks.front().name, "First");
  ASSERT_TRUE(studio.session()->save().wasOk());
  bool kept = false;
  for (const auto& file : Session::backups(folder)) kept |= file.loadFileAsString().contains("Third");
  EXPECT_TRUE(kept);
}
