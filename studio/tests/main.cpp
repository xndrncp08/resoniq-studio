#include "RealtimeGuard.h"

#include <gtest/gtest.h>
#include <juce_events/juce_events.h>

// libsystem_malloc calls this for every allocation and free when it is set.
extern "C" {
using MallocLogger = void(uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t result, uint32_t skip);
extern MallocLogger* malloc_logger;
}

namespace {
thread_local bool watching = false;
thread_local int seen = 0;
void onHeapCall(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t) {
  if (watching) ++seen;
}
}  // namespace

RealtimeGuard::RealtimeGuard() { seen = 0; watching = true; }
RealtimeGuard::~RealtimeGuard() { watching = false; }
int RealtimeGuard::count() const { return seen; }

int main(int argc, char** argv) {
  juce::ScopedJuceInitialiser_GUI juce;
  malloc_logger = onHeapCall;
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
