#include <thread>

#include "RealtimeGuard.h"
#include "TestSession.h"
#include "studio/recording/Player.h"

using namespace resoniq;

namespace {

constexpr int kEdge = 240;  // 5 ms at 48 kHz

struct Desk {
  TempFolder temp;
  std::unique_ptr<Session> session = makeSession(temp / "s");
  Transport transport;
  Player player;
  int block;
  int heapCalls{0};
  LiveRig* rig{nullptr};
  std::vector<float> left, right;  // everything heard so far

  explicit Desk(int blockSize = 512, int maxBlock = 4096) : block(blockSize) {
    player.prepare(48000, maxBlock);
    session->onChange = [this] { show(); };
  }
  void show() {
    const auto set = player.setSession(session->data(), session->audioFolder());
    EXPECT_TRUE(set.wasOk()) << set.getErrorMessage();
  }
  template <class Edit>
  void edit(Edit&& e) {
    ASSERT_TRUE(session->perform("Edit", [&](SessionData& d) { e(d); return true; }));
  }
  juce::String track(TrackKind kind = TrackKind::audio) {
    juce::String id;
    edit([&](SessionData& d) { id = addTrack(d, kind, "T"); });
    return id;
  }
  template <class Sample>
  juce::String clip(const juce::String& track, std::int64_t position, int frames, Sample&& sample, int channels = 2) {
    const auto name = newId() + ".wav";
    writeAudio(session->audioFolder().getChildFile(name), 48000, channels, frames, sample);
    juce::String id;
    edit([&](SessionData& d) { id = placeFile(d, track, name, position, frames); });
    return id;
  }

  void callback(int n) {
    const auto from = left.size();
    left.resize(from + static_cast<std::size_t>(n));
    right.resize(left.size());
    RealtimeGuard guard;
    transport.process(n, [&](const Segment& s) {
      player.process(s, left.data() + from + s.offset, right.data() + from + s.offset, rig);
    });
    heapCalls += guard.count();
  }
  bool isReady() const { return player.isReady(transport.position()); }
  // Stopped: until playing can start. What was heard before is forgotten.
  void park() {
    for (int i = 0; i < 4000 && !isReady(); ++i) {
      std::this_thread::sleep_for(std::chrono::microseconds(500));
      callback(1);
    }
    EXPECT_TRUE(isReady());
    left.clear();
    right.clear();
  }
  // Faster than real time, but no faster than the disk.
  void run(std::int64_t frames) {
    while (frames > 0) {
      for (int i = 0; i < 40 && player.bufferedSamples() < 24000; ++i) std::this_thread::sleep_for(std::chrono::microseconds(500));
      const int n = static_cast<int>(std::min<std::int64_t>(block, frames));
      callback(n);
      frames -= n;
    }
  }
  void play(std::int64_t frames) {
    park();
    transport.play();
    run(frames);
  }
  // The largest step between neighbouring samples from `from` on.
  float jump(std::size_t from = 0) const {
    float most = 0.0f;
    for (std::size_t i = from + 1; i < left.size(); ++i)
      most = std::max({most, std::abs(left[i] - left[i - 1]), std::abs(right[i] - right[i - 1])});
    return most;
  }
};

float noise(int c, int i) { return noiseAt(i, c); }
// 60 Hz: one sample to the next moves by less than 0.004 at this level.
float hum(int, int i) { return 0.5f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 60.0 * i / 48000.0)); }
constexpr float kHumStep = 0.0040f;
// Over a 5 ms ramp from full level a sample may move by this much more.
constexpr float kGlideStep = kHumStep + 1.2f / kEdge;

}  // namespace

class PlayerBlocks : public testing::TestWithParam<int> {};
INSTANTIATE_TEST_SUITE_P(Sizes, PlayerBlocks, testing::Values(1, 17, 64, 480, 512, 4096));

TEST_P(PlayerBlocks, PlaysAFileBitForBitWithoutTouchingTheHeap) {
  Desk desk(GetParam());
  const auto t = desk.track();
  desk.clip(t, 1000, 30000, noise);
  desk.play(40000);
  EXPECT_EQ(desk.heapCalls, 0);
  EXPECT_EQ(desk.player.missedSamples(), 0);
  int wrong = 0;
  for (int i = 0; i < 40000; ++i) {
    const bool inside = i >= 1000 && i < 31000;
    wrong += !same(desk.left[static_cast<std::size_t>(i)], inside ? noise(0, i - 1000) : 0.0f);
    wrong += !same(desk.right[static_cast<std::size_t>(i)], inside ? noise(1, i - 1000) : 0.0f);
  }
  EXPECT_EQ(wrong, 0);
}

