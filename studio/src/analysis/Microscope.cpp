#include "studio/analysis/Microscope.h"

namespace resoniq {

namespace {
constexpr double kQuietest = 1e-9;  // mean square, -90 dBFS RMS: below it nothing is playing
}

void Microscope::prepare(double newSampleRate) {
  sampleRate = newSampleRate;
  const int order = PowerSpectrum::orderFor(sampleRate);
  spectrum = std::make_unique<PowerSpectrum>(order);
  const int size = spectrum->size(), bins = spectrum->bins();
  hop = size / 8;
  // Two seconds: a busy interface may miss many timer ticks before it costs
  // a measurement.
  tap.prepare(static_cast<int>(sampleRate * 2.0));
  for (auto& h : history) h.assign(static_cast<std::size_t>(size), 0.0f);
  frame.assign(static_cast<std::size_t>(bins), 0.0f);
  smoothed = smoothedReference = held = frame;
  scratch.assign(static_cast<std::size_t>(size / 4 + 1), 0.0f);
  quiet.reserve(kSteps);
  loudness.prepare(sampleRate);
  stepLength = static_cast<int>(std::lround(sampleRate / 10.0));

  const double width = sampleRate / size, edge = std::pow(1000.0, 0.5 / (kBins - 1));
  for (int b = 0; b < kBins; ++b) {
    const double low = binHz(b) / edge / width, high = binHz(b) * edge / width;
    auto& r = ranges[static_cast<std::size_t>(b)];
    r = {static_cast<int>(std::ceil(low)), static_cast<int>(std::floor(high)), -1.0f};
    if (r.first > r.last) {  // finer than the FFT down here: read between two of its bins
      const double at = binHz(b) / width;
      r.first = static_cast<int>(at);
      r.last = r.first + 1;
      r.mix = static_cast<float>(at - r.first);
    }
    r.last = std::min(r.last, bins - 1);
    r.first = std::min(r.first, r.last);
  }
  clear();
}

void Microscope::setEnabled(bool on) noexcept {
  if (on && !tap.isEnabled()) restart.store(true);
  tap.setEnabled(on);
}

void Microscope::clear() {
  for (auto& h : history) std::fill(h.begin(), h.end(), 0.0f);
  waiting = inStep = stepsSeen = 0;
  seen = 0;
  averaging = false;
  step = {};
  now = {};
  now.spectrumDb.fill(kSilenceDb);
  for (auto& t : truePeak) t.reset();
  clearHolds();
}

void Microscope::clearHolds() {
  std::fill(held.begin(), held.end(), 0.0f);
  now.peakHoldDb.fill(kSilenceDb);
  maxTruePeak = 0.0f;
  now.maxTruePeakDb.reset();
  loudness.reset();
}

bool Microscope::update() {
  if (spectrum == nullptr) return false;
  bool changed = false;
  if (restart.exchange(false)) {
    // What the ring still holds is from before it was turned off.
    std::array<float*, AudioTap::kChannels> out;
    for (std::size_t c = 0; c < out.size(); ++c) out[c] = history[c].data();
    while (tap.read(out.data(), hop) > 0) {}
    clear();
    changed = true;
  }
  if (resetRequested.exchange(false)) {
    clearHolds();
    changed = true;
  }
  if (tap.channels() != channels) {
    channels = tap.channels();
    clear();
  }
  for (;;) {
    // New samples go to the end of the history, which slides one hop at a time.
    std::array<float*, AudioTap::kChannels> out;
    for (std::size_t c = 0; c < out.size(); ++c)
      out[c] = history[c].data() + spectrum->size() - hop + waiting;
    const int got = tap.read(out.data(), hop - waiting);
    if (got == 0) break;
    consume(got);
    waiting += got;
    if (waiting < hop) break;
    analyse();
    for (auto& h : history) std::copy(h.begin() + hop, h.end(), h.begin());
    waiting = 0;
    changed = true;
  }
  now.droppedSamples = tap.dropped();
  return changed;
}

void Microscope::consume(int n) {
  const int from = spectrum->size() - hop + waiting;
  std::array<const float*, 2> in{};
  for (std::size_t c = 0; c < history.size(); ++c) {
    float* data = history[c].data() + from;
    for (int i = 0; i < n; ++i)
      if (!std::isfinite(data[i])) {
        data[i] = 0.0f;
        if (static_cast<int>(c) < channels) ++now.invalidSamples;
      }
    if (c < 2) in[c] = data;
  }
  seen += n;
  loudness.process(in.data(), channels, n);
  for (int done = 0; done < n;) {
    const int length = std::min(n - done, stepLength - inStep);
    for (std::size_t c = 0; c < static_cast<std::size_t>(channels); ++c) {
      const float* x = in[c] + done;
      double square = 0.0, sum = 0.0;
      for (int i = 0; i < length; ++i) {
        square += static_cast<double>(x[i]) * x[i];
        sum += x[i];
        step.peak = std::max(step.peak, std::abs(x[i]));
      }
      step.square[c] += square;
      step.sum[c] += sum;
      step.truePeak = std::max(step.truePeak, truePeak[c].process(x, length));
    }
    if (channels == 2)
      for (int i = done; i < done + length; ++i) step.cross += static_cast<double>(in[0][i]) * in[1][i];
    done += length;
    inStep += length;
    if (inStep == stepLength) {
      steps[static_cast<std::size_t>(stepsSeen % kSteps)] = step;
      if (++stepsSeen == 1'000'000'000) stepsSeen = 2 * kSteps;
      maxTruePeak = std::max(maxTruePeak, step.truePeak);
      step = {};
      inStep = 0;
      measureLevels();
    }
  }
}

void Microscope::measureLevels() {
  constexpr int kWindow = 4;  // 400 ms
  now.momentaryLufs = loudness.momentary();
  now.shortTermLufs = loudness.shortTerm();
  now.integratedLufs = loudness.integrated();
  if (stepsSeen < kWindow) return;

  Step w;
  for (int i = 1; i <= kWindow; ++i) {
    const auto& s = steps[stepAt(i)];
    for (std::size_t c = 0; c < 2; ++c) {
      w.square[c] += s.square[c];
      w.sum[c] += s.sum[c];
    }
    w.cross += s.cross;
    w.peak = std::max(w.peak, s.peak);
    w.truePeak = std::max(w.truePeak, s.truePeak);
  }
  const double n = static_cast<double>(stepLength) * kWindow;
  std::array<double, 2> mean{}, ms{};
  for (std::size_t c = 0; c < 2; ++c) {
    mean[c] = w.sum[c] / n;
    ms[c] = std::max(0.0, w.square[c] / n - mean[c] * mean[c]);
  }
  now.dcOffset = static_cast<float>(std::abs(mean[0]) > std::abs(mean[1]) ? mean[0] : mean[1]);
  const double power = (ms[0] + ms[1]) / channels;
  now.hasSignal = power > kQuietest && seen >= spectrum->size();
  now.rmsDb = now.peakDb = now.truePeakDb = now.crestDb = now.dynamicRangeDb = {};
  now.correlation = now.width = now.balanceDb = {};
  if (w.peak > 0.0f) {
    now.peakDb = gainToDb(w.peak);
    now.truePeakDb = gainToDb(w.truePeak);
    now.maxTruePeakDb = gainToDb(maxTruePeak);
  }
  if (!now.hasSignal) return;
  now.rmsDb = powerToDb(power);
  now.crestDb = *now.peakDb - *now.rmsDb;

  if (channels == 2) {
    const double cross = w.cross / n - mean[0] * mean[1];
    if (std::min(ms[0], ms[1]) > kQuietest)
      now.correlation = static_cast<float>(std::clamp(cross / std::sqrt(ms[0] * ms[1]), -1.0, 1.0));
    now.width = static_cast<float>(std::clamp((ms[0] + ms[1] - 2.0 * cross) / (2.0 * (ms[0] + ms[1])), 0.0, 1.0));
    now.balanceDb = powerToDb(ms[1]) - powerToDb(ms[0]);
  }

  quiet.clear();
  for (int i = 1; i <= std::min(stepsSeen, kSteps); ++i) {
    const auto& s = steps[stepAt(i)];
    const double level = (s.square[0] + s.square[1]) / (channels * stepLength);
    if (level > 1e-7) quiet.push_back(powerToDb(level));  // -70 dBFS
  }
  if (quiet.size() >= 30) {  // 3 s of playing
    std::sort(quiet.begin(), quiet.end());
    now.dynamicRangeDb = quiet[quiet.size() * 95 / 100] - quiet[quiet.size() / 10];
  }
}

void Microscope::toDisplay(const std::vector<float>& power, std::array<float, kBins>& out) const {
  const int bins = static_cast<int>(power.size());
  // Three neighbours hold a steady share of a sine's Hann peak, so its level
  // reads the same wherever it falls between bins.
  const auto level = [&](int k) {
    return (power[static_cast<std::size_t>(std::max(0, k - 1))] + power[static_cast<std::size_t>(k)] +
            power[static_cast<std::size_t>(std::min(bins - 1, k + 1))]) / 1.5f;
  };
  for (std::size_t b = 0; b < out.size(); ++b) {
    const auto& r = ranges[b];
    float value = 0.0f;
    if (r.mix >= 0.0f)
      value = level(r.first) * (1.0f - r.mix) + level(r.last) * r.mix;
    else
      for (int k = r.first; k <= r.last; ++k) value = std::max(value, level(k));
    out[b] = powerToDb(value);
  }
}

void Microscope::analyse() {
  if (seen < spectrum->size()) return;
  const bool compare = tap.hasReference();
  if (compare != comparing) averaging = false;  // both points must average the same stretch
  comparing = compare;
  // 150 ms, long enough to read and short enough to follow a phrase.
  const float keep = averaging ? static_cast<float>(std::exp(-hop / (0.15 * sampleRate))) : 0.0f;
  const double width = sampleRate / spectrum->size();
  // Channels are averaged as power. A mono sum would show their cancellation
  // as a hole in the tone.
  std::array<std::vector<float>*, 2> averages{&smoothed, &smoothedReference};
  Harmonics harmonics;
  double noiseNow = 0.0;
  for (std::size_t point = 0; point < (compare ? 2u : 1u); ++point) {
    auto& average = *averages[point];
    for (auto& v : average) v *= keep;
    for (std::size_t c = 0; c < static_cast<std::size_t>(channels); ++c) {
      spectrum->compute(history[2 * point + c].data(), frame.data());
      juce::FloatVectorOperations::addWithMultiply(average.data(), frame.data(), (1.0f - keep) / static_cast<float>(channels),
                                                   spectrum->bins());
      if (point == 0) {
        noiseNow += noisePower(frame.data(), spectrum->bins(), width) / channels;
        const auto h = findHarmonics(*spectrum, frame.data(), sampleRate, scratch.data());
        if (h.clarity > harmonics.clarity) harmonics = h;
      }
    }
  }
  noise = keep * noise + (1.0 - keep) * noiseNow;
  averaging = true;
  juce::FloatVectorOperations::max(held.data(), held.data(), smoothed.data(), spectrum->bins());
  toDisplay(smoothed, now.spectrumDb);
  toDisplay(held, now.peakHoldDb);

  now.harmonics.reset();
  now.noiseFloorDb.reset();
  now.transferDb.fill({});
  if (now.hasSignal) {
    if (harmonics.fundamentalHz > 0.0f) now.harmonics = harmonics;
    now.noiseFloorDb = powerToDb(noise);
    if (compare) {
      std::array<float, kBins> reference;
      toDisplay(smoothedReference, reference);
      // A frequency that never went in has no gain to report.
      const float floor = std::max(-120.0f, *std::max_element(reference.begin(), reference.end()) - 80.0f);
      for (std::size_t b = 0; b < reference.size(); ++b)
        if (reference[b] > floor) now.transferDb[b] = now.spectrumDb[b] - reference[b];
    }
  }

  const float* left = history[0].data() + spectrum->size();
  const float* right = history[1].data() + spectrum->size();
  const int stride = std::max(1, static_cast<int>(sampleRate * 0.04 / kTracePoints));  // 40 ms of movement
  for (int i = 0; i < kTracePoints; ++i) {
    const int back = (kTracePoints - i) * stride;
    now.trace[static_cast<std::size_t>(i)] = {(*(left - back) - *(right - back)) * 0.70710678f,
                                              (*(left - back) + *(right - back)) * 0.70710678f};
  }
}

}  // namespace resoniq
