// The heap hook in tests/main.cpp reads a thread_local. On a new thread the
// first such read allocates, which calls the hook again, until the stack runs
// out. Recording is full of threads, so this lets each thread through once
// while its thread_locals are made. It belongs in main.cpp; remove it then.
#include <gtest/gtest.h>
#include <pthread.h>

extern "C" {
using MallocLogger = void(uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t result, uint32_t skip);
extern MallocLogger* malloc_logger;
}

namespace {

MallocLogger* original = nullptr;
pthread_key_t stage;  // unlike thread_local, never allocates
char settingUp, ready;

void onHeapCall(uint32_t type, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t result, uint32_t skip) {
  const void* now = pthread_getspecific(stage);
  if (now == &settingUp) return;
  if (now == nullptr) pthread_setspecific(stage, &settingUp);
  original(type, a, b, c, result, skip);
  if (now == nullptr) pthread_setspecific(stage, &ready);
}

struct Install : testing::Environment {
  void SetUp() override {
    if (malloc_logger == nullptr || pthread_key_create(&stage, nullptr) != 0) return;
    original = malloc_logger;
    malloc_logger = onHeapCall;
  }
};
const auto* const installed = testing::AddGlobalTestEnvironment(new Install);

}  // namespace