TEST_P(PlayerBlocks, SeeksStopsAndEditsGlideWithoutTouchingTheHeap) {
  Desk desk(GetParam());
  const auto a = desk.track(), b = desk.track(), bus = desk.track(TrackKind::bus);
  const auto clip = desk.clip(a, 0, 200000, hum);
  desk.clip(b, 0, 200000, hum);
  desk.play(3000);
  desk.transport.seek(100123);
  desk.run(3000);
  desk.transport.stop();
  desk.run(1000);
  desk.transport.play();
  desk.run(2000);
  const auto change = [&](auto&& e) {
    desk.edit(e);
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
    desk.run(2000);
  };
  change([&](SessionData& d) { moveClip(d, clip, 77); });
  change([&](SessionData& d) { findTrack(d, a)->levelDb = -12.0; });
  change([&](SessionData& d) { findTrack(d, b)->pan = -1.0; });
  change([&](SessionData& d) { findTrack(d, a)->mute = true; });
  change([&](SessionData& d) { findTrack(d, a)->mute = false; });
  change([&](SessionData& d) { findTrack(d, bus)->levelDb = -20.0; });
  change([&](SessionData& d) { findTrack(d, b)->output = bus; });
  change([&](SessionData& d) { findTrack(d, b)->solo = true; });
  change([&](SessionData& d) { removeTrack(d, b); });
  change([&](SessionData& d) { removeTrack(d, bus); });
  change([&](SessionData& d) { trimClip(d, clip, 77, 120000); });
  change([&](SessionData& d) { d.masterDb = -30.0; });
  change([&](SessionData& d) { removeTrack(d, a); });
  EXPECT_EQ(desk.heapCalls, 0);
  EXPECT_LT(desk.jump(), 2.0f * kGlideStep);  // two tracks move at once
  EXPECT_EQ(desk.left.back(), 0.0f);
}

TEST(Player, MixesTwentyFourStereoTracks) {
  Desk desk;
  std::vector<juce::String> tracks;
  for (int t = 0; t < 24; ++t) {
    tracks.push_back(desk.track());
    desk.clip(tracks.back(), 500 + t, 96000, [t](int c, int i) { return noiseAt(i, 2 * t + c) * 0.05f; });
  }
  desk.play(96000);
  EXPECT_EQ(desk.player.missedSamples(), 0);
  EXPECT_EQ(desk.heapCalls, 0);
  float worst = 0.0f;
  for (int i = 600; i < 96000; i += 7) {
    float expected = 0.0f;
    for (int t = 0; t < 24; ++t) expected += noiseAt(i - 500 - t, 2 * t + 1) * 0.05f;
    worst = std::max(worst, std::abs(expected - desk.right[static_cast<std::size_t>(i)]));
  }
  EXPECT_LT(worst, 1e-6f);
}

TEST(Player, AppliesFadesGainAndTheChosenTake) {
  Desk desk;
  const auto t = desk.track();
  const auto id = desk.clip(t, 1000, 10000, [](int, int) { return 1.0f; }, 1);
  const auto other = newId() + ".wav";
  writeAudio(desk.session->audioFolder().getChildFile(other), 48000, 1, 20000, [](int, int i) { return i < 700 ? 9.0f : 0.5f; });
  desk.edit([&](SessionData& d) {
    setFades(d, id, {1000, FadeCurve::linear}, {2000, FadeCurve::equalPower});
    findClip(d, id).second->gainDb = -6.0;
  });
  desk.play(12000);
  const float gain = juce::Decibels::decibelsToGain(-6.0f);
  EXPECT_EQ(desk.left[1000], 0.0f);
  EXPECT_NEAR(desk.left[1250], 0.25f * gain, 1e-6f);
  EXPECT_NEAR(desk.right[5000], gain, 1e-6f);  // mono is heard on both sides
  EXPECT_NEAR(desk.left[10000], gain * std::sin(0.25f * juce::MathConstants<float>::pi), 1e-6f);
  EXPECT_EQ(desk.left[11000], 0.0f);

  desk.transport.stop();
  desk.edit([&](SessionData& d) {
    Take take;
    take.wet = {other, 700};
    take.length = 10000;
    take.gainDb = 6.0;
    addTake(d, id, take, true);
  });
  desk.run(kEdge * 2);
  desk.transport.seek(5000);
  desk.play(1000);
  EXPECT_NEAR(desk.left[500], 0.5f, 1e-6f);  // +6 on the take and -6 on the clip
}

