// Counts heap traffic on this thread while it is in scope, whether it comes
// from new, malloc or a JUCE HeapBlock. Wrap every audio-thread call in tests:
//
//   { RealtimeGuard guard; engine.process(...); EXPECT_EQ(guard.count(), 0); }
//
// Other threads may run and allocate freely, but only one guard can be in
// scope at a time.
#pragma once

struct RealtimeGuard {
  RealtimeGuard();
  ~RealtimeGuard();
  int count() const;
  RealtimeGuard(const RealtimeGuard&) = delete;
};
