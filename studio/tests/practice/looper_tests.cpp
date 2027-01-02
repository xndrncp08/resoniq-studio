#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>
#include <thread>

#include "PracticeTest.h"
#include "studio/practice/Looper.h"

using namespace practice_test;
using resoniq::Looper;
using resoniq::Segment;
using resoniq::Transport;
using State = Looper::State;

namespace {
constexpr double kRate = 48000.0;
constexpr int kFade = 240;  // 5 ms

// Something that never repeats, so any misplaced sample shows.
float noiseAt(int i) {
  auto x = static_cast<std::uint32_t>(i) * 2654435761u;
  x ^= x >> 15;
  x *= 2246822519u;
  x ^= x >> 13;
  return static_cast<float>(x % 20001) / 20000.0f - 0.5f;
}
float sineAt(int i) { return 0.5f * std::sin(static_cast<float>(std::fmod(i * 220.0 / kRate, 1.0) * 6.283185307179586)); }
constexpr float kSineSlope = 0.0144f;

struct Rig {
  Transport transport;
  std::unique_ptr<Looper> looper = std::make_unique<Looper>();
  std::function<float(int)> input = noiseAt;
  int done{0};
  explicit Rig(double seconds = 20.0) {
    transport.prepare(kRate);
    looper->prepare(kRate, 4096, seconds);
  }
  Audio run(int total, int block = 512, std::vector<Event> events = {}) {
    std::vector<float> in(static_cast<size_t>(total));
    for (int i = 0; i < total; ++i) in[static_cast<size_t>(i)] = input(done + i);
    int at = 0;
    auto audio = host(total, block, events, [&](int n, float* const* out) {
      const float* inputs[1] = {in.data() + at};
      transport.process(n, [&](const Segment& s) { looper->process(s, inputs, 1, out, 2); });
      at += n;
    });
    done += total;
    return audio;
  }
  void expectState(int track, State s) const { EXPECT_EQ(static_cast<int>(looper->state(track)), static_cast<int>(s)) << "track " << track; }
};

// Largest difference to what should be there, leaving out the fades.
template <typename Expected>
float error(const std::vector<float>& x, int from, int to, Expected expected) {
  float worst = 0.0f;
  for (int i = from; i < to; ++i) worst = std::max(worst, std::abs(x[static_cast<size_t>(i)] - expected(i)));
  return worst;
}

std::vector<float> readWav(const juce::File& file) {
  juce::WavAudioFormat wav;
  std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
  if (reader == nullptr) return {};
  juce::AudioBuffer<float> buffer(2, static_cast<int>(reader->lengthInSamples));
  reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
  return {buffer.getReadPointer(0), buffer.getReadPointer(0) + buffer.getNumSamples()};
}
}  // namespace

TEST(Looper, PlaysBackExactlyWhatWasRecorded) {
  Rig rig;
  const auto audio = rig.run(150000, 512, {{1000, [&] { rig.looper->record(0); }}, {31000, [&] { rig.looper->play(0); }}});
  rig.expectState(0, State::playing);
  EXPECT_EQ(rig.looper->length(0), 30000);
  EXPECT_EQ(peak(audio.left, 0, 31000), 0.0f);
  EXPECT_EQ(audio.left, audio.right);
  for (int round = 0; round < 3; ++round) {
    const int start = 31000 + round * 30000;
    EXPECT_EQ(error(audio.left, start + kFade, start + 30000 - kFade, [&](int i) { return noiseAt(1000 + i - start); }), 0.0f) << round;
  }
}

TEST(Looper, TheSeamIsSmooth) {
  Rig rig;
  rig.input = sineAt;
  // 137.7 periods: a hard cut would jump by nearly the whole wave.
  const auto audio = rig.run(200000, 512, {{1000, [&] { rig.looper->record(0); }}, {31050, [&] { rig.looper->play(0); }}});
  EXPECT_GT(peak(audio.left, 40000), 0.45f);
  EXPECT_LT(steepest(audio.left), 1.6f * kSineSlope);
}