TEST(Player, CrossfadeOfTheSameTakeIsInvisible) {
  Desk desk;
  const auto t = desk.track();
  const auto id = desk.clip(t, 0, 20000, noise);
  desk.edit([&](SessionData& d) {
    const auto right = splitClip(d, id, 9000);
    EXPECT_TRUE(crossfade(d, id, right, 480, FadeCurve::linear));
  });
  desk.play(20000);
  float worst = 0.0f;
  for (int i = 0; i < 20000; ++i) worst = std::max(worst, std::abs(desk.left[static_cast<std::size_t>(i)] - noise(0, i)));
  EXPECT_LT(worst, 1e-6f);
}

TEST(Player, FollowsAutomation) {
  Desk desk;
  const auto t = desk.track();
  desk.clip(t, 0, 96000, [](int, int) { return 1.0f; });
  desk.edit([&](SessionData& d) {
    setLane(*findTrack(d, t), AutomationLane::kLevel, {{0, 0.0f, false}, {25600, -20.0f, true}, {51200, 0.0f, false}});
    setLane(*findTrack(d, t), AutomationLane::kPan, {{60160, 0.0f, true}, {70400, 1.0f, false}});
  });
  desk.play(96000);
  const auto at = [&](std::size_t i) { return juce::Decibels::gainToDecibels(desk.left[i]); };
  EXPECT_NEAR(at(12800), -10.0f, 0.01f);
  EXPECT_NEAR(at(40000), -20.0f, 0.01f);
  EXPECT_NEAR(at(52000), 0.0f, 0.01f);
  EXPECT_NEAR(desk.left[80000], 0.0f, 1e-6f);
  EXPECT_NEAR(desk.right[80000], std::sqrt(2.0f), 1e-5f);
  EXPECT_LT(desk.jump(1), 0.01f);  // the steps slide
}

TEST(Player, MuteSoloAndBuses) {
  Desk desk;
  const auto a = desk.track(), b = desk.track(), bus = desk.track(TrackKind::bus);
  desk.clip(a, 0, 480000, [](int, int) { return 0.25f; });
  desk.clip(b, 0, 480000, [](int, int) { return 0.5f; });
  desk.edit([&](SessionData& d) { findTrack(d, b)->output = bus; findTrack(d, bus)->levelDb = 6.0; });
  const float doubled = 0.5f * juce::Decibels::decibelsToGain(6.0f);
  desk.play(2000);
  const auto heard = [&](auto&& e) {
    desk.edit(e);
    for (int i = 0; i < 200 && !desk.isReady(); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      desk.run(64);
    }
    desk.run(1000);
    return desk.left.back();
  };
  EXPECT_NEAR(desk.left.back(), 0.25f + doubled, 1e-6f);
  EXPECT_NEAR(heard([&](SessionData& d) { findTrack(d, a)->solo = true; }), 0.25f, 1e-6f);
  EXPECT_NEAR(heard([&](SessionData& d) { findTrack(d, a)->solo = false; findTrack(d, bus)->solo = true; }), doubled, 1e-6f);
  EXPECT_NEAR(heard([&](SessionData& d) { findTrack(d, bus)->solo = false; findTrack(d, b)->solo = true; }), doubled, 1e-6f);
  EXPECT_NEAR(heard([&](SessionData& d) { findTrack(d, b)->mute = true; }), 0.0f, 1e-6f);
  EXPECT_NEAR(heard([&](SessionData& d) { findTrack(d, b)->solo = findTrack(d, b)->mute = false; findTrack(d, bus)->mute = true; }), 0.25f, 1e-6f);
  desk.player.takePeak();
  desk.player.takePeak(b);
  desk.player.takePeak(bus);
  desk.run(512);
  EXPECT_NEAR(desk.player.takePeak().first, 0.25f, 1e-6f);
  EXPECT_NEAR(desk.player.takePeak(b).second, 0.5f, 1e-6f);
  EXPECT_EQ(desk.player.takePeak(bus).first, 0.0f);
}

TEST(Player, ALoopCutToLengthIsSeamlessBitForBit) {
  Desk desk(17);
  const auto t = desk.track();
  desk.clip(t, 5000, 7000, noise);
  desk.edit([](SessionData& d) { d.loop = {true, 5000, 12000}; });
  desk.transport.setLoop(5000, 12000);
  desk.transport.seek(5000);
  desk.play(7000 * 9);
  int wrong = 0;
  for (std::size_t i = 0; i < desk.left.size(); ++i) wrong += !same(desk.left[i], noise(0, static_cast<int>(i) % 7000));
  EXPECT_EQ(wrong, 0);
  EXPECT_EQ(desk.player.missedSamples(), 0);
}

TEST(Player, ALoopInsideAClipDoesNotClick) {
  Desk desk;
  const auto t = desk.track();
  desk.clip(t, 0, 90000, hum);
  desk.edit([](SessionData& d) { d.loop = {true, 10000, 20333}; });
  desk.transport.setLoop(10000, 20333);
  desk.play(80000);
  EXPECT_LT(desk.jump(), kGlideStep);
  EXPECT_EQ(desk.player.missedSamples(), 0);
  EXPECT_NEAR(desk.left[20333 + 1000], hum(0, 11000), 1e-6f);
}

