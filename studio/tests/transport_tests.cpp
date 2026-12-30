#include <gtest/gtest.h>
#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <cstdlib>
#include <thread>
#include <vector>

#include "RealtimeGuard.h"
#include "studio/Transport.h"

using resoniq::Segment;
using resoniq::Transport;

namespace {
std::vector<Segment> run(Transport& t, int n) {
  std::vector<Segment> out;
  t.process(n, [&](const Segment& s) { out.push_back(s); });
  return out;
}
}  // namespace

// Without this the zero counts in every other test would prove nothing.
TEST(RealtimeGuard, IgnoresOtherThreadsAndSurvivesStartingOne) {
  int seen = -1;
  std::atomic<bool> go{false}, done{false};
  std::thread other([&] {
    while (!go) std::this_thread::yield();
    for (int i = 0; i < 100; ++i) std::free(std::malloc(64));
    done = true;
  });
  {
    RealtimeGuard guard;
    go = true;
    while (!done) std::this_thread::yield();
    seen = guard.count();
  }
  other.join();
  EXPECT_EQ(seen, 0);
}

TEST(RealtimeGuard, SeesNewMallocAndHeapBlock) {
  int afterNew = 0, afterMalloc = 0, afterHeapBlock = 0;
  {
    RealtimeGuard guard;
    auto* volatile p = new int(1);
    delete p;
    afterNew = guard.count();
    void* volatile m = std::malloc(64);
    std::free(m);
    afterMalloc = guard.count();
    juce::HeapBlock<float> block(128);
    float* volatile used = block.getData();  // or the compiler drops the allocation
    used[0] = 1.0f;
    afterHeapBlock = guard.count();
  }
  EXPECT_GT(afterNew, 0);
  EXPECT_GT(afterMalloc, afterNew);
  EXPECT_GT(afterHeapBlock, afterMalloc);
}

TEST(Transport, StoppedHoldsPosition) {
  Transport t;
  const auto s = run(t, 128);
  ASSERT_EQ(s.size(), 1u);
  EXPECT_FALSE(s[0].playing);
  EXPECT_EQ(s[0].length, 128);
  EXPECT_EQ(t.position(), 0);
}

TEST(Transport, PlaysAndReportsTheStartAsAJump) {
  Transport t;
  t.play();
  EXPECT_TRUE(run(t, 100)[0].jumped);
  const auto s = run(t, 100);
  EXPECT_FALSE(s[0].jumped);
  EXPECT_EQ(s[0].position, 100);
  EXPECT_EQ(t.position(), 200);
}

// The view asks for the position while the audio thread is inside a block.
TEST(Transport, ASeekIsNeverSeenToGoBack) {
  Transport t;
  t.seek(24000);
  EXPECT_EQ(t.position(), 24000);
  t.process(64, [&](const Segment& s) {
    EXPECT_EQ(s.position, 24000);
    EXPECT_EQ(t.position(), 24000);
    if (s.offset == 0) t.seek(48000);  // another one, meanwhile, waits for the next block
    EXPECT_EQ(t.position(), 48000);
  });
  EXPECT_EQ(t.position(), 48000);
  EXPECT_EQ(run(t, 64)[0].position, 48000);
}

TEST(Transport, LoopSplitsTheBlockAndWraps) {
  Transport t;
  t.setLoop(50, 150);
  t.play();
  const auto s = run(t, 400);  // 0-150, 50-150, 50-150, 50-100
  ASSERT_EQ(s.size(), 4u);
  EXPECT_EQ(s[0].length, 150);
  EXPECT_EQ(s[1].position, 50);
  EXPECT_TRUE(s[1].jumped);
  EXPECT_EQ(s[1].offset, 150);
  EXPECT_EQ(s[3].length, 50);
  EXPECT_EQ(t.position(), 100);
}

TEST(Transport, WrapOnTheLastSampleIsReportedNextBlock) {
  Transport t;
  t.setLoop(0, 128);
  t.play();
  run(t, 128);
  const auto s = run(t, 64);
  EXPECT_EQ(s[0].position, 0);
  EXPECT_TRUE(s[0].jumped);
}

TEST(Transport, PastTheLoopRunsOn) {
  Transport t;
  t.setLoop(0, 100);
  t.seek(500);
  t.play();
  ASSERT_EQ(run(t, 256).size(), 1u);
  EXPECT_EQ(t.position(), 756);
}

TEST(Transport, StopEndsRecordingAndSeekShowsAtOnce) {
  Transport t;
  t.setRecording(true);
  EXPECT_TRUE(run(t, 10)[0].recording);
  t.stop();
  EXPECT_FALSE(t.isRecording());
  t.seek(4000);
  EXPECT_EQ(t.position(), 4000);
  EXPECT_FALSE(run(t, 10)[0].recording);
}

TEST(Transport, EighthNoteBeatsAreHalfAQuarter) {
  EXPECT_DOUBLE_EQ((resoniq::Tempo{120, 4, 4}).samplesPerBeat(48000), 24000);
  EXPECT_DOUBLE_EQ((resoniq::Tempo{120, 6, 8}).samplesPerBeat(48000), 12000);
}

TEST(Transport, NeverTouchesTheHeap) {
  Transport t;
  t.setLoop(10, 90);
  t.play();
  int segments = 0;
  RealtimeGuard guard;
  for (int i = 0; i < 100; ++i) t.process(256, [&](const Segment&) { ++segments; });
  EXPECT_EQ(guard.count(), 0);
  EXPECT_GT(segments, 100);
}
