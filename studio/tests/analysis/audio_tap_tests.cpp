#include <gtest/gtest.h>

#include "RealtimeGuard.h"
#include "Signals.h"
#include "studio/analysis/AudioTap.h"
#include "studio/analysis/PhaseAlign.h"

using namespace signals;
using resoniq::AudioTap;

namespace {
struct Out {
  std::array<Samples, AudioTap::kChannels> data;
  explicit Out(std::size_t n) { data.fill(Samples(n, -9.0f)); }
  std::array<float*, AudioTap::kChannels> pointers(std::size_t at = 0) {
    return {data[0].data() + at, data[1].data() + at, data[2].data() + at, data[3].data() + at};
  }
};
}  // namespace

TEST(AudioTap, KeepsBothPointsInStepAroundTheRing) {
  Samples ramp(20000);
  for (std::size_t i = 0; i < ramp.size(); ++i) ramp[i] = static_cast<float>(i);
  for (const int block : kBlocks) {
    AudioTap tap;
    tap.prepare(5000);
    tap.setEnabled(true);
    Out out(ramp.size());
    std::size_t got = 0;
    int heap = 0;
    for (std::size_t i = 0; i + static_cast<std::size_t>(block) <= ramp.size(); i += static_cast<std::size_t>(block)) {
      const float* here[]{ramp.data() + i};
      {
        RealtimeGuard guard;
        tap.pushReference(here, 1, block);
        tap.push(here, 1, block);
        heap += guard.count();
      }
      got += static_cast<std::size_t>(tap.read(out.pointers(got).data(), 4999));
    }
    EXPECT_EQ(heap, 0) << block;
    EXPECT_GT(got, 15000u);
    EXPECT_TRUE(tap.hasReference());
    EXPECT_EQ(tap.dropped(), 0);
    for (const auto& channel : out.data) EXPECT_TRUE(std::equal(channel.begin(), channel.begin() + static_cast<std::ptrdiff_t>(got), ramp.begin()));
  }
}

TEST(AudioTap, DropsWholeBlocksWhenFullWithoutTouchingTheHeap) {
  AudioTap tap;
  tap.prepare(1000);
  tap.setEnabled(true);
  const auto x = noise(0.1, 48000.0, 0.1);
  const float* in[]{x.data(), x.data()};
  {
    RealtimeGuard guard;
    for (int i = 0; i < 5; ++i) {
      tap.pushReference(in, 2, 400);
      tap.push(in, 2, 400);
    }
    tap.push(in, 2, 4096);
    EXPECT_EQ(guard.count(), 0);
  }
  Out out(1000);
  EXPECT_EQ(tap.read(out.pointers().data(), 1000), 800);
  EXPECT_EQ(tap.dropped(), 3 * 400 + 4096);
  EXPECT_EQ(tap.channels(), 2);
}

TEST(AudioTap, AReferenceThatDoesNotBelongIsLeftOut) {
  AudioTap tap;
  tap.prepare(1000);
  const Samples x(100, 1.0f);
  const float* in[]{x.data()};
  tap.push(in, 1, 100);  // off: nothing goes in
  tap.setEnabled(true);
  tap.pushReference(in, 1, 50);
  tap.push(in, 1, 100);
  EXPECT_FALSE(tap.hasReference());
  Out out(1000);
  ASSERT_EQ(tap.read(out.pointers().data(), 1000), 100);
  EXPECT_EQ(out.data[0][99], 1.0f);
  EXPECT_EQ(out.data[2][0], 0.0f);
}

// Two live lanes, brought over by the tap and lined up.
TEST(AudioTap, FeedsPhaseAlignmentWithLiveSignals) {
  const double rate = 48000.0;
  const auto played = riff(rate, 1.0, 1);
  const auto late = join(Samples(37, 0.0f), played) * -0.8;
  AudioTap tap;
  tap.prepare(48000);
  tap.setEnabled(true);
  for (std::size_t i = 0; i + 480 <= played.size(); i += 480) {
    const float *first[]{played.data() + i}, *second[]{late.data() + i};
    tap.pushReference(first, 1, 480);
    tap.push(second, 1, 480);
  }
  Out out(48000);
  const int got = tap.read(out.pointers().data(), 48000);
  const auto r = resoniq::alignPhase(out.data[2].data(), got, out.data[0].data(), got, rate);
  ASSERT_TRUE(r.valid) << r.problem;
  EXPECT_NEAR(r.delaySamples, -37.0, 0.1);
  EXPECT_TRUE(r.invert);
  EXPECT_TRUE(r.warning.isEmpty()) << r.warning;
}
