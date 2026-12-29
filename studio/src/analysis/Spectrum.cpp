#include "studio/analysis/Spectrum.h"

#include <memory>
#include <mutex>

namespace resoniq {

namespace {
std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

// Power of a sine near bin k: the three bins of a Hann peak hold a steady
// share of it, so the reading does not dip when the pitch falls between bins.
double peakPower(const float* power, int bins, int k) noexcept {
  double sum = power[k];
  if (k > 0) sum += power[k - 1];
  if (k + 1 < bins) sum += power[k + 1];
  return sum / 1.5;
}

// Where in the Hann peak at bin k the sine really is, in bins.
double peakPosition(const float* power, int bins, int k) noexcept {
  if (k <= 0 || k + 1 >= bins || power[k] <= 0.0f) return k;
  const bool up = power[k + 1] > power[k - 1];
  const double ratio = std::sqrt(static_cast<double>(up ? power[k + 1] : power[k - 1]) / power[k]);
  const double offset = std::clamp((2.0 * ratio - 1.0) / (ratio + 1.0), 0.0, 0.5);
  return up ? k + offset : k - offset;
}

// Building a transform's tables takes far longer than using them, so each
// size is built once. Using one changes nothing in it: any thread may.
const juce::dsp::FFT& plan(int order) {
  static std::mutex lock;
  static std::array<std::unique_ptr<juce::dsp::FFT>, 31> plans;
  const std::lock_guard hold(lock);
  auto& entry = plans[at(order)];
  if (entry == nullptr) entry = std::make_unique<juce::dsp::FFT>(order);
  return *entry;
}

int loudestBin(const float* power, int bins, double low, double high) noexcept {
  const int first = std::clamp(static_cast<int>(std::ceil(low)), 1, bins - 1);
  const int last = std::clamp(static_cast<int>(std::floor(high)), first, bins - 1);
  return static_cast<int>(std::max_element(power + first, power + last + 1) - power);
}
}  // namespace

double acPower(const float* x, std::size_t count) noexcept {
  double sum = 0.0, square = 0.0;
  for (std::size_t i = 0; i < count; ++i) {
    sum += x[i];
    square += static_cast<double>(x[i]) * x[i];
  }
  const double n = static_cast<double>(std::max<std::size_t>(1, count));
  return std::max(0.0, square / n - sum * sum / (n * n));
}

PowerSpectrum::PowerSpectrum(int order)
    : length(1 << order), fft(plan(order)), window(at(length)), work(at(2 * length)), windowCorrelation(at(length / 4 + 1)) {
  double sum = 0.0;
  for (int i = 0; i < length; ++i) {
    window[at(i)] = static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / length));
    sum += window[at(i)];
  }
  scale = 4.0 / (sum * sum);
  std::vector<float> flat(at(length), 1.0f), power(at(bins())), r(windowCorrelation.size());
  compute(flat.data(), power.data());
  autocorrelation(power.data(), r.data());  // still uncorrected: windowCorrelation[0] is 0
  windowCorrelation = r;
}

int PowerSpectrum::orderFor(double sampleRate) noexcept {
  int order = 10;
  while (sampleRate / (1 << order) > 5.9) ++order;
  return order;
}

void PowerSpectrum::compute(const float* samples, float* power) {
  juce::FloatVectorOperations::multiply(work.data(), samples, window.data(), length);
  std::fill(work.begin() + length, work.end(), 0.0f);
  fft.performRealOnlyForwardTransform(work.data(), true);
  for (int k = 0; k < bins(); ++k) {
    const double re = work[at(2 * k)], im = work[at(2 * k + 1)];
    power[k] = static_cast<float>((re * re + im * im) * scale);
  }
}

bool PowerSpectrum::autocorrelation(const float* power, float* r) {
  const bool corrected = windowCorrelation[0] > 0.0f;
  std::fill(work.begin(), work.end(), 0.0f);
  // DC is not part of the sound, but would look like a perfect period.
  for (int k = corrected ? 3 : 0; k < bins(); ++k) work[at(2 * k)] = work[at(2 * ((length - k) % length))] = power[k];
  fft.performRealOnlyInverseTransform(work.data());
  const double zero = work[0];
  if (zero <= 0.0) return false;
  for (std::size_t lag = 0; lag < windowCorrelation.size(); ++lag)
    r[lag] = static_cast<float>(work[lag] / zero / (corrected ? windowCorrelation[lag] : 1.0f));
  return true;
}

double binSum(const float* power, int bins, double binHz, double lowHz, double highHz) noexcept {
  // Bin k speaks for the frequencies half a bin either side of it.
  const double low = std::max(0.0, lowHz / binHz + 0.5), high = std::min<double>(bins, highHz / binHz + 0.5);
  double sum = 0.0;
  for (int k = static_cast<int>(low); k < high; ++k)
    sum += power[k] * (std::min(high, k + 1.0) - std::max(low, static_cast<double>(k)));
  return std::max(0.0, sum);
}

double bandPower(const float* power, int bins, double binHz, double lowHz, double highHz) noexcept {
  // A Hann peak spreads a sine's A^2 into 1.5 A^2; its mean square is A^2 / 2.
  return binSum(power, bins, binHz, lowHz, highHz) / 3.0;
}

int orderHolding(int samples) noexcept {
  int order = 1;
  while ((1 << order) < samples) ++order;
  return order;
}

