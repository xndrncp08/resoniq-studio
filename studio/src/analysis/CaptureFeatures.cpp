#include "studio/analysis/CaptureFeatures.h"

namespace resoniq {

namespace {

constexpr double kTwoPi = juce::MathConstants<double>::twoPi;
using Signal = std::vector<float>;

std::size_t length(double seconds, double rate) { return static_cast<std::size_t>(std::lround(seconds * rate)); }

double rms(const float* x, std::size_t n) {
  double sum = 0.0, square = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    sum += x[i];
    square += static_cast<double>(x[i]) * x[i];
  }
  const double mean = sum / static_cast<double>(n);
  return std::sqrt(std::max(0.0, square / static_cast<double>(n) - mean * mean));
}

double meanOver(const Thirds& db, double lowHz, double highHz) {
  double sum = 0.0;
  const int first = thirdAt(lowHz), last = thirdAt(highHz);
  for (int b = first; b <= last; ++b) sum += db[static_cast<std::size_t>(b)];
  return sum / (last - first + 1);
}

// Everything that follows from the frequency response alone.
void readResponse(CaptureFeatures& f, const float* impulse, int count, double rate) {
  // 3 Hz apart, so even the lowest band holds a bin or two.
  const int order = std::max(orderHolding(count), orderHolding(static_cast<int>(rate / 3.0)));
  const auto bins = transform(impulse, count, order);
  std::vector<float> power(bins.size());
  for (std::size_t k = 0; k < power.size(); ++k) power[k] = std::norm(bins[k]);
  const double binHz = rate / (1 << order), edge = std::exp2(1.0 / 6.0);
  for (int b = 0; b < kNumThirds; ++b) {
    const double low = thirdHz(b) / edge, high = std::min(thirdHz(b) * edge, rate / 2.0);
    f.responseDb[static_cast<std::size_t>(b)] =
        low < high ? powerToDb(binSum(power.data(), static_cast<int>(power.size()), binHz, low, high) / ((high - low) / binHz)) : kSilenceDb;
  }
  const auto level = static_cast<float>(meanOver(f.responseDb, 100.0, 5000.0));
  if (level <= -180.0f) {
    f.problem = "The impulse response is silent";
    return;
  }
  for (auto& db : f.responseDb) db = std::max(-120.0f, db - level);

  double weight = 0.0, octaves = 0.0;
  for (int b = thirdAt(50.0); b <= thirdAt(12000.0); ++b) {
    const double p = std::pow(10.0, f.responseDb[static_cast<std::size_t>(b)] / 10.0);
    weight += p;
    octaves += p * std::log2(thirdHz(b));
  }
  f.centroidHz = static_cast<float>(std::exp2(octaves / weight));

  const int first = thirdAt(100.0), last = thirdAt(6300.0);
  const double middle = 0.5 * (first + last), average = meanOver(f.responseDb, 100.0, 6300.0);
  double xy = 0.0, xx = 0.0;
  for (int b = first; b <= last; ++b) {
    const double x = (b - middle) / 3.0;
    xy += x * (f.responseDb[static_cast<std::size_t>(b)] - average);
    xx += x * x;
  }
  f.tiltDbPerOctave = static_cast<float>(xy / xx);
  f.lowDb = static_cast<float>(meanOver(f.responseDb, 80.0, 250.0));
  f.midDb = static_cast<float>(meanOver(f.responseDb, 400.0, 1600.0));
  f.presenceDb = static_cast<float>(meanOver(f.responseDb, 2500.0, 6300.0));

  // The outermost bands still within 10 dB, and how far towards the next
  // one the line is crossed.
  const auto crossing = [&](int from, int step) {
    int b = from;
    while (f.responseDb[static_cast<std::size_t>(b)] < -10.0f) b += step;
    if (b == from) return thirdHz(b);
    const double inside = f.responseDb[static_cast<std::size_t>(b)], outside = f.responseDb[static_cast<std::size_t>(b - step)];
    return thirdHz(b) * std::exp2(-step / 3.0 * (inside + 10.0) / (inside - outside));
  };
  f.lowEdgeHz = static_cast<float>(crossing(0, 1));
  f.highEdgeHz = static_cast<float>(crossing(kNumThirds - 1, -1));
  f.valid = true;
}

// One harmonic of a tone, over a whole number of its periods.
double toneLevel(const float* x, std::size_t n, int cycles) {
  std::complex<double> sum;
  const auto turn = std::polar(1.0, -kTwoPi * cycles / static_cast<double>(n));
  std::complex<double> z = 1.0;
  for (std::size_t i = 0; i < n; ++i, z *= turn) sum += z * static_cast<double>(x[i]);
  return 2.0 * std::abs(sum) / static_cast<double>(n);
}

// A plucked string: partials of a string plucked a fifth of the way along,
// the high ones dying first.
Signal pluck(double hz, double seconds, double rate) {
  Signal out(length(seconds, rate));
  for (int n = 1; n * hz < std::min(8000.0, rate * 0.45); ++n) {
    std::complex<double> z(0.0, std::sin(n * juce::MathConstants<double>::pi / 5.0) / (n * n));
    const auto ring = std::polar(std::exp(-(2.0 + 0.6 * n) / rate), kTwoPi * n * hz / rate);
    for (auto& x : out) {
      x += static_cast<float>(z.real());
      z *= ring;
    }
  }
  float peak = 0.0f;
  for (const float x : out) peak = std::max(peak, std::abs(x));
  for (auto& x : out) x /= peak;
  return out;
}

// How far the first 40 ms stand above the rest of a note, in dB.
double attackOf(const float* note, double rate) {
  double loudest = 0.0;
  const auto window = length(0.005, rate);
  for (std::size_t i = 0; i < length(0.04, rate); i += window) loudest = std::max(loudest, rms(note + i, window));
  return gainToDb(loudest) - gainToDb(rms(note + length(0.1, rate), length(0.2, rate)));
}

}  // namespace

