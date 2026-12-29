// The parts together, called in the order an application calls them, with the
// audio callback on a thread of its own.
#include <atomic>
#include <thread>

#include "RealtimeGuard.h"
#include "TestSession.h"
#include "studio/recording/Exporter.h"
#include "studio/recording/Player.h"
#include "studio/recording/Reamp.h"
#include "studio/recording/Recorder.h"
#include "studio/recording/SessionCapsule.h"

using namespace resoniq;

namespace {

struct Halver : RigRenderer {
  bool prepare(const juce::var&, double, int, juce::String&) override { return true; }
  int latencySamples() const override { return 0; }
  double tailSeconds() const override { return 0.0; }
  void process(juce::AudioBuffer<float>& b) override { b.applyGain(0.5f); }
};

}  // namespace

TEST(Workflow, OverdubReampExportPackAndReopen) {
  TempFolder temp;
  auto session = makeSession(temp / "Song");
  writeAudio(session->audioFolder().getChildFile("drums.wav"), 48000, 2, 96000, [](int c, int i) { return 0.4f * noiseAt(i, c + 5); });
  juce::String guitar;
  session->perform("Set up", [&](SessionData& d) {
    placeFile(d, addTrack(d, TrackKind::audio, "Drums"), "drums.wav", 0, 96000);
    guitar = addTrack(d, TrackKind::guitar, "Lead");
    return true;
  });
  const auto empty = jsonOf(*session->data());

  Transport transport;
  Player player;
  Recorder recorder;
  transport.prepare(48000);
  player.prepare(48000, 256);
  session->onChange = [&] { EXPECT_TRUE(player.setSession(session->data(), session->audioFolder()).wasOk()); };
  session->onChange();

  // The device: a guitar that plays noise, and what the speakers gave.
  std::atomic<bool> quit{false};
  std::atomic<int> heapCalls{0};
  std::vector<float> heard;
  heard.reserve(1 << 22);
  std::thread device([&] {
    std::vector<float> di(256), wet(256), left(256), right(256);
    for (std::int64_t now = 0; !quit.load(); now += 256) {
      {
        RealtimeGuard guard;
        for (int i = 0; i < 256; ++i) {
          const auto at = static_cast<std::size_t>(i);
          di[at] = 0.3f * noiseAt(now + i);
          wet[at] = 0.9f * noiseAt(now + i);
          left[at] = right[at] = 0.0f;
        }
        const RecordFeed feed{{di.data()}, {wet.data(), wet.data()}};
        transport.process(256, [&](const Segment& s) {
          player.process(s, left.data() + s.offset, right.data() + s.offset);
          recorder.process(s, &feed, 1);
          if (s.playing && heard.size() + static_cast<std::size_t>(s.length) <= heard.capacity())
            heard.insert(heard.end(), left.begin() + s.offset, left.begin() + s.offset + s.length);
        });
        heapCalls += guard.count();
      }
      std::this_thread::sleep_for(std::chrono::microseconds(300));
    }
  });
  const auto until = [&](const std::function<bool()>& done) {
    for (int i = 0; i < 10000 && !done(); ++i) {
      player.update();
      std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
    ASSERT_TRUE(done());
  };

  // Overdub a second of guitar.
  until([&] { return player.isReady(transport.position()); });
  RecordOptions options;
  options.tracks = {{guitar, 1, 2, 0, "the rig"}};
  ASSERT_TRUE(recorder.start(*session, options).wasOk());
  transport.setRecording(true);
  until([&] { return transport.position() >= 48000; });
  transport.stop();
  juce::StringArray clips;
  ASSERT_TRUE(recorder.finish(*session, &clips).wasOk());
  ASSERT_EQ(clips.size(), 1);

  // Reamp it, on another thread as an application would.
  Reamped reamped;
  std::thread([&, data = session->data()] {
    Halver rig;
    reamped = reampClip(*data, session->audioFolder(), clips[0], {"Half", "half"}, rig);
  }).join();
  ASSERT_TRUE(reamped.result.wasOk()) << reamped.result.getErrorMessage();
  ASSERT_TRUE(session->perform("Reamp", [&](SessionData& d) { return addReamped(d, clips[0], reamped); }));
  EXPECT_EQ(findClip(*session->data(), clips[0]).second->takes.size(), 2u);

  // Play it all from the top.
  transport.seek(0);
  until([&] { return player.isReady(0); });
  until([&] { return transport.position() == 0; });
  const auto playedFrom = heard.size();  // the device adds nothing while stopped
  transport.play();
  until([&] { return transport.position() >= 40000; });
  transport.stop();
  quit.store(true);
  device.join();
  EXPECT_EQ(heapCalls.load(), 0);
  EXPECT_EQ(player.missedSamples(), 0);

  ExportSettings settings;
  settings.bits = 32;
  ExportReport report;
  ASSERT_TRUE(exportMix(*session->data(), session->audioFolder(), settings, temp / "one.wav", report).wasOk());
  const auto mix = readAudio(temp / "one.wav");
  int wrong = 0;
  for (int i = 0; i < 40000; ++i) wrong += !same(heard[playedFrom + static_cast<std::size_t>(i)], mix.getSample(0, i));
  EXPECT_EQ(wrong, 0);
  EXPECT_FALSE(same(mix.getSample(0, 30000), 0.4f * noiseAt(30000, 5)));  // there is guitar on top of the drums

  // Send it to someone, who hears the same.
  ASSERT_TRUE(session->save().wasOk());
  CapsuleReport capsule;
  ASSERT_TRUE(exportCapsule(*session->data(), session->audioFolder(), {}, temp / "Song.capsule", capsule).wasOk());
  ASSERT_TRUE(importCapsule(temp / "Song.capsule", temp / "Theirs", capsule).wasOk());
  std::unique_ptr<Session> theirs;
  ASSERT_TRUE(Session::open(temp / "Theirs", theirs).wasOk());
  ASSERT_TRUE(exportMix(*theirs->data(), theirs->audioFolder(), settings, temp / "two.wav", report).wasOk());
  EXPECT_TRUE((temp / "one.wav").hasIdenticalContentTo(temp / "two.wav"));

  // And back to where it began.
  session->onChange = nullptr;
  while (session->undoName() != "Set up") ASSERT_TRUE(session->undo());
  EXPECT_EQ(jsonOf(*session->data()), empty);
}
