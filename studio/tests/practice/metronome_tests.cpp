#include "PracticeTest.h"
#include "studio/practice/Metronome.h"
#include "studio/practice/TapTempo.h"

using namespace practice_test;
using resoniq::Metronome;
using resoniq::Segment;
using resoniq::TapTempo;
using resoniq::Tempo;
using resoniq::Transport;

namespace {
constexpr double kRate = 48000.0;

struct Rig {
  Transport transport;
  Metronome metronome;
  Rig() {
    transport.prepare(kRate);
    metronome.prepare(kRate, 4096);
  }
  Audio run(int total, int block, const std::vector<Event>& events = {}) {
    return host(total, block, events, [this](int n, float* const* out) {
      metronome.drive(transport, n, [&](const Segment& s) { metronome.process(s, out, 2); });
    });
  }
};
}  // namespace

TEST(Metronome, ClicksLandOnTheExactSample) {
  Rig rig;
  rig.metronome.setOn(true);
  rig.transport.setTempo({133.7, 4, 4});  // a beat is not a whole number of samples
  rig.transport.play();
  const auto found = onsets(rig.run(48000 * 20, 480).left, 2000);
  ASSERT_GT(found.size(), 40u);
  for (size_t n = 0; n < found.size(); ++n)
    EXPECT_EQ(found[n], std::llround(static_cast<double>(n) * kRate * 60.0 / 133.7)) << n;
}

TEST(Metronome, BlockSizeChangesNothingAndTheHeapStaysIdle) {
  std::vector<float> first;
  for (int block : kBlocks) {
    Rig rig;
    rig.metronome.setOn(true);
    rig.metronome.setFreeRun(true);
    rig.metronome.setSubdivision(Metronome::Subdivision::triplets);
    rig.transport.setTempo({171.3, 7, 8});
    rig.transport.setLoop(30000, 77777);
    const auto audio = rig.run(200000, block, {{20001, [&] { rig.metronome.startWithCountIn(false); }},
                                               {150000, [&] { rig.transport.seek(1234); }},
                                               {160007, [&] { rig.transport.stop(); }}});
    EXPECT_EQ(audio.heapCalls, 0) << block;
    EXPECT_GT(peak(audio.left), 0.1f);
    EXPECT_EQ(audio.left, audio.right);
    if (first.empty()) first = audio.left;
    EXPECT_EQ(audio.left, first) << block;
  }
}

TEST(Metronome, SubdivisionsSplitTheBeat) {
  Rig rig;
  rig.metronome.setOn(true);
  rig.metronome.setSubdivision(Metronome::Subdivision::triplets);
  rig.transport.setTempo({60, 4, 4});
  rig.transport.play();
  const auto audio = rig.run(96000, 512).left;
  EXPECT_EQ(onsets(audio, 2000), (std::vector<int>{0, 16000, 32000, 48000, 64000, 80000}));
  // Accent, then subdivision, then beat: each a different size.
  EXPECT_GT(peak(audio, 0, 4000), peak(audio, 48000, 52000));
  EXPECT_GT(peak(audio, 48000, 52000), peak(audio, 16000, 20000));
}

TEST(Metronome, AccentPatternIsPerBeat) {
  Rig rig;
  rig.metronome.setOn(true);
  rig.transport.setTempo({120, 3, 4});
  rig.metronome.setAccent(0, Metronome::Accent::off);
  rig.metronome.setAccent(2, Metronome::Accent::accent);
  EXPECT_EQ(rig.metronome.accent(0), Metronome::Accent::off);
  EXPECT_EQ(rig.metronome.accent(1), Metronome::Accent::beat);
  rig.transport.play();
  const auto audio = rig.run(72000 * 2, 512).left;
  EXPECT_EQ(onsets(audio, 2000), (std::vector<int>{24000, 48000, 96000, 120000}));
  EXPECT_GT(peak(audio, 48000, 60000), peak(audio, 24000, 36000));
}

TEST(Metronome, SilentWhenOffOrWhenStoppedWithoutFreeRun) {
  Rig rig;
  rig.transport.play();
  EXPECT_EQ(peak(rig.run(48000, 512).left), 0.0f);
  rig.transport.stop();
  rig.metronome.setOn(true);
  EXPECT_EQ(peak(rig.run(48000, 512).left), 0.0f);
  EXPECT_EQ(rig.metronome.currentBeat(), -1);
}

