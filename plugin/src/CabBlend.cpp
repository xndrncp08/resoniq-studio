#include "CabBlend.h"

#include "ChainDomain.h"
#include "ImageGains.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace cab_blend {
namespace {

using Buffer = juce::AudioBuffer<float>;

bool audible(float sample) { return std::abs(sample) >= juce::Decibels::decibelsToGain(-80.0f); }

// Samples before the first audible one in any of the first `numChannels`.
int leadingSilence(const Buffer& file, int numChannels) {
  int lead = file.getNumSamples();
  for (int ch = 0; ch < numChannels; ++ch) {
    const float* x = file.getReadPointer(ch);
    lead = std::min(lead, static_cast<int>(std::find_if(x, x + lead, audible) - x));
  }
  return lead;
}

// `x` later by `samples`, whole and fractional: a windowed sinc 64 taps long,
// flat to 21 kHz. What would ring ahead of the first sample is cut, which
// only an IR with full energy at 24 kHz could notice.
Buffer delayed(const Buffer& x, double samples) {
  constexpr int kHalf = 32;
  constexpr double kBeta = 9.0;  // Kaiser, 90 dB down
  const bool fractional = std::abs(samples - std::round(samples)) > 1.0e-6;
  const int whole = static_cast<int>(fractional ? std::floor(samples) : std::round(samples));
  const double frac = samples - whole;
  const int n = x.getNumSamples();
  Buffer out(x.getNumChannels(), n + whole + (fractional ? kHalf + 1 : 0));
  out.clear();
  if (!fractional) {
    for (int ch = 0; ch < x.getNumChannels(); ++ch)
      out.copyFrom(ch, whole, x, ch, 0, n);
    return out;
  }

  double taps[2 * kHalf], sum = 0.0;
  for (int k = 0; k < 2 * kHalf; ++k) {
    const double t = k - (kHalf - 1) - frac;
    const double u = t / kHalf;
    taps[k] = std::sin(juce::MathConstants<double>::pi * t) / (juce::MathConstants<double>::pi * t) *
              juce::dsp::SpecialFunctions::besselI0(kBeta * std::sqrt(std::max(0.0, 1.0 - u * u)));
    sum += taps[k];
  }
  for (int k = 0; k < 2 * kHalf; ++k) {
    const int at = whole + k - (kHalf - 1);
    const int skip = std::max(0, -at);
    if (skip < n)
      for (int ch = 0; ch < x.getNumChannels(); ++ch)
        out.addFrom(ch, at + skip, x, ch, skip, n - skip, static_cast<float>(taps[k] / sum));
  }
  return out;
}

// One second-order Butterworth section over the kernel, which must already
// have room for its tail.
void filter(Buffer& kernel, const juce::dsp::IIR::Coefficients<double>::Ptr& c) {
  const auto* k = c->getRawCoefficients();  // b0 b1 b2 a1 a2, a0 = 1
  for (int ch = 0; ch < kernel.getNumChannels(); ++ch) {
    float* x = kernel.getWritePointer(ch);
    double s1 = 0.0, s2 = 0.0;
    for (int i = 0; i < kernel.getNumSamples(); ++i) {
      const double in = x[i], out = k[0] * in + s1;
      s1 = k[1] * in - k[3] * out + s2;
      s2 = k[2] * in - k[4] * out;
      x[i] = static_cast<float>(out);
    }
  }
}

// Samples until such a section has rung down by 80 dB.
int ringing(float cutHz) {
  const double decay = juce::MathConstants<double>::twoPi * cutHz * std::sqrt(0.5);
  return static_cast<int>(std::ceil(9.21 / decay * kChainBaseSampleRate));
}

}  // namespace

bool Mic::set(const juce::String& name, const juce::var& value) {
  const double v = value;
  if (!std::isfinite(v))
    return false;
  const auto within = [v](double lo, double hi) { return static_cast<float>(juce::jlimit(lo, hi, v)); };
  if (name == "level") levelDb = within(-60.0, 12.0);
  else if (name == "pan") pan = within(0.0, 1.0);
  else if (name == "delay") delayMs = within(0.0, 50.0);
  else if (name == "lowCut") lowCutHz = v <= 0.0 ? 0.0f : within(20.0, 2000.0);
  else if (name == "highCut") highCutHz = v <= 0.0 ? 0.0f : within(500.0, 20000.0);
  else if (name == "invert") invert = v > 0.5;
  else if (name == "on") on = v > 0.5;
  else if (name == "solo") solo = v > 0.5;
  else return false;
  return true;
}