TEST(Looper, BlockSizeChangesNothingAndTheHeapStaysIdle) {
  std::vector<float> first;
  for (int block : kBlocks) {
    Rig rig;
    auto& l = *rig.looper;
    l.setBarQuantise(true);
    rig.transport.setTempo({203.7, 3, 4});
    rig.transport.play();
    const auto audio = rig.run(700000, block, {
        {500, [&] { l.record(0); }}, {90001, [&] { l.overdub(0); }}, {170003, [&] { l.play(0); l.record(1); }},
        {250000, [&] { l.undo(0); l.stop(1); }}, {300001, [&] { l.redo(0); l.setReverse(1, true); l.play(1); }},
        {350007, [&] { l.setHalfSpeed(0, true); l.setPan(0, -0.7f); l.setLevel(1, 0.4f); }},
        {400000, [&] { rig.transport.seek(1234); }}, {440000, [&] { rig.transport.setLoop(20000, 100000); }},
        {500000, [&] { l.clear(1); l.record(1); }}, {560000, [&] { rig.transport.stop(); l.play(1); }},
        {650000, [&] { l.stop(0); l.clear(1); }}});
    EXPECT_EQ(audio.heapCalls, 0) << block;
    EXPECT_GT(peak(audio.left, 100000), 0.3f);
    if (first.empty()) first = audio.left;
    EXPECT_EQ(audio.left, first) << block;
  }
}

TEST(Looper, UndoAndRedoGoBackAndForthOverAWholeOverdub) {
  Rig rig;
  auto& l = *rig.looper;
  constexpr int L = 20000;
  rig.run(L, 512, {{0, [&] { l.record(0); }}});
  l.play(0);
  rig.run(L);  // ends exactly at the start of the loop
  l.overdub(0);
  rig.run(2 * L + 5000);  // two passes and a quarter
  l.play(0);
  EXPECT_TRUE(l.canUndo(0));
  auto audio = rig.run(2 * L - 5000);
  const auto base = [](int i) { return noiseAt(i % L); };
  const auto once = [&](int i) { return base(i) + noiseAt(2 * L + i % L) + noiseAt(3 * L + i % L); };
  // The third pass covered the first quarter of the loop.
  EXPECT_LT(error(audio.left, kFade, L - 5000 - kFade, [&](int i) { return once(i + 5000); }), 1.0e-6f);
  EXPECT_LT(error(audio.left, L - 5000 + kFade, L - kFade, [&](int i) { return once(i + 5000) + noiseAt(4 * L + (i + 5000) % L); }), 1.0e-6f);

  l.undo(0);
  audio = rig.run(L);
  EXPECT_EQ(error(audio.left, kFade, L - kFade, base), 0.0f);
  EXPECT_FALSE(l.canUndo(0));
  EXPECT_TRUE(l.canRedo(0));
  l.redo(0);
  audio = rig.run(L);
  EXPECT_LT(error(audio.left, 5000 + kFade, L - kFade, once), 1.0e-6f);

  // A new overdub after an undo builds on what is heard and ends the redo.
  l.undo(0);
  l.overdub(0);
  rig.run(L);
  l.play(0);
  rig.run(L);
  EXPECT_FALSE(l.canRedo(0));
  const int layer = rig.done - 2 * L;
  audio = rig.run(L);
  EXPECT_LT(error(audio.left, 3 * kFade, L - kFade, [&](int i) { return base(i) + noiseAt(layer + i); }), 1.0e-6f);
}

TEST(Looper, LaterLoopsStartWithTheFirstAndLastWholeTimes) {
  Rig rig;
  auto& l = *rig.looper;
  constexpr int L = 24000;
  rig.run(L, 512, {{0, [&] { l.record(0); }}});
  l.play(0);
  rig.run(5000);
  l.record(3);
  rig.run(100);
  rig.expectState(3, State::waiting);
  rig.run(L - 5100 + 2 * L - 700);  // a little short of two loops
  rig.expectState(3, State::recording);
  l.play(3);
  rig.run(700);
  rig.expectState(3, State::playing);
  EXPECT_EQ(l.length(3), 2 * L);
  l.stop(0);
  rig.run(1000);
  const auto audio = rig.run(2 * L);
  EXPECT_EQ(error(audio.left, 0, 2 * L - 1000 - kFade, [&](int i) { return noiseAt(2 * L + 1000 + i); }), 0.0f);
}

TEST(Looper, ALateButtonIsForgiven) {
  Rig rig;
  auto& l = *rig.looper;
  l.setBarQuantise(true);
  rig.transport.setTempo({240, 4, 4});  // bars of 48000
  l.record(0);
  rig.run(2 * 48000 + 3000);
  l.play(0);
  const auto audio = rig.run(48000);
  EXPECT_EQ(l.length(0), 96000);
  EXPECT_EQ(error(audio.left, kFade, 48000, [](int i) { return noiseAt(3000 + i); }), 0.0f);
}

