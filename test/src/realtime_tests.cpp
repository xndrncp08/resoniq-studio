// The audio callback of a full rig never touches the heap: frequency split,
// amps, a four-microphone cabinet, a pedal, a merge, meters and guards, also
// while controls move and the cabinet is rebuilt behind it.
#include "chain_test_helpers.h"
#include "studio/Workstation.h"

#include <gtest/gtest.h>

#if JUCE_MAC
#include <pthread.h>

// libsystem_malloc calls this for every allocation and free when it is set.
extern "C" {
using MallocLogger = void(uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t result,
                          uint32_t skip);
extern MallocLogger* malloc_logger;
}

namespace {

std::atomic<pthread_t> watched{nullptr};
std::atomic<int> heapCalls{0};
void onHeapCall(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t) {
  if (pthread_equal(watched.load(), pthread_self()))
    ++heapCalls;
}

int heapCallsWhile(TONE3000Processor& proc, int blocks, int blockSize) {
  juce::AudioBuffer<float> buffer(2, blockSize);
  juce::MidiBuffer midi;
  const auto in = makeNoise(blockSize, 3, 0.1f);
  heapCalls = 0;
  for (int i = 0; i < blocks; ++i) {
    if (auto* studio = proc.workstation(); studio != nullptr && i % 8 == 0) studio->update();
    for (int ch = 0; ch < 2; ++ch)
      buffer.copyFrom(ch, 0, in.data(), blockSize);
    watched = pthread_self();
    proc.processBlock(buffer, midi);
    watched = nullptr;
  }
  return heapCalls;
}

}  // namespace

TEST(RealtimeTest, AFullRigNeverAllocatesInTheCallback) {
  for (const double rate : {48000.0, 44100.0}) {
    SCOPED_TRACE(rate);
    ChainTestProcessor proc;
    proc.setPlayConfigDetails(2, 2, rate, 128);
    proc.prepareToPlay(rate, 128);

    juce::ValueTree snapshot("ChainSnapshot"), head("HeadChainBlocks"), left("ChainBlocks"),
        right("RightChainBlocks"), tail("TailChainBlocks");
    snapshot.setProperty("stereoEnabled", true, nullptr);
    snapshot.setProperty("branched", true, nullptr);
    snapshot.setProperty("branchMode", "split", nullptr);
    snapshot.setProperty("merged", true, nullptr);
    head.appendChild(makeNamBlockTree("pre", 1, 100), nullptr);
    left.appendChild(makeNamBlockTree("amp-l", 2, 200), nullptr);
    right.appendChild(makeNamBlockTree("amp-r", 3, 300), nullptr);
    tail.appendChild(makeIrBlockTree("cab", 4, 400), nullptr);
    for (const auto& lane : {head, left, right, tail})
      snapshot.appendChild(lane, nullptr);
    proc.restoreFromTree(snapshot);
    ASSERT_TRUE(waitForChainLoaded(proc));
    for (int i = 1; i < 4; ++i) {
      ASSERT_FALSE(proc.loadCabMicFile("cab", -1, testFile("cab-ir-test-2.wav")).hasProperty("error"));
      ASSERT_TRUE(proc.setCabMicParam("cab", i, "pan", i / 3.0));
    }
    ASSERT_FALSE(proc.addFxBlock("overdrive").empty());

    malloc_logger = onHeapCall;
    heapCalls = 0;
    watched = pthread_self();
    void* volatile probe = std::malloc(100);  // volatile: or the pair is optimised away
    std::free(probe);
    watched = nullptr;
    ASSERT_GT(heapCalls.load(), 0) << "the counter is blind";
    heapCallsWhile(proc, 200, 128);  // first-use costs of the C++ runtime
    std::atomic<bool> stop{false};
    std::thread hands([&] {
      for (int i = 0; !stop.load(); ++i) {
        proc.setBranchCrossover(200.0 + 97.0 * (i % 40));
        proc.setCabMicParam("cab", 1, "level", -0.25 * (i % 40));
        proc.setBlockParam("amp-l", "inputGain", 0.4 + 0.01 * (i % 20));
        proc.getMeterLevels();
        proc.getPerformanceMetrics();
        proc.getChainState(-1);
        juce::Thread::sleep(5);
      }
    });
    const int calls = heapCallsWhile(proc, 6000, 128);
    stop = true;
    hands.join();
    malloc_logger = nullptr;
    EXPECT_EQ(calls, 0);
  }
}

TEST(RealtimeTest, RecordingWithEverythingPlayingNeverAllocatesInTheCallback) {
  const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("resoniq-rt", {});
  {
    ChainTestProcessor proc;
    proc.setPlayConfigDetails(2, 2, 48000.0, 128);
    proc.openWorkstation();
    proc.prepareToPlay(48000.0, 128);
    ASSERT_FALSE(proc.addFxBlock("overdrive").empty());
    auto& studio = *proc.workstation();
    ASSERT_TRUE(studio.create(folder.getChildFile("Song")).wasOk());
    studio.metronome.setOn(true);
    studio.drums.setOn(true);
    heapCallsWhile(proc, 200, 128);
    ASSERT_TRUE(studio.record({}).wasOk());
    malloc_logger = onHeapCall;
    const int recording = heapCallsWhile(proc, 3000, 128);
    malloc_logger = nullptr;
    studio.stop();
    EXPECT_EQ(recording, 0);
    studio.seek(0);
    studio.play();
    malloc_logger = onHeapCall;
    const int playing = heapCallsWhile(proc, 3000, 128);
    malloc_logger = nullptr;
    EXPECT_EQ(playing, 0);
  }
  folder.deleteRecursively();
}
#endif
