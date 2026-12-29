#include "studio/recording/Resampler.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>

namespace resoniq::rec {

namespace {

double besselI0(double x) {
  double sum = 1.0, term = 1.0;
  for (int k = 1; term > 1e-12 * sum; ++k) {
    term *= (x / (2.0 * k)) * (x / (2.0 * k));
    sum += term;
  }
  return sum;
}

std::pair<int, int> ratio(double from, double to) {
  const auto a = std::max(1L, std::lround(from)), b = std::max(1L, std::lround(to));
  const auto common = std::gcd(a, b);
  return {static_cast<int>(b / common), static_cast<int>(a / common)};
}

}  // namespace

long long Resampler::lengthAfter(long long frames, double from, double to) {
  const auto [up, down] = ratio(from, to);
  return (frames * up + down - 1) / down;
}

Resampler::Resampler(double fromRate, double toRate, int numChannels) {
  std::tie(up, down) = ratio(fromRate, toRate);
  constexpr double kPi = 3.14159265358979323846;
  // A Kaiser window for 120 dB, with its transition ending at half the lower rate.
  constexpr double kBeta = 0.1102 * (120.0 - 8.7);
  const double nyquist = 0.5 * std::min(1.0, static_cast<double>(up) / down);
  const double transition = 0.093 * nyquist;
  const double cutoff = nyquist - transition / 2.0;
  taps = static_cast<int>(std::ceil((120.0 - 7.95) / (14.36 * transition)));
  taps = (taps + 15) / 16 * 16;
  half = taps / 2;
  filters.resize(static_cast<std::size_t>(up) * static_cast<std::size_t>(taps));
  for (int phase = 0; phase < up; ++phase) {
    auto* h = filters.data() + static_cast<std::ptrdiff_t>(phase) * taps;
    double sum = 0.0;
    for (int k = 0; k < taps; ++k) {
      const double t = k - (half - 1) - static_cast<double>(phase) / up;
      const double x = 2.0 * cutoff * t;
      const double sinc = std::abs(x) < 1e-12 ? 1.0 : std::sin(kPi * x) / (kPi * x);
      const double edge = std::clamp(t / half, -1.0, 1.0);
      const double tap = sinc * besselI0(kBeta * std::sqrt(1.0 - edge * edge));
      h[k] = static_cast<float>(tap);
      sum += tap;
    }
    for (int k = 0; k < taps; ++k) h[k] = static_cast<float>(h[k] / sum);
  }
  history.assign(static_cast<std::size_t>(numChannels), std::vector<float>(static_cast<std::size_t>(half - 1), 0.0f));
  historyStart = -(half - 1);
}

void Resampler::process(const float* const* in, int n, std::vector<std::vector<float>>& out) {
  taken += n;
  long long next = made;
  for (std::size_t c = 0; c < history.size(); ++c) {
    auto& h = history[c];
    h.insert(h.end(), in[c], in[c] + n);
    // An output sample needs `half` input samples after the one it falls behind.
    for (next = made; next * down / up + half < taken; ++next) {
      const auto at = next * down / up;
      const auto* filter = filters.data() + (next * down % up) * taps;
      const auto* x = h.data() + (at - (half - 1) - historyStart);
      float lanes[16]{};
      for (int k = 0; k < taps; k += 16)
        for (int j = 0; j < 16; ++j) lanes[j] += x[k + j] * filter[k + j];
      out[c].push_back(std::accumulate(std::begin(lanes), std::end(lanes), 0.0f));
    }
  }
  made = next;
  const auto keepFrom = made * down / up - (half - 1);
  if (const auto unused = keepFrom - historyStart; unused > 0) {
    for (auto& h : history) h.erase(h.begin(), h.begin() + static_cast<std::ptrdiff_t>(std::min<long long>(unused, static_cast<long long>(h.size()))));
    historyStart += std::min<long long>(unused, taken - historyStart);
  }
}

void Resampler::finish(std::vector<std::vector<float>>& out) {
  const auto total = (taken * up + down - 1) / down;
  const auto before = made;
  const auto had = out.empty() ? 0 : out[0].size();
  const std::vector<float> silence(static_cast<std::size_t>(half + 1), 0.0f);
  const std::vector<const float*> in(history.size(), silence.data());
  process(in.data(), half + 1, out);
  for (auto& o : out) o.resize(had + static_cast<std::size_t>(total - before));
}

}  // namespace resoniq::rec
