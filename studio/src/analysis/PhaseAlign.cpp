#include "studio/analysis/PhaseAlign.h"

namespace resoniq {

namespace {

constexpr double kLowHz = 80.0, kLowMidHz = 1200.0, kCombHz = 5000.0;

std::complex<double> wide(std::complex<float> z) { return {z.real(), z.imag()}; }

// The cross spectrum between two bins of the band, read as a correlation at
// any delay, whole samples or not.
class Correlation {
public:
  Correlation(const Bins& a, const Bins& b, double binHz, int size)
      : from(static_cast<std::size_t>(std::ceil(kLowHz / binHz))), step(juce::MathConstants<double>::twoPi / size) {
    const auto to = static_cast<std::size_t>(kLowMidHz / binHz);
    for (std::size_t k = from; k <= to && k < a.size(); ++k) {
      cross.push_back(wide(a[k]) * std::conj(wide(b[k])));
      energyA += std::norm(wide(a[k]));
      energyB += std::norm(wide(b[k]));
    }
  }
  // Half of what delaying b by this much adds to the energy of the sum.
  double at(double delay) const {
    const auto turn = std::polar(1.0, step * delay);
    double re = 0.0, zr = std::cos(step * delay * static_cast<double>(from)), zi = std::sin(step * delay * static_cast<double>(from));
    for (const auto& c : cross) {
      re += c.real() * zr - c.imag() * zi;
      const double next = zr * turn.real() - zi * turn.imag();
      zi = zr * turn.imag() + zi * turn.real();
      zr = next;
    }
    return re;
  }
  double energyA{0.0}, energyB{0.0};

private:
  std::size_t from;
  double step;
  std::vector<std::complex<double>> cross;
};

float combDepth(const Bins& a, const Bins& b, double binHz, int size, double delay, double sign) {
  const double step = juce::MathConstants<double>::twoPi / size, half = std::exp2(1.0 / 12.0);
  std::vector<double> sum, ideal;
  for (std::size_t k = 0; k < a.size() && static_cast<double>(k) * binHz < kCombHz * half; ++k) {
    const auto shifted = sign * wide(b[k]) * std::polar(1.0, -step * delay * static_cast<double>(k));
    sum.push_back(std::norm(wide(a[k]) + shifted));
    ideal.push_back(std::pow(std::abs(wide(a[k])) + std::abs(shifted), 2.0));
  }
  double loudest = 0.0, deepest = 0.0;
  struct Dip { double level, depth; };
  std::vector<Dip> dips;
  for (double f = kLowHz; f <= kCombHz; f *= std::exp2(1.0 / 24.0)) {
    const auto first = std::min(sum.size() - 1, static_cast<std::size_t>(std::lround(f / half / binHz)));
    const auto last = std::min(sum.size() - 1, std::max(first, static_cast<std::size_t>(std::lround(f * half / binHz))));
    double s = 0.0, i = 0.0;
    for (auto k = first; k <= last; ++k) {
      s += sum[k];
      i += ideal[k];
    }
    const double level = i / static_cast<double>(last - first + 1);
    loudest = std::max(loudest, level);
    dips.push_back({level, powerToDb(i) - powerToDb(s)});
  }
  for (const auto& dip : dips)
    if (dip.level > loudest * 1e-3) deepest = std::max(deepest, dip.depth);  // 30 dB down nobody misses it
  return static_cast<float>(std::min(deepest, 60.0));
}

bool usable(const float* x, int n, double sampleRate) {
  return x != nullptr && n >= sampleRate * 0.001 && std::all_of(x, x + n, [](float v) { return std::isfinite(v); });
}

}  // namespace

PhaseAlignment alignPhase(const float* first, int firstCount, const float* second, int secondCount, double sampleRate, double maxDelayMs) {
  PhaseAlignment out;
  if (!usable(first, firstCount, sampleRate) || !usable(second, secondCount, sampleRate)) {
    out.problem = "Not enough signal to align: each needs at least a millisecond of valid audio";
    return out;
  }
  const int reach = static_cast<int>(std::ceil(maxDelayMs * 0.001 * sampleRate));
  // Room for the longest delay without wrapping round, and bins fine enough
  // to place 80 Hz.
  const int order = std::max(orderHolding(std::max(firstCount, secondCount) + reach + 1), orderHolding(static_cast<int>(sampleRate / 6.0)));
  const int size = 1 << order;
  const double binHz = sampleRate / size;
  const auto a = transform(first, firstCount, order), b = transform(second, secondCount, order);
  const Correlation correlation(a, b, binHz, size);
  const double ea = correlation.energyA, eb = correlation.energyB;
  if (std::min(ea, eb) < 1e-12 || std::min(ea, eb) < 1e-8 * std::max(ea, eb)) {
    out.problem = "Not enough signal to align: one side is silent between 80 Hz and 1.2 kHz";
    return out;
  }

  // The band ends at 1.2 kHz, so a step of a tenth of its period cannot jump
  // over a peak; each candidate is then closed in on.
  const double stride = std::max(1.0, sampleRate / 12000.0);
  const int half = static_cast<int>(reach / stride);
  std::vector<double> values;
  for (int i = -half; i <= half; ++i) values.push_back(correlation.at(i * stride));
  double highest = 0.0;
  for (const double v : values) highest = std::max(highest, std::abs(v));
  // A held note lines up again one period later, nearly as well. Of peaks
  // within 3% of the best, the smallest move is the true one.
  double best = values[static_cast<std::size_t>(half)], bestDelay = 0.0, shortest = 1e9;
  for (int i = -half; i <= half; ++i) {
    const auto k = static_cast<std::size_t>(i + half);
    const double v = std::abs(values[k]);
    const bool peak = (k == 0 || v >= std::abs(values[k - 1])) && (k + 1 == values.size() || v >= std::abs(values[k + 1]));
    if (peak && v >= 0.97 * highest && std::abs(i) < shortest) {
      shortest = std::abs(i);
      best = values[k];
      bestDelay = i * stride;
    }
  }
  const double sign = best < 0.0 ? -1.0 : 1.0;
  double low = std::max<double>(-reach, bestDelay - stride), high = std::min<double>(reach, bestDelay + stride);
  for (int i = 0; i < 50; ++i) {
    const double a1 = low + (high - low) / 3.0, a2 = high - (high - low) / 3.0;
    if (sign * correlation.at(a1) < sign * correlation.at(a2)) low = a1;
    else high = a2;
  }
  bestDelay = 0.5 * (low + high);
  if (std::abs(bestDelay) < 1e-3) bestDelay = 0.0;
  best = correlation.at(bestDelay);

  out.valid = true;
  out.delaySamples = bestDelay;
  out.invert = sign < 0.0;
  out.agreement = static_cast<float>(std::min(1.0, std::abs(best) / std::sqrt(ea * eb)));
  const double ideal = std::pow(std::sqrt(ea) + std::sqrt(eb), 2.0);
  out.lowMidBeforeDb = powerToDb(std::max(0.0, ea + eb + 2.0 * correlation.at(0.0)) / ideal);
  out.lowMidAfterDb = powerToDb((ea + eb + 2.0 * std::abs(best)) / ideal);
  out.combBeforeDb = combDepth(a, b, binHz, size, 0.0, 1.0);
  out.combAfterDb = combDepth(a, b, binHz, size, bestDelay, sign);

  const auto text = [](double v) { return juce::String(v, 1); };
  if (out.agreement < 0.4f)
    out.warning = "These two have little in common (" + juce::String(juce::roundToInt(100.0f * out.agreement)) +
                  "% agreement from 80 Hz to 1.2 kHz), so no delay or polarity lines them up. Choose one, or pan them apart";
  else if (out.combAfterDb > 12.0f)
    out.warning = "Even at its best the blend loses " + text(out.combAfterDb) + " dB in one place. Try another microphone or a lower blend";
  return out;
}

std::vector<float> applyAlignment(const std::vector<float>& signal, const PhaseAlignment& alignment) {
  if (signal.empty()) return signal;
  const int reach = static_cast<int>(std::ceil(std::abs(alignment.delaySamples)));
  const int size = 1 << orderHolding(static_cast<int>(signal.size()) + reach + 64);
  auto bins = transform(signal.data(), static_cast<int>(signal.size()), orderHolding(size));
  const double step = juce::MathConstants<double>::twoPi / size * alignment.delaySamples;
  const float sign = alignment.invert ? -1.0f : 1.0f;
  for (std::size_t k = 0; k < bins.size(); ++k)
    bins[k] *= sign * std::complex<float>(std::polar(1.0, -step * static_cast<double>(k)));
  bins.back() = bins.back().real();  // a real signal has a real Nyquist bin
  auto out = inverse(bins);
  out.resize(signal.size());
  return out;
}

std::vector<PhaseAlignment> alignPhase(const std::vector<std::vector<float>>& signals, double sampleRate, double maxDelayMs) {
  std::vector<PhaseAlignment> out;
  std::vector<float> sum;
  for (const auto& signal : signals) {
    PhaseAlignment a;
    if (sum.empty()) {
      a.valid = usable(signal.data(), static_cast<int>(signal.size()), sampleRate);
      a.agreement = a.valid ? 1.0f : 0.0f;
      if (!a.valid) a.problem = "Not enough signal to align";
    } else {
      a = alignPhase(sum.data(), static_cast<int>(sum.size()), signal.data(), static_cast<int>(signal.size()), sampleRate, maxDelayMs);
    }
    if (a.valid) {
      const auto moved = applyAlignment(signal, a);
      sum.resize(std::max(sum.size(), moved.size()));
      for (std::size_t i = 0; i < moved.size(); ++i) sum[i] += moved[i];
    }
    out.push_back(a);
  }
  return out;
}

}  // namespace resoniq