TEST(Looper, BarLoopsStayOnTheTimeline) {
  Rig rig;
  auto& l = *rig.looper;
  rig.transport.setTempo({241.3, 4, 4});  // 47741.4 samples a bar
  const double bar = 48000.0 * 60.0 / 241.3 * 4.0;
  l.setBarQuantise(true);
  rig.transport.play();
  rig.run(20000);
  l.record(0);
  rig.run(1000);
  rig.expectState(0, State::waiting);
  rig.run(static_cast<int>(std::llround(3 * bar)) - 21000 - 100);
  l.play(0);
  rig.run(200);
  const auto start = std::llround(bar);
  EXPECT_EQ(l.length(0), std::llround(2 * bar));
  // A hundred bars on, every bar still begins where the beat is.
  rig.run(static_cast<int>(std::llround(101 * bar)) - rig.done, 4096);
  auto audio = rig.run(40000);
  EXPECT_EQ(error(audio.left, kFade, 40000, [&](int i) { return noiseAt(static_cast<int>(start) + i); }), 0.0f);
  // And after a seek to the second bar of the loop.
  rig.transport.seek(std::llround(8 * bar) + 10000);
  audio = rig.run(30000);
  EXPECT_EQ(error(audio.left, kFade, 30000, [&](int i) { return noiseAt(static_cast<int>(start + std::llround(bar)) + 10000 + i); }), 0.0f);
}

TEST(Looper, ReverseAndHalfSpeed) {
  Rig rig;
  auto& l = *rig.looper;
  constexpr int L = 24000;
  rig.run(L, 512, {{0, [&] { l.record(0); }}});
  l.setReverse(0, true);
  l.play(0);
  auto audio = rig.run(L);
  EXPECT_EQ(error(audio.left, kFade, L, [](int i) { return noiseAt(L - 1 - i); }), 0.0f);
  // Playing layers onto a reversed loop: they are heard as they were played.
  l.overdub(0);
  rig.run(L);
  l.play(0);
  audio = rig.run(L);
  EXPECT_LT(error(audio.left, kFade, L, [](int i) { return noiseAt(L - 1 - i) + noiseAt(2 * L + i); }), 1.0e-6f);

  l.setReverse(0, false);
  l.undo(0);
  l.setHalfSpeed(0, true);
  rig.run(L);  // four loops since the start: a slow one begins here
  audio = rig.run(2 * L);
  float worst = 0.0f;
  for (int i = 0; i < L - kFade; ++i) worst = std::max(worst, std::abs(audio.left[static_cast<size_t>(2 * i)] - noiseAt(i)));
  EXPECT_EQ(worst, 0.0f);
  EXPECT_TRUE(l.overdub(0));  // politely ignored
  rig.run(1000);
  rig.expectState(0, State::playing);
}

TEST(Looper, NothingClicks) {
  Rig rig;
  auto& l = *rig.looper;
  rig.input = sineAt;
  rig.transport.setTempo({240, 4, 4});
  l.setBarQuantise(true);
  rig.transport.play();
  l.record(0);
  rig.run(48000);
  l.play(0);
  std::vector<Event> events;
  int at = 7000;
  for (std::function<void()> action : std::vector<std::function<void()>>{
           [&] { l.stop(0); }, [&] { l.play(0); }, [&] { l.setReverse(0, true); }, [&] { l.setHalfSpeed(0, true); },
           [&] { l.setHalfSpeed(0, false); }, [&] { l.setReverse(0, false); }, [&] { rig.transport.seek(77777); },
           [&] { rig.transport.stop(); }, [&] { rig.transport.seek(5021); }, [&] { rig.transport.play(); },
           [&] { l.setLevel(0, 0.3f); }, [&] { l.setPan(0, 0.5f); }, [&] { l.setLevel(0, 1.0f); },
           [&] { rig.input = [](int) { return 0.0f; }; }, [&] { l.overdub(0); }, [&] { l.play(0); }, [&] { l.undo(0); },
           [&] { l.redo(0); l.undo(0); }, [&] { l.stop(0); l.play(0); }, [&] { l.clear(0); }})
    events.push_back({at += 7013, action});
  const auto audio = rig.run(170000, 64, events);
  EXPECT_GT(peak(audio.left), 0.45f);
  EXPECT_LT(steepest(audio.left), 2.2f * kSineSlope);
  EXPECT_LT(steepest(audio.right), 2.2f * kSineSlope);
  rig.expectState(0, State::empty);
}