CaptureFeatures measureIr(const float* samples, int count, double sampleRate) {
  CaptureFeatures f;
  if (samples == nullptr || count < sampleRate * 0.001) {
    f.problem = "The impulse response is too short to measure";
    return f;
  }
  if (!std::all_of(samples, samples + count, [](float x) { return std::isfinite(x); })) {
    f.problem = "The impulse response holds invalid numbers";
    return f;
  }
  readResponse(f, samples, count, sampleRate);
  return f;
}

CaptureFeatures measureCapture(const CaptureProcess& process, double rate, int blockSize) {
  CaptureFeatures f;
  bool broken = false;
  const auto run = [&](Signal x) {
    for (std::size_t i = 0; i < x.size(); i += static_cast<std::size_t>(blockSize))
      process(x.data() + i, static_cast<int>(std::min(x.size() - i, static_cast<std::size_t>(blockSize))));
    for (auto& v : x)
      if (!std::isfinite(v)) {
        broken = true;
        v = 0.0f;
      }
    return x;
  };
  const auto rest = [&](double seconds) { return run(Signal(length(seconds, rate))); };

  // Silence first: whatever the capture held before settles, then its noise.
  rest(0.5);
  const auto quiet = rest(0.5);
  const double noise = rms(quiet.data(), quiet.size());

  // Tones from -72 dBFS to full scale. 11 periods fit the measured stretch
  // exactly, so harmonics cannot leak into one another.
  const auto window = length(0.05, rate);
  constexpr int kCycles = 11, kSteps = 25;
  std::array<double, kSteps> gain{};
  double toneOut = 0.0;
  for (int s = 0; s < kSteps; ++s) {
    const int level = -72 + 3 * s;  // dBFS
    Signal tone(2 * window);
    for (std::size_t i = 0; i < tone.size(); ++i)
      tone[i] = static_cast<float>(dbToGain(level) * std::sin(kTwoPi * kCycles * static_cast<double>(i) / static_cast<double>(window)));
    const auto out = run(tone);
    const float* settled = out.data() + window;
    const double first = toneLevel(settled, window, kCycles);
    gain[static_cast<std::size_t>(s)] = static_cast<double>(gainToDb(first)) - level;
    if (level == -18) toneOut = rms(settled, window);
    if (level == -12)
      for (int h = 2; h <= 5; ++h)
        f.harmonicDb[static_cast<std::size_t>(h - 2)] =
            std::max(-120.0f, gainToDb(toneLevel(settled, window, h * kCycles)) - gainToDb(first));
  }
  if (toneOut < 1e-7) {
    f.problem = broken ? "The capture returned invalid numbers" : "The capture stays silent";
    return f;
  }
  f.noiseDb = std::clamp(gainToDb(noise) - gainToDb(toneOut), -120.0f, 60.0f);
  auto small = std::array<double, 4>{gain[0], gain[1], gain[2], gain[3]};
  std::sort(small.begin(), small.end());
  const double clean = 0.5 * (small[1] + small[2]);
  for (std::size_t s = 1; s < gain.size(); ++s)
    if (gain[s] < clean - 1.0) {
      const double before = std::min(gain[s - 1], clean), share = (before - (clean - 1.0)) / std::max(1e-9, before - gain[s]);
      f.onsetDb = static_cast<float>(-72.0 + 3.0 * (static_cast<double>(s) - 1.0 + std::clamp(share, 0.0, 1.0)));
      break;
    }

  // Broadband compression: the same burst of noise twice, 24 dB apart.
  rest(0.2);
  juce::Random random(1);
  Signal burst(length(0.25, rate));
  for (auto& x : burst) x = random.nextFloat() * 2.0f - 1.0f;
  std::array<double, 2> bursts{};
  for (std::size_t b = 0; b < 2; ++b) {
    auto x = burst;
    for (auto& v : x) v *= dbToGain(b == 0 ? -30.0 : -6.0);
    const auto out = run(x);
    bursts[b] = gainToDb(rms(out.data() + length(0.05, rate), length(0.2, rate)));
    rest(0.1);
  }
  f.compressionDb = static_cast<float>(24.0 - (bursts[1] - bursts[0]));

  double softened = 0.0;
  for (const double hz : {82.41, 196.0, 440.0}) {
    auto note = pluck(hz, 0.35, rate);
    for (auto& x : note) x *= 0.5f;
    softened += (attackOf(note.data(), rate) - attackOf(run(note).data(), rate)) / 3.0;
    rest(0.15);
  }
  f.attackDb = static_cast<float>(softened);

  // Last the frequency response, from an exponential sweep at playing level.
  // Undoing the sweep turns distortion into echoes that arrive before the
  // direct sound, 100 ms early for the second harmonic, so the window below
  // leaves them out (Farina, AES 108, 2000).
  rest(0.2);
  const double low = 15.0, high = std::min(22000.0, rate * 0.49), ratio = std::log(high / low);
  Signal sweep(length(1.0, rate) + length(0.5, rate), 0.0f);
  for (std::size_t i = 0; i < length(1.0, rate); ++i) {
    const double t = static_cast<double>(i) / rate;
    const double fade = std::min({1.0, t / 0.02, (1.0 - t) / 0.002});
    sweep[i] = static_cast<float>(dbToGain(-18.0) * fade * std::sin(kTwoPi * low / ratio * (std::exp(t * ratio) - 1.0)));
  }
  const auto swept = run(sweep);
  if (broken) {
    f.problem = "The capture returned invalid numbers";
    return f;
  }
  const int order = orderHolding(2 * static_cast<int>(sweep.size()));
  const auto x = transform(sweep.data(), static_cast<int>(sweep.size()), order);
  auto y = transform(swept.data(), static_cast<int>(swept.size()), order);
  float strongest = 0.0f;
  for (const auto& bin : x) strongest = std::max(strongest, std::norm(bin));
  for (std::size_t k = 0; k < y.size(); ++k) y[k] = y[k] * std::conj(x[k]) / (std::norm(x[k]) + strongest * 1e-8f);
  auto impulse = inverse(y);
  const auto early = length(0.01, rate), latest = length(0.25, rate), kept = length(0.4, rate);
  std::rotate(impulse.begin(), impulse.end() - static_cast<std::ptrdiff_t>(early), impulse.end());
  const auto direct = std::max_element(impulse.begin(), impulse.begin() + static_cast<std::ptrdiff_t>(latest),
                                       [](float a, float b) { return std::abs(a) < std::abs(b); }) - impulse.begin();
  const auto start = static_cast<std::size_t>(std::max<std::ptrdiff_t>(0, direct - static_cast<std::ptrdiff_t>(early)));
  readResponse(f, impulse.data() + start, static_cast<int>(kept), rate);
  return f;
}