TEST(Player, AnEditElsewhereLeavesASoundingTrackAlone) {
  Desk desk;
  const auto a = desk.track(), b = desk.track();
  desk.clip(a, 0, 90000, noise);
  const auto silent = desk.clip(b, 300000, 1000, noise);
  desk.play(1000);
  for (int i = 0; i < 40; ++i) {
    desk.edit([&](SessionData& d) { moveClip(d, silent, 300000 + i); });
    desk.run(2000);
  }
  int wrong = 0;
  for (std::size_t i = 0; i < desk.left.size(); ++i) wrong += !same(desk.left[i], noise(0, static_cast<int>(i)));
  EXPECT_EQ(wrong, 0);
}

TEST(Player, GuitarTracksCanPlayThroughALiveRigInTime) {
  // Doubles its input and takes 300 samples over it.
  struct Rig : LiveRig {
    std::vector<float> line = std::vector<float>(300, 0.0f);
    std::size_t at{0};
    float parameter{-1.0f};
    void process(int handle, float* l, float* r, int n) noexcept override {
      if (handle != 7) return;
      for (int i = 0; i < n; ++i) {
        std::swap(line[at], l[i]);
        r[i] = l[i] *= 2.0f;
        at = (at + 1) % line.size();
      }
    }
    void setParameter(int handle, float v) noexcept override { if (handle == 3) parameter = v; }
  } rig;
  Desk desk;
  desk.rig = &rig;
  desk.player.rigParameter = [](const juce::String&, const juce::String& target) { return target == "drive" ? 3 : -1; };
  const auto t = desk.track(TrackKind::guitar);
  const auto id = desk.clip(t, 2000, 30000, [](int, int) { return 0.9f; });
  const auto dry = newId() + ".wav";
  writeAudio(desk.session->audioFolder().getChildFile(dry), 48000, 1, 30000, [](int, int i) { return noiseAt(i); });
  desk.edit([&](SessionData& d) {
    findClip(d, id).second->takes[0].di = {dry, 0};
    setLane(*findTrack(d, t), "drive", {{0, 0.0f, false}, {40000, 1.0f, false}});
    setLane(*findTrack(d, t), "unknown", {{0, 0.0f, false}});
  });
  desk.player.setLiveTracks({{t, 7, 300}});
  desk.play(40000);
  int wrong = 0;
  for (int i = 0; i < 40000; ++i)
    wrong += !same(desk.left[static_cast<std::size_t>(i)], i >= 2000 && i < 32000 ? 2.0f * noiseAt(i - 2000) : 0.0f);
  EXPECT_EQ(wrong, 0);
  EXPECT_EQ(desk.heapCalls, 0);
  EXPECT_NEAR(rig.parameter, 1.0f, 0.02f);
}

TEST(Player, SwitchingToTheLiveRigAndBackDoesNotClick) {
  struct Rig : LiveRig {
    void process(int, float*, float*, int) noexcept override {}
  } rig;
  Desk desk;
  desk.rig = &rig;
  const auto t = desk.track(TrackKind::guitar);
  const auto id = desk.clip(t, 0, 96000, hum);
  desk.edit([&](SessionData& d) {
    auto& take = findClip(d, id).second->takes[0];
    take.di = take.wet;
  });
  desk.play(3000);
  for (int i = 0; i < 4; ++i) {
    desk.player.setLiveTracks(i % 2 == 0 ? std::vector<LiveTrack>{{t, 1, 100}} : std::vector<LiveTrack>{});
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
    desk.run(4000);
  }
  EXPECT_LT(desk.jump(), kGlideStep);
  EXPECT_EQ(desk.heapCalls, 0);
}

TEST(Player, ReportsMissingFilesAndPlaysTheRest) {
  Desk desk;
  const auto a = desk.track(), b = desk.track();
  desk.clip(a, 0, 9000, noise);
  desk.edit([&](SessionData& d) { placeFile(d, b, "gone.wav", 0, 9000); });
  desk.play(5000);
  EXPECT_TRUE(desk.player.problems().joinIntoString(" ").contains("gone.wav"));
  EXPECT_EQ(desk.left[4000], noise(0, 4000));
}

TEST(Player, RefusesASessionAtAnotherRate) {
  TempFolder temp;
  const auto session = makeSession(temp / "s", 44100);
  Player player;
  player.prepare(48000, 512);
  EXPECT_TRUE(player.setSession(session->data(), session->audioFolder()).failed());
}
