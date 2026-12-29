// Tempo from taps. A plain object for whichever thread receives the taps.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace resoniq {

class TapTempo {
public:
  // `seconds` comes from any steady clock. Returns bpm (quarter notes when the
  // user taps quarters), or 0 until there have been two taps.
  double tap(double seconds) noexcept {
    const double gap = seconds - last;
    if (tapped && gap >= 0.0 && gap < kBounce) return bpm;
    last = seconds;
    if (!tapped || gap < 0.0 || gap > kPause) {
      tapped = true;
      count = 0;
      return bpm = 0.0;
    }
    gaps[static_cast<size_t>(count++ % kGaps)] = gap;
    const auto n = static_cast<size_t>(std::min(count, kGaps));
    auto sorted = gaps;
    std::sort(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(n));
    // Of an even number take the shorter: a missed tap makes a gap too long.
    const double median = sorted[(n - 1) / 2];
    double sum = 0.0;
    int used = 0;
    for (size_t i = 0; i < n; ++i)
      if (std::abs(gaps[i] - median) < 0.15 * median) { sum += gaps[i]; ++used; }
    return bpm = std::clamp(60.0 * used / sum, 20.0, 400.0);
  }
  void reset() noexcept { tapped = false; bpm = 0.0; }

private:
  static constexpr int kGaps = 6;
  static constexpr double kBounce = 0.1;  // two contacts of one tap: 400 bpm is 0.15 s
  static constexpr double kPause = 3.2;   // 20 bpm is 3 s
  std::array<double, kGaps> gaps{};
  double last{0.0}, bpm{0.0};
  int count{0};
  bool tapped{false};
};

}  // namespace resoniq