std::array<float, CaptureFeatures::kCount> CaptureFeatures::vector() const noexcept {
  const auto octaves = [](float hz) { return std::log2(std::max(1.0f, hz) / 1000.0f); };
  std::array<float, kCount> v{octaves(centroidHz), tiltDbPerOctave, lowDb, midDb, presenceDb, octaves(lowEdgeHz),
                              octaves(highEdgeHz), onsetDb, compressionDb};
  for (std::size_t h = 0; h < 3; ++h) v[9 + h] = std::max(-70.0f, harmonicDb[h]);
  v[12] = std::max(-90.0f, noiseDb);
  v[13] = attackDb;
  return v;
}

const std::array<CaptureFeatures::Info, CaptureFeatures::kCount>& CaptureFeatures::info() noexcept {
  static const std::array<Info, kCount> table{{
      {"centroid", "darker", "brighter", "oct", 0.5f, 1.0f},
      {"tilt", "falling highs", "rising highs", "dB/oct", 2.0f, 1.0f},
      {"low", "lean lows", "full lows", "dB", 4.0f, -1.0f},
      {"mid", "scooped mids", "forward mids", "dB", 3.0f, 0.0f},
      {"presence", "soft presence", "strong presence", "dB", 4.0f, 1.0f},
      {"lowEdge", "deep", "tight", "oct", 0.5f, 0.5f},
      {"highEdge", "rolled off", "open top", "oct", 0.5f, 1.0f},
      {"onset", "breaks up early", "stays clean", "dBFS", 10.0f, -1.0f},
      {"compression", "dynamic", "compressed", "dB", 5.0f, 1.0f},
      {"harmonic2", "little 2nd harmonic", "rich 2nd harmonic", "dB", 15.0f, 0.5f},
      {"harmonic3", "little 3rd harmonic", "rich 3rd harmonic", "dB", 15.0f, 0.5f},
      {"harmonic4", "little 4th harmonic", "rich 4th harmonic", "dB", 15.0f, 0.5f},
      {"noise", "quiet", "noisy", "dB", 15.0f, 0.25f},
      {"attack", "sharp attack", "soft attack", "dB", 3.0f, 0.5f},
  }};
  return table;
}

}  // namespace resoniq