void Mic::write(juce::DynamicObject& out) const {
  const juce::var values[] = {levelDb, pan, delayMs, lowCutHz, highCutHz, invert, on, solo};
  for (size_t i = 0; i < std::size(kMicControls); ++i)
    out.setProperty(kMicControls[i], values[i]);
}

std::optional<Ir> decode(const std::vector<uint8_t>& fileBytes) {
  juce::AudioFormatManager formats;
  formats.registerBasicFormats();
  const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(
      std::make_unique<juce::MemoryInputStream>(fileBytes.data(), fileBytes.size(), false)));
  if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels <= 0)
    return std::nullopt;

  Ir ir;
  ir.sampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : kChainBaseSampleRate;
  const auto length = static_cast<int>(std::min<juce::int64>(
      reader->lengthInSamples, static_cast<juce::int64>(kMaxIrSeconds * ir.sampleRate)));
  ir.samples.setSize(static_cast<int>(reader->numChannels), length);
  if (!reader->read(&ir.samples, 0, length, 0, true, true))
    return std::nullopt;
  for (int ch = 0; ch < ir.samples.getNumChannels(); ++ch) {
    const float* x = ir.samples.getReadPointer(ch);
    if (!std::all_of(x, x + length, [](float sample) { return std::isfinite(sample); }))
      return std::nullopt;
  }
  ir.unitGain = unitEnergyGain(ir.samples, ir.sampleRate);
  ir.samples.setSize(std::min(2, ir.samples.getNumChannels()), length, true);
  return ir;
}

float unitEnergyGain(const Buffer& samples, double sampleRate) {
  double sumSquares = 0.0;
  for (int ch = 0; ch < samples.getNumChannels(); ++ch) {
    const float* data = samples.getReadPointer(ch);
    for (int i = 0; i < samples.getNumSamples(); ++i)
      sumSquares += static_cast<double>(data[i]) * static_cast<double>(data[i]);
  }

  // The convolver resamples the IR to the base rate (IR convolution always
  // runs there, see ChainBlock::irBaseRateIsland) and, with Normalise::no,
  // scales it by fileRate/baseRate to preserve the filter's magnitude
  // response; the net effect on kernel *energy* is one factor of
  // fileRate/baseRate. Fold that in so the gain matches what the engine
  // actually convolves regardless of the file's sample rate (a no-op for
  // 48 kHz files).
  const double rateScale = sampleRate > 0.0 ? sampleRate / kChainBaseSampleRate : 1.0;
  const double l2norm = std::sqrt(sumSquares * rateScale);
  if (!std::isfinite(l2norm) || l2norm <= 0.0)
    return 1.0f;

  // Attenuation-only unit-energy normalization: the wet path leaves the
  // block at roughly the dry level for cabs and reverbs alike. The 1.0
  // ceiling never boosts a quiet IR; the floor is a safety net against
  // absurdly hot files: -48 dB rather than -24 because a dense
  // multi-second reverb IR peaked at 0 dBFS legitimately carries 25-35 dB
  // more energy than a cab hit.
  return static_cast<float>(
      juce::jlimit(juce::Decibels::decibelsToGain(-48.0), 1.0, 1.0 / l2norm));
}

Buffer baseRateKernel(const Buffer& file, int numChannels, double fileSampleRate, bool trimStart) {
  const int numSamples = file.getNumSamples();
  const int silence = leadingSilence(file, numChannels);
  const int lead = trimStart ? silence : 0;
  int trail = numSamples;
  for (int ch = 0; ch < numChannels; ++ch) {
    const auto rend = std::make_reverse_iterator(file.getReadPointer(ch));
    trail = std::min(trail, static_cast<int>(std::find_if(rend - numSamples, rend, audible) -
                                             (rend - numSamples)));
  }
  Buffer kernel(numChannels, std::max(1, numSamples - lead - trail));
  kernel.clear();
  if (silence < numSamples)
    for (int ch = 0; ch < numChannels; ++ch)
      kernel.copyFrom(ch, 0, file, ch, lead, kernel.getNumSamples());
  const double ratio = fileSampleRate / kChainBaseSampleRate;
  if (!juce::approximatelyEqual(fileSampleRate, kChainBaseSampleRate)) {
    juce::MemoryAudioSource source(kernel, false);
    juce::ResamplingAudioSource resampler(&source, false, numChannels);
    const int resampledSize = juce::roundToInt(juce::jmax(1.0, kernel.getNumSamples() / ratio));
    resampler.setResamplingRatio(ratio);
    resampler.prepareToPlay(resampledSize, fileSampleRate);
    Buffer resampled(numChannels, resampledSize);
    resampler.getNextAudioBlock({&resampled, 0, resampledSize});
    kernel = std::move(resampled);
  }
  kernel.applyGain(static_cast<float>(ratio));
  return kernel;
}