Bins transform(const float* samples, int count, int order) {
  const int size = 1 << order;
  std::vector<float> work(at(2 * size), 0.0f);
  std::copy_n(samples, std::min(count, size), work.begin());
  plan(order).performRealOnlyForwardTransform(work.data(), true);
  Bins out(at(size / 2 + 1));
  for (std::size_t k = 0; k < out.size(); ++k) out[k] = {work[2 * k], work[2 * k + 1]};
  return out;
}

std::vector<float> inverse(const Bins& bins) {
  const std::size_t half = bins.size() - 1, size = 2 * half;
  std::vector<float> work(2 * size, 0.0f);
  for (std::size_t k = 0; k < bins.size(); ++k) {
    work[2 * k] = bins[k].real();
    work[2 * k + 1] = bins[k].imag();
    if (k > 0 && k < half) {
      work[2 * (size - k)] = bins[k].real();
      work[2 * (size - k) + 1] = -bins[k].imag();
    }
  }
  plan(orderHolding(static_cast<int>(size))).performRealOnlyInverseTransform(work.data());
  work.resize(size);
  return work;
}

std::array<double, kNumThirds> thirdPowers(const float* power, int bins, double binHz) noexcept {
  std::array<double, kNumThirds> out{};
  const double edge = std::exp2(1.0 / 6.0);
  for (int b = 0; b < kNumThirds; ++b)
    out[at(b)] = bandPower(power, bins, binHz, thirdHz(b) / edge, thirdHz(b) * edge);
  return out;
}

double noisePower(const float* power, int bins, double binHz) {
  std::vector<float> stretch;
  double total = 0.0;
  int first = std::max(1, static_cast<int>(20.0 / binHz));
  while (first < bins) {
    const int last = std::min(bins, std::max(first + 30, static_cast<int>(first * 1.26)));
    stretch.assign(power + first, power + last);
    const auto quarter = stretch.begin() + static_cast<std::ptrdiff_t>(stretch.size() / 4);
    std::nth_element(stretch.begin(), quarter, stretch.end());
    // The powers of noise bins follow an exponential curve, whose lower
    // quartile sits at 0.2877 of the mean.
    total += *quarter / 0.2877 * (last - first) / 3.0;
    first = last;
  }
  return total;
}

Harmonics findHarmonics(PowerSpectrum& spectrum, const float* power, double sampleRate, float* r) {
  Harmonics out;
  if (!spectrum.autocorrelation(power, r)) return out;
  const int bins = spectrum.bins(), maxLag = spectrum.size() / 4;
  const double binHz = sampleRate / spectrum.size();

  // The first repeat nearly as strong as the best one is the period; later
  // ones are its multiples.
  int start = 1;
  while (start < maxLag && r[start] > 0.0f) ++start;
  start = std::max(start, static_cast<int>(sampleRate / 5000.0));
  if (start >= maxLag - 1) return out;
  const float best = *std::max_element(r + start, r + maxLag);
  if (best < 0.8f) return out;
  int lag = start;
  while (lag < maxLag - 1 && !(r[lag] >= 0.9f * best && r[lag] >= r[lag + 1])) ++lag;
  const double a = r[lag - 1], b = r[lag], c = r[lag + 1], bend = a - 2.0 * b + c;
  double f0 = sampleRate / (lag + (bend < 0.0 ? std::clamp(0.5 * (a - c) / bend, -0.5, 0.5) : 0.0));
  if (f0 < 5.0 * binHz) return out;  // harmonics would run together
  const float clarity = std::min(1.0f, r[lag]);

  // Sharpen it on the strongest of the first partials.
  double strongest = 0.0, refined = f0;
  for (int n = 1; n <= 4 && n * f0 < sampleRate * 0.45; ++n) {
    const double centre = n * f0 / binHz;
    const int k = loudestBin(power, bins, centre - 2.0, centre + 2.0);
    if (power[k] > strongest) {
      strongest = power[k];
      refined = peakPosition(power, bins, k) * binHz / n;
    }
  }
  f0 = refined;

  double base = 0.0, odd = 0.0, even = 0.0;
  double expected = f0, step = f0;
  for (int n = 1; n <= Harmonics::kMax && expected < sampleRate * 0.45; ++n) {
    const double reach = std::clamp(0.015 * expected / binHz, 1.5, std::max(1.5, 0.35 * f0 / binHz));
    const int k = loudestBin(power, bins, expected / binHz - reach, expected / binHz + reach);
    const double level = peakPower(power, bins, k);
    if (n == 1) {
      out.fundamentalHz = static_cast<float>(f0);
      out.clarity = clarity;
      out.fundamentalDb = powerToDb(level);
      if (level <= 1e-6 * strongest) return out;
      base = level;
    } else {
      (n % 2 ? odd : even) += level;
    }
    const auto i = at(n - 1);
    out.db[i] = powerToDb(level / base);
    // A partial that stands clear guides the search for the next one, which
    // a stiff string pushes ever further above the exact multiple.
    const bool clear = level > 1e-6 * strongest;
    out.hz[i] = static_cast<float>(clear ? peakPosition(power, bins, k) * binHz : expected);
    if (n > 1 && clear) step = std::clamp<double>(out.hz[i] - out.hz[i - 1], f0, 1.1 * f0);
    expected = out.hz[i] + step;
    out.count = n;
  }
  if (out.count < 2) return out;
  out.thdPercent = static_cast<float>(100.0 * std::sqrt((odd + even) / base));
  if (out.count > 2 && odd + even > 1e-9 * base) out.oddEvenDb = powerToDb(odd) - powerToDb(even);
  return out;
}

}  // namespace resoniq