TEST(Looper, OverdubbedPunchesDoNotClick) {
  Rig rig;
  auto& l = *rig.looper;
  rig.input = [](int i) { return i < 48000 ? 0.0f : sineAt(i); };
  l.record(0);
  rig.run(48000);
  l.play(0);
  rig.run(10000);
  l.overdub(0);
  rig.run(15011);
  l.play(0);
  rig.run(48000);
  const auto audio = rig.run(96000);
  EXPECT_GT(peak(audio.left), 0.45f);
  EXPECT_LT(steepest(audio.left), 1.6f * kSineSlope);
}

TEST(Looper, RunningOutOfSpaceEndsTheRecordingCleanly) {
  Rig rig(1.0);
  auto& l = *rig.looper;
  rig.input = sineAt;
  EXPECT_NEAR(l.secondsFree(), 1.0, 0.03);
  l.record(0);
  rig.run(100000);
  rig.expectState(0, State::playing);
  EXPECT_TRUE(l.ranOutOfSpace());
  EXPECT_GE(l.length(0), 48000);
  EXPECT_LT(l.length(0), 50000);
  EXPECT_LT(l.secondsFree(), 0.03);
  EXPECT_LT(steepest(rig.run(100000).left), 1.6f * kSineSlope);
  l.overdub(0);  // no room for a layer
  rig.run(10000);
  rig.expectState(0, State::playing);
  EXPECT_FALSE(l.canUndo(0));
  l.clear(0);
  rig.run(1000);
  EXPECT_NEAR(l.secondsFree(), 1.0, 0.03);
}

TEST(Looper, ASecondLoopCutShortStillFitsTheFirst) {
  Rig rig(1.0);
  auto& l = *rig.looper;
  rig.input = sineAt;
  l.record(0);
  rig.run(30000);
  l.play(0);
  l.record(1);
  rig.run(60000);
  rig.expectState(1, State::playing);
  EXPECT_TRUE(l.ranOutOfSpace());
  EXPECT_EQ(l.length(1), 30000);
  l.stop(0);
  rig.run(1000);
  const auto audio = rig.run(60000);
  EXPECT_GT(peak(audio.left), 0.45f);
  EXPECT_LT(steepest(audio.left), 1.6f * kSineSlope);
}

TEST(Looper, AnOverdubThatRunsOutFadesAndCanBeUndone) {
  Rig rig(1.0);
  auto& l = *rig.looper;
  rig.input = sineAt;
  l.record(0);
  rig.run(30000);
  l.play(0);
  rig.input = [](int i) { return 0.4f * sineAt(i); };
  l.overdub(0);
  rig.run(40000);
  rig.expectState(0, State::playing);
  EXPECT_TRUE(l.ranOutOfSpace());
  EXPECT_TRUE(l.canUndo(0));
  EXPECT_LT(steepest(rig.run(60000).left), 2.2f * kSineSlope);
  l.undo(0);
  rig.run(1000);
  EXPECT_NEAR(peak(rig.run(30000).left), 0.5f, 0.01f);
}

TEST(Looper, ClearingTheFirstLoopLeavesAnotherRecordingInOrder) {
  Rig rig;
  auto& l = *rig.looper;
  l.record(0);
  rig.run(20000);
  l.play(0);
  l.record(1);
  rig.run(25000);
  l.clear(0);
  rig.run(1000);
  l.play(1);
  rig.run(20000);
  EXPECT_EQ(l.length(1), 20000);
  // Cleared and recorded again in the same breath.
  l.clear(1);
  l.record(1);
  rig.run(1000);
  rig.expectState(1, State::recording);
  l.clear(1);
  rig.run(100);
  l.record(0);
  rig.run(12345);
  l.play(0);
  rig.run(100);
  EXPECT_EQ(l.length(0), 12345);  // nothing is left of the old length
}

