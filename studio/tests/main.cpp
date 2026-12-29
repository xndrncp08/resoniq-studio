#include "RealtimeGuard.h"

#include <gtest/gtest.h>
#include <juce_events/juce_events.h>
#include <pthread.h>

#include <atomic>

// libsystem_malloc calls this for every allocation and free when it is set.
extern "C" {
using MallocLogger = void(uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t result, uint32_t skip);
extern MallocLogger* malloc_logger;
}

namespace {
// Not thread_local: its first use on a new thread allocates, which would call
// the hook again until the stack ran out.
std::atomic<pthread_t> watched{nullptr};
std::atomic<int> seen{0};
void onHeapCall(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t) {
  if (pthread_equal(watched.load(), pthread_self())) ++seen;
}
}  // namespace

RealtimeGuard::RealtimeGuard() { seen = 0; watched = pthread_self(); }
RealtimeGuard::~RealtimeGuard() { watched = nullptr; }
int RealtimeGuard::count() const { return seen; }

int main(int argc, char** argv) {
  juce::ScopedJuceInitialiser_GUI juce;
  malloc_logger = onHeapCall;
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
