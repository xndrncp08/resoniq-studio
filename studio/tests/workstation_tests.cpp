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