TEST(Looper, ExportsWhatIsHeard) {
  Rig rig;
  auto& l = *rig.looper;
  const juce::TemporaryFile one(".wav"), mix(".wav");
  EXPECT_TRUE(l.exportTrack(0, one.getFile()).failed());
  EXPECT_TRUE(l.exportTrack(-1, one.getFile()).failed());
  EXPECT_TRUE(l.exportMix(mix.getFile()).failed());
  l.record(0);
  rig.run(12000);
  EXPECT_TRUE(l.exportTrack(0, one.getFile()).failed());  // still recording
  l.play(0);
  l.record(1);
  rig.run(24000);
  l.play(1);
  l.setLevel(1, 0.5f);
  rig.run(500);
  EXPECT_FALSE(one.getFile().existsAsFile());
  ASSERT_TRUE(l.exportTrack(0, one.getFile()).wasOk());
  ASSERT_TRUE(l.exportMix(mix.getFile()).wasOk());
  const auto track = readWav(one.getFile()), all = readWav(mix.getFile());
  ASSERT_EQ(track.size(), 12000u);
  EXPECT_EQ(error(track, 0, 12000 - kFade, noiseAt), 0.0f);
  ASSERT_EQ(all.size(), 24000u);
  EXPECT_LT(error(all, 12000, 24000 - kFade, [](int i) { return noiseAt(i - 12000) + 0.5f * noiseAt(12000 + i); }), 1.0e-6f);
  EXPECT_TRUE(l.exportTrack(0, juce::File("/no/such/folder/loop.wav")).failed());
}

TEST(Looper, NoticesThatALoopChangedDuringAnExport) {
  Rig rig(60.0);
  auto& l = *rig.looper;
  l.record(0);
  rig.run(48000 * 40, 4096);
  l.play(0);
  rig.run(512);
  const juce::TemporaryFile file(".wav");
  juce::Result result = juce::Result::ok();
  std::atomic<bool> finished{false};
  std::thread exporter([&] { result = l.exportTrack(0, file.getFile()); finished = true; });
  std::vector<int> ends{48000 * 40};  // of every recording there has been
  for (int changes = 0; !finished && changes < 100000; ++changes) {
    l.clear(0);
    l.record(0);
    rig.run(1024);
    ends.push_back(rig.done);
    l.play(0);
    rig.run(1024);
  }
  exporter.join();
  // Either it is one whole loop, the first or a later one if the thread began
  // late, or it says that it is not. Never half of each.
  if (result.wasOk()) {
    const auto track = readWav(file.getFile());
    const auto size = static_cast<int>(track.size());
    ASSERT_GT(size, 2 * kFade);
    EXPECT_TRUE(std::any_of(ends.begin(), ends.end(), [&](int end) {
      return error(track, 0, size - kFade, [&](int i) { return noiseAt(end - size + i); }) == 0.0f;
    })) << size;
  } else {
    EXPECT_FALSE(file.getFile().existsAsFile());
  }
}

TEST(Looper, NeverLetsBadInputIn) {
  Rig rig;
  auto& l = *rig.looper;
  rig.input = [](int i) { return i % 7 == 0 ? std::nanf("") : i % 11 == 0 ? INFINITY : 0.1f; };
  l.record(0);
  rig.run(10000);
  l.overdub(0);
  rig.run(20000);
  EXPECT_TRUE(allFinite(rig.run(20000).left));
}

TEST(Looper, TakesCommandsFromSeveralThreadsAndSaysWhenItIsFull) {
  Rig rig;
  auto& l = *rig.looper;
  std::atomic<int> accepted{0};
  std::vector<std::thread> threads;
  for (int i = 0; i < 4; ++i)
    threads.emplace_back([&, i] {
      for (int n = 0; n < 30; ++n) accepted += l.stop(i) ? 1 : 0;
    });
  for (auto& t : threads) t.join();
  EXPECT_EQ(accepted, 64);
  EXPECT_FALSE(l.record(0));
  rig.run(1);
  EXPECT_TRUE(l.record(0));
  EXPECT_FALSE(l.record(8));
}

TEST(Looper, ReportsItsMemory) {
  Looper looper;
  looper.prepare(48000, 512);
  const auto megabytes = static_cast<double>(looper.memoryBytes()) / 1.0e6;
  std::printf("Looper default memory: %.1f MB for %.0f s\n", megabytes, looper.secondsFree());
  EXPECT_NEAR(megabytes, 240 * 48000 * 8 / 1.0e6, 2.0);
}