TEST(Metronome, FreeRunKeepsItsPlaceInTheBeatWhenTheTempoChanges) {
  Rig rig;
  rig.metronome.setOn(true);
  rig.metronome.setFreeRun(true);
  rig.transport.setTempo({120, 4, 4});  // beats of 24000
  const auto audio = rig.run(120000, 64, {{36000, [&] { rig.transport.setTempo({60, 4, 4}); }}}).left;
  // Half of the second beat was left, which now lasts 24000 samples.
  EXPECT_EQ(onsets(audio, 2000), (std::vector<int>{0, 24000, 60000, 108000}));
}

TEST(Metronome, CountInStartsTheTransportOnTheExactSample) {
  for (int block : kBlocks) {
    Rig rig;
    rig.transport.setTempo({120, 4, 4});
    rig.metronome.setCountInBars(2);
    rig.metronome.startWithCountIn(true);
    int started = -1, done = 0, lengths = 0;
    Audio audio = host(250000, block, {}, [&](int n, float* const* out) {
      rig.metronome.drive(rig.transport, n, [&](const Segment& s) {
        if (s.playing && started < 0) {
          started = done + s.offset;
          EXPECT_EQ(s.position, 0);
          EXPECT_TRUE(s.jumped);
          EXPECT_TRUE(s.recording);
        }
        lengths += s.length;
        rig.metronome.process(s, out, 2);
      });
      done += n;
    });
    EXPECT_EQ(started, 192001) << block;  // two bars and the spare sample
    EXPECT_EQ(lengths, 250000);
    // The metronome itself is off: eight clicks and no more.
    std::vector<int> expected;
    for (int beat = 0; beat < 8; ++beat) expected.push_back(1 + beat * 24000);
    EXPECT_EQ(onsets(audio.left, 2000), expected) << block;
    EXPECT_FALSE(rig.metronome.isCountingIn());
  }
}

TEST(Metronome, CountInCanBeCancelledAndCountsBeatsDown) {
  Rig rig;
  rig.transport.setTempo({120, 4, 4});
  rig.metronome.startWithCountIn(false);
  rig.run(100, 100);
  EXPECT_EQ(rig.metronome.countInBeatsLeft(), 4);
  rig.run(24000, 100);
  EXPECT_EQ(rig.metronome.countInBeatsLeft(), 3);
  rig.metronome.cancelCountIn();
  rig.run(200000, 512);
  EXPECT_FALSE(rig.metronome.isCountingIn());
  EXPECT_FALSE(rig.transport.isPlaying());
}

TEST(Metronome, NoCountInBarsStartsAtOnce) {
  Rig rig;
  rig.metronome.setCountInBars(0);
  rig.metronome.startWithCountIn(false);
  rig.run(256, 256);
  EXPECT_EQ(rig.transport.position(), 256);
}

TEST(TapTempo, FindsTheTempoOfUnevenTaps) {
  TapTempo tap;
  EXPECT_EQ(tap.tap(10.0), 0.0);
  EXPECT_NEAR(tap.tap(10.5), 120.0, 0.01);
  for (double t : {11.008, 11.495, 12.003, 12.498}) tap.tap(t);
  EXPECT_NEAR(tap.tap(13.0), 120.0, 1.0);
}

TEST(TapTempo, IgnoresAMissedTapAndABounce) {
  TapTempo tap;
  for (double t : {0.0, 0.5, 1.0, 1.02, 1.5}) tap.tap(t);
  EXPECT_NEAR(tap.tap(2.5), 120.0, 0.5);  // the tap at 2.0 never came
  EXPECT_NEAR(tap.tap(3.0), 120.0, 0.5);
}

TEST(TapTempo, FollowsANewTempoAndStartsAgainAfterAPause) {
  TapTempo tap;
  double t = 0.0, bpm = 0.0;
  for (int i = 0; i < 8; ++i) tap.tap(t += 0.5);
  for (int i = 0; i < 6; ++i) bpm = tap.tap(t += 0.4);
  EXPECT_NEAR(bpm, 150.0, 0.1);
  EXPECT_EQ(tap.tap(t += 5.0), 0.0);
  EXPECT_NEAR(tap.tap(t += 1.0), 60.0, 0.1);
}
