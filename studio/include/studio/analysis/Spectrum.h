// The one FFT behind every analysis tool, the frequency bands they share, and
// the pitch and harmonics read from it. Not for the audio thread.
#pragma once

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <optional>
#include <vector>

namespace resoniq {

inline constexpr float kSilenceDb = -200.0f;  // how a level of zero reads

inline float powerToDb(double power) noexcept {
  return power > 1e-20 ? static_cast<float>(10.0 * std::log10(power)) : kSilenceDb;
}
inline float gainToDb(double gain) noexcept { return powerToDb(gain * gain); }
inline juce::String hzText(double hz) {
  return hz < 1000.0 ? juce::String(juce::roundToInt(hz)) + " Hz" : juce::String(hz / 1000.0, 1) + " kHz";
}
inline float dbToGain(double db) noexcept { return static_cast<float>(std::pow(10.0, db / 20.0)); }

// Mean square with DC taken out. 0 for no samples.
double acPower(const float* samples, std::size_t count) noexcept;

// Hann-windowed power spectrum. A sine of amplitude A reads A squared, so a
// full-scale sine is 0 dBFS whatever the size.
class PowerSpectrum {
public:
  explicit PowerSpectrum(int order);
  // 5.9 Hz between bins or finer: enough to part the harmonics of a low B.
  static int orderFor(double sampleRate) noexcept;

  int size() const noexcept { return length; }
  int bins() const noexcept { return length / 2 + 1; }
  void compute(const float* samples, float* power);

  // Autocorrelation of the windowed signal behind `power`, corrected for the
  // window, with r[0] = 1. Fills lags 0 to size()/4. False when silent.
  bool autocorrelation(const float* power, float* r);

private:
  int length;
  const juce::dsp::FFT& fft;
  std::vector<float> window, work, windowCorrelation;
  double scale{1.0};
};

// The plain transform, no window, for impulse responses and correlation:
// bins 0 to Nyquist of `count` samples, padded with silence to 2^order.
using Bins = std::vector<std::complex<float>>;
Bins transform(const float* samples, int count, int order);
std::vector<float> inverse(const Bins& bins);
int orderHolding(int samples) noexcept;  // smallest power of two that fits them

// Sum of the bins between two frequencies. Counts shares of bins, so narrow
// bands stay exact on average.
double binSum(const float* power, int bins, double binHz, double lowHz, double highHz) noexcept;

// Mean square of the part of the signal between two frequencies, from a
// PowerSpectrum.
double bandPower(const float* power, int bins, double binHz, double lowHz, double highHz) noexcept;

// Third-octave bands, 20 Hz to 20 kHz. Band 17 is 1 kHz.
inline constexpr int kNumThirds = 31;
using Thirds = std::array<float, kNumThirds>;
inline double thirdHz(int band) noexcept { return 1000.0 * std::exp2((band - 17) / 3.0); }
inline int thirdAt(double hz) noexcept {
  return std::clamp(static_cast<int>(std::lround(3.0 * std::log2(hz / 1000.0))) + 17, 0, kNumThirds - 1);
}
std::array<double, kNumThirds> thirdPowers(const float* power, int bins, double binHz) noexcept;

// Broadband noise under whatever is sounding, as a mean square. Each stretch
// of the spectrum is read at its quieter bins, which a few partials cannot
// move. While a dense chord rings this is an upper limit, not the hiss alone,
// and beside a loud steady tone it reaches about 70 dB down.
double noisePower(const float* power, int bins, double binHz);

struct Harmonics {
  static constexpr int kMax = 16;
  float fundamentalHz{0.0f};      // 0 = no steady pitch
  float clarity{0.0f};            // 0..1, how periodic the signal is
  // Harmonics that fit under the top of the band. 0 when the pitch is clear
  // but its fundamental is over 60 dB weaker than the partials above it:
  // then there is nothing to measure them against.
  int count{0};
  std::array<float, kMax> hz{};   // measured, so a stiff string's stretch shows
  std::array<float, kMax> db{};   // relative to the fundamental
  float fundamentalDb{kSilenceDb};
  // Root sum of harmonics 2 to 16 against the fundamental. It is distortion
  // only when a pure tone went in; a guitar string has harmonics of its own.
  std::optional<float> thdPercent;
  std::optional<float> oddEvenDb;  // harmonics 3, 5, 7... against 2, 4, 6...; empty for a pure tone
};

// `r` is scratch for size()/4 + 1 values.
Harmonics findHarmonics(PowerSpectrum& spectrum, const float* power, double sampleRate, float* r);

}  // namespace resoniq
