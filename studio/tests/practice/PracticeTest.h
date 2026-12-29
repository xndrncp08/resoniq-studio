// Runs an engine the way a host would and keeps what comes out.
#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

#include "RealtimeGuard.h"
#include "studio/Transport.h"

namespace practice_test {

struct Audio {
  std::vector<float> left, right;
  int heapCalls{0};
};

// Something a user does at an exact sample. Blocks are cut there, so the same
// events land on the same samples whatever the block size.
struct Event {
  int at;
  std::function<void()> run;
};

constexpr std::array<int, 6> kBlocks{1, 17, 64, 480, 512, 4096};

// callback(numSamples, out) is one audio callback; it runs under the guard.
template <typename Callback>
Audio host(int total, int blockSize, const std::vector<Event>& events, Callback&& callback) {
  Audio audio;
  audio.left.assign(static_cast<size_t>(total), 0.0f);
  audio.right.assign(static_cast<size_t>(total), 0.0f);
  size_t event = 0;
  for (int done = 0; done < total;) {
    for (; event < events.size() && events[event].at <= done; ++event) events[event].run();
    int n = std::min(blockSize, total - done);
    if (event < events.size()) n = std::min(n, events[event].at - done);
    float* out[2] = {audio.left.data() + done, audio.right.data() + done};
    {
      RealtimeGuard guard;
      callback(n, out);
      audio.heapCalls += guard.count();
    }
    done += n;
  }
  return audio;
}

// The largest jump between neighbouring samples.
inline float steepest(const std::vector<float>& x, size_t from = 0, size_t to = SIZE_MAX) {
  float most = 0.0f;
  for (size_t i = std::max<size_t>(from, 1); i < std::min(to, x.size()); ++i)
    most = std::max(most, std::abs(x[i] - x[i - 1]));
  return most;
}

inline float peak(const std::vector<float>& x, size_t from = 0, size_t to = SIZE_MAX) {
  float most = 0.0f;
  for (size_t i = from; i < std::min(to, x.size()); ++i) most = std::max(most, std::abs(x[i]));
  return most;
}

inline bool allFinite(const std::vector<float>& x) {
  return std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v); });
}

// Samples where sound starts after at least `quiet` silent ones.
inline std::vector<int> onsets(const std::vector<float>& x, int quiet) {
  std::vector<int> found;
  int silent = quiet;
  for (size_t i = 0; i < x.size(); ++i) {
    if (x[i] == 0.0f) { ++silent; continue; }
    if (silent >= quiet) found.push_back(static_cast<int>(i));
    silent = 0;
  }
  return found;
}

}  // namespace practice_test