std::vector<Buffer> align(const std::vector<std::optional<Ir>>& irs) {
  constexpr double kNever = 1.0e9;
  double first = kNever;  // seconds
  for (const auto& ir : irs)
    if (ir)
      if (const int lead = leadingSilence(ir->samples, ir->samples.getNumChannels());
          lead < ir->samples.getNumSamples())
        first = std::min(first, lead / ir->sampleRate);
  if (first == kNever)
    first = 0.0;

  std::vector<Buffer> out(irs.size());
  for (size_t i = 0; i < irs.size(); ++i) {
    if (!irs[i])
      continue;
    const Buffer& file = irs[i]->samples;
    const double rate = irs[i]->sampleRate;
    // The next whole sample; the little that is then missing goes back in as
    // a delay (files at different rates start between each other's samples).
    const int start = std::min(file.getNumSamples() - 1,
                               static_cast<int>(std::ceil(first * rate - 1.0e-6)));
    Buffer rest(file.getNumChannels(), file.getNumSamples() - start);
    for (int ch = 0; ch < file.getNumChannels(); ++ch)
      rest.copyFrom(ch, 0, file, ch, start, rest.getNumSamples());
    out[i] = baseRateKernel(rest, rest.getNumChannels(), rate, false);
    if (const double late = (start / rate - first) * kChainBaseSampleRate; late > 1.0e-3)
      out[i] = delayed(out[i], late);
  }
  return out;
}

Kernels blend(const std::vector<Mic>& mics, const std::vector<std::optional<Ir>>& irs) {
  jassert(mics.size() == irs.size());
  const bool anySolo = std::any_of(mics.begin(), mics.end(), [](const Mic& m) { return m.solo; });
  std::vector<Buffer> parts = align(irs);

  int length = 1;
  bool stereo = false;
  for (size_t i = 0; i < parts.size(); ++i) {
    const Mic& mic = mics[i];
    Buffer& part = parts[i];
    if (!mic.on || (anySolo && !mic.solo) || part.getNumSamples() == 0) {
      part.setSize(0, 0);
      continue;
    }
    if (mic.delayMs > 0.0f)
      part = delayed(part, mic.delayMs * 0.001 * kChainBaseSampleRate);
    using Cut = juce::dsp::IIR::Coefficients<double>;
    const int room = (mic.lowCutHz > 0.0f ? ringing(mic.lowCutHz) : 0) +
                     (mic.highCutHz > 0.0f ? ringing(mic.highCutHz) : 0);
    part.setSize(part.getNumChannels(), part.getNumSamples() + room, true, true);
    if (mic.lowCutHz > 0.0f)
      filter(part, Cut::makeHighPass(kChainBaseSampleRate, mic.lowCutHz));
    if (mic.highCutHz > 0.0f)
      filter(part, Cut::makeLowPass(kChainBaseSampleRate, mic.highCutHz));
    length = std::max(length, part.getNumSamples());
    stereo = stereo || part.getNumChannels() > 1 || mic.pan != 0.5f;
  }

  Kernels out;
  out.mono.setSize(1, length);
  out.mono.clear();
  if (stereo) {
    out.stereo.setSize(2, length);
    out.stereo.clear();
  }
  for (size_t i = 0; i < parts.size(); ++i) {
    const Buffer& part = parts[i];
    if (part.getNumSamples() == 0)
      continue;
    const Mic& mic = mics[i];
    const float gain = juce::Decibels::decibelsToGain(mic.levelDb) * irs[i]->unitGain *
                       (mic.invert ? -1.0f : 1.0f);
    out.mono.addFrom(0, 0, part, 0, 0, part.getNumSamples(), gain);
    if (!stereo)
      continue;
    // Constant power, scaled so the centre is what the mono kernel has.
    auto [left, right] = constantPowerPanGains(mic.pan);
    left = mic.pan == 0.5f ? 1.0f : left * juce::MathConstants<float>::sqrt2;
    right = mic.pan == 0.5f ? 1.0f : right * juce::MathConstants<float>::sqrt2;
    out.stereo.addFrom(0, 0, part, 0, 0, part.getNumSamples(), gain * left);
    out.stereo.addFrom(1, 0, part, part.getNumChannels() - 1, 0, part.getNumSamples(), gain * right);
  }
  return out;
}

}  // namespace cab_blend
