#include "studio/analysis/ToneMatch.h"

#include "studio/analysis/Loudness.h"

namespace resoniq {

namespace {

constexpr double kLeastSeconds = 1.0;    // of playing; under this there is nothing to average
constexpr double kPlentySeconds = 10.0;  // from here on length no longer limits confidence

float clamp01(double x) noexcept { return static_cast<float>(std::clamp(x, 0.0, 1.0)); }

template <typename T>
T median(std::vector<T> v) {
  const auto middle = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), middle, v.end());
  return *middle;
}

// juce::String(v, 0) writes every decimal there is.
juce::String text(double value, int decimals = 1) { return decimals > 0 ? juce::String(value, decimals) : juce::String(juce::roundToInt(value)); }

juce::AudioBuffer<float> clean(const juce::AudioBuffer<float>& in) {
  juce::AudioBuffer<float> out(std::clamp(in.getNumChannels(), 1, 2), in.getNumSamples());
  out.clear();
  for (int c = 0; c < std::min(2, in.getNumChannels()); ++c) {
    const float* from = in.getReadPointer(c);
    float* to = out.getWritePointer(c);
    for (int i = 0; i < in.getNumSamples(); ++i) to[i] = std::isfinite(from[i]) ? from[i] : 0.0f;
  }
  return out;
}

// A mono recording comes out of both speakers, so it counts as two channels:
// otherwise the same take would read 3 LU apart in mono and stereo.
float loudness(const juce::AudioBuffer<float>& audio, double sampleRate) {
  LoudnessMeter meter;
  meter.prepare(sampleRate);
  const float* both[]{audio.getReadPointer(0), audio.getReadPointer(audio.getNumChannels() - 1)};
  meter.process(both, 2, audio.getNumSamples());
  return meter.integrated().value_or(kSilenceDb);
}

// Share of the third octaves from 500 Hz to 8 kHz that hold a partial within
// 40 dB of the strongest one anywhere. Saturation adds partials up there and
// holds them up as the note fades. Counting bands and not partials keeps
// the pitch, and whether only odd harmonics appear, out of it.
float density(const std::vector<float>& power, double binHz) {
  const auto at = [&](double hz) {  // a recording may end below 8 kHz
    return power.begin() + std::min(static_cast<std::ptrdiff_t>(hz / binHz), static_cast<std::ptrdiff_t>(power.size()));
  };
  const float limit = *std::max_element(at(60.0), at(12000.0)) * 1e-4f;
  const double edge = std::exp2(1.0 / 6.0);
  const int first = thirdAt(500.0), last = thirdAt(8000.0);
  int filled = 0;
  for (int b = first; b <= last; ++b)
    filled += std::any_of(at(thirdHz(b) / edge), at(thirdHz(b) * edge), [limit](float p) { return p > limit; });
  return static_cast<float>(filled) / static_cast<float>(last - first + 1);
}

// What is left after a note is stopped dead. A ringing string fades from its
// own level without a drop, and is left alone.
std::optional<ToneProfile::Room> measureRoom(const juce::AudioBuffer<float>& audio, double sampleRate) {
  const int hop = static_cast<int>(sampleRate * 0.005), frames = audio.getNumSamples() / hop - 1;
  const int drop = 12;  // 60 ms
  if (frames < 4 * drop) return {};
  std::vector<float> level(static_cast<std::size_t>(frames));
  for (int f = 0; f < frames; ++f) {
    double sum = 0.0;
    for (int c = 0; c < audio.getNumChannels(); ++c) {
      const float* x = audio.getReadPointer(c, f * hop);
      for (int i = 0; i < 2 * hop; ++i) sum += static_cast<double>(x[i]) * x[i];
    }
    level[static_cast<std::size_t>(f)] = powerToDb(sum / (2.0 * hop * audio.getNumChannels()));
  }
  auto sorted = level;
  std::sort(sorted.begin(), sorted.end());
  const float loud = sorted[sorted.size() * 95 / 100];
  const float floor = std::max(sorted[sorted.size() / 50], loud - 60.0f) + 6.0f;  // 6 dB clear of the noise

  ToneProfile::Room room;
  std::vector<float> decays, levels;
  const auto at = [&](int f) { return level[static_cast<std::size_t>(f)]; };
  for (int s = 1; s + 2 * drop < frames; ++s) {
    const bool stops = at(s) > loud - 20.0f && at(s) > at(s - 1) - 1.0f && at(s + 1) < at(s) - 1.0f &&
                       at(s + drop) < at(s) - 8.0f && at(s + 2 * drop) < at(s) - 8.0f;
    if (!stops) continue;
    ++room.noteOffs;
    // A straight line through the tail, in dB, until it meets the noise or
    // the next note.
    double n = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    float lowest = at(s + drop);
    int f = s + drop;
    for (; f < std::min(frames, s + 300) && at(f) > floor && at(f) < lowest + 6.0f; ++f) {
      lowest = std::min(lowest, at(f));
      const double x = (f - s) * 0.005, y = at(f) - at(s);
      n += 1.0; sx += x; sy += y; sxx += x * x; sxy += x * y;
    }
    if (n >= 20.0) {
      const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
      if (slope < -6.0 && at(s + drop) - lowest > 6.0f) {
        decays.push_back(static_cast<float>(-60.0 / slope));
        levels.push_back(static_cast<float>((sy - slope * sx) / n));
      }
    }
    s = std::max(s + drop, f - 1);
  }
  if (room.noteOffs < 2) return {};
  if (static_cast<int>(decays.size()) * 2 > room.noteOffs) {
    room.decaySeconds = median(decays);
    room.levelDb = median(levels);
  }
  return room;
}

// Median crest factor and harmonic density of the stretches that play.
void measureDynamics(const juce::AudioBuffer<float>& audio, double sampleRate, ToneProfile& out) {
  PowerSpectrum spectrum(PowerSpectrum::orderFor(sampleRate));
  const int size = spectrum.size();
  std::vector<float> power(static_cast<std::size_t>(spectrum.bins())), sum(power.size());
  struct Frame { float level, crest, density; };
  std::vector<Frame> frames;
  for (int start = 0; start + size <= audio.getNumSamples(); start += size / 2) {
    double square = 0.0;
    float peak = 0.0f;
    std::fill(sum.begin(), sum.end(), 0.0f);
    for (int c = 0; c < audio.getNumChannels(); ++c) {
      const float* x = audio.getReadPointer(c, start);
      for (int i = 0; i < size; ++i) {
        square += static_cast<double>(x[i]) * x[i];
        peak = std::max(peak, std::abs(x[i]));
      }
      spectrum.compute(x, power.data());
      for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += power[k];
    }
    const float level = powerToDb(square / (size * audio.getNumChannels()));
    if (level > -65.0f)
      frames.push_back({level, gainToDb(peak) - level, density(sum, sampleRate / size)});
  }
  if (frames.empty()) return;
  std::vector<float> levels, crests, densities;
  for (const auto& f : frames) levels.push_back(f.level);
  std::sort(levels.begin(), levels.end());
  const float gate = levels[levels.size() * 95 / 100] - 25.0f;
  for (const auto& f : frames)
    if (f.level > gate) {
      crests.push_back(f.crest);
      densities.push_back(f.density);
    }
  out.crestDb = median(crests);
  out.harmonicDensity = median(densities);
}

ToneProfile profile(const juce::AudioBuffer<float>& audio, double sampleRate) {
  ToneProfile out;
  PowerSpectrum spectrum(PowerSpectrum::orderFor(sampleRate));
  const int size = spectrum.size(), channels = audio.getNumChannels(), samples = audio.getNumSamples();
  std::vector<float> power(static_cast<std::size_t>(spectrum.bins()));

  // Half-overlapped frames, each reduced to its bands at once.
  struct Frame { std::array<double, kNumThirds> bands{}; double total{0.0}; };
  std::vector<Frame> frames;
  std::vector<double> totals;
  for (int start = 0; start + size <= samples; start += size / 2) {
    Frame f;
    for (int c = 0; c < channels; ++c) {
      spectrum.compute(audio.getReadPointer(c, start), power.data());
      const auto bands = thirdPowers(power.data(), spectrum.bins(), sampleRate / size);
      for (std::size_t b = 0; b < bands.size(); ++b) {
        f.bands[b] += bands[b] / channels;
        f.total += bands[b] / channels;
      }
    }
    totals.push_back(f.total);
    frames.push_back(f);
  }
  if (frames.empty()) return out;
  std::sort(totals.begin(), totals.end());
  const double gate = std::max(3e-7, totals[totals.size() * 95 / 100] * 3e-4);  // -65 dBFS, or 35 dB under the loud parts
  frames.erase(std::remove_if(frames.begin(), frames.end(), [gate](const Frame& f) { return f.total < gate; }), frames.end());
  out.activeSeconds = static_cast<double>(frames.size()) * size / 2 / sampleRate;
  if (out.activeSeconds < kLeastSeconds) return out;

  Frame whole;
  for (const auto& f : frames)
    for (std::size_t b = 0; b < f.bands.size(); ++b) whole.bands[b] += f.bands[b];
  const double loudest = *std::max_element(whole.bands.begin(), whole.bands.end());
  int lowest = 0;
  while (whole.bands[static_cast<std::size_t>(lowest)] < loudest * 0.03) ++lowest;
  out.bassEdgeHz = static_cast<float>(thirdHz(lowest) / std::exp2(1.0 / 6.0));

  const auto average = [](auto first, auto last) {
    Frame sum;
    for (auto f = first; f != last; ++f)
      for (std::size_t b = 0; b < sum.bands.size(); ++b) sum.bands[b] += f->bands[b];
    // Blur by a neighbour either side, so one held note does not read as a
    // boost of the third octave it falls in.
    Thirds db;
    double total = 0.0;
    for (const double p : sum.bands) total += p;
    for (std::size_t b = 0; b < db.size(); ++b) {
      const double below = sum.bands[b > 0 ? b - 1 : b], above = sum.bands[b + 1 < db.size() ? b + 1 : b];
      db[b] = powerToDb((below + 2.0 * sum.bands[b] + above) / 4.0 / total);
    }
    return db;
  };
  out.bandDb = average(frames.begin(), frames.end());

  // The same average over eight passages shows how far to trust it.
  const std::size_t passages = std::min<std::size_t>(8, frames.size() / 2);
  std::vector<Thirds> each;
  for (std::size_t p = 0; p < passages; ++p) {
    const auto from = [&](std::size_t i) { return frames.begin() + static_cast<std::ptrdiff_t>(frames.size() * i / passages); };
    each.push_back(average(from(p), from(p + 1)));
  }
  for (std::size_t b = 0; b < out.bandDb.size(); ++b) {
    double mean = 0.0, square = 0.0;
    for (const auto& e : each) mean += e[b] / static_cast<double>(passages);
    for (const auto& e : each) square += (e[b] - mean) * (e[b] - mean);
    out.spreadDb[b] = static_cast<float>(std::sqrt(square / static_cast<double>((passages - 1) * passages)));
  }

  out.loudnessLufs = loudness(audio, sampleRate);
  if (channels == 2) {
    double side = 0.0, both = 0.0;
    const float *l = audio.getReadPointer(0), *r = audio.getReadPointer(1);
    for (int i = 0; i < samples; ++i) {
      side += 0.5 * (static_cast<double>(l[i]) - r[i]) * (static_cast<double>(l[i]) - r[i]);
      both += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
    }
    if (both > 0.0) out.width = static_cast<float>(side / both);
  }
  measureDynamics(audio, sampleRate, out);
  out.room = measureRoom(audio, sampleRate);
  return out;
}

// --- Fitting the EQ ---------------------------------------------------------

struct Fit {
  EqBands bands;
  double errorDb{0.0}, worstDb{0.0};  // RMS and largest miss, weighted by confidence
};

// Damped least squares (Levenberg-Marquardt) over the gain, frequency and Q
// of every band. Each setting is tied by a light spring to where it stands
// now, so the fit moves only what the measurement calls for and always lands
// in the same place.
Fit fitEq(const EqBands& start, const Thirds& target, const std::array<float, kNumThirds>& weight, double sampleRate,
          const std::array<bool, 6>& frozen = {}) {
  constexpr int kParams = 18, kRows = 2 * kNumThirds + 18;
  using Params = std::array<double, kParams>;
  using Rows = std::array<double, kRows>;
  Params origin{}, p;
  for (std::size_t i = 0; i < 6; ++i) {
    origin[3 * i] = start[i].gainDb;
    origin[3 * i + 1] = std::log2(start[i].hz);
    origin[3 * i + 2] = std::log2(start[i].q);
  }
  std::array<double, kNumThirds> before;
  for (int b = 0; b < kNumThirds; ++b) before[static_cast<std::size_t>(b)] = eqGainDb(start, thirdHz(b), sampleRate);
  p = origin;

  const auto toBands = [&](const Params& v) {
    EqBands out = start;
    for (std::size_t i = 0; i < 6; ++i) {
      out[i].gainDb = static_cast<float>(v[3 * i]);
      out[i].hz = static_cast<float>(std::exp2(v[3 * i + 1]));
      out[i].q = static_cast<float>(std::exp2(v[3 * i + 2]));
    }
    return out;
  };
  const auto limit = [&](Params& v) {
    for (std::size_t i = 0; i < 6; ++i) {
      const double hz = origin[3 * i + 1], q = origin[3 * i + 2];
      v[3 * i] = std::clamp<double>(v[3 * i], -EqBand::kMaxGainDb, EqBand::kMaxGainDb);
      // Two thirds of an octave each way keeps a band in the region its knob
      // stands for.
      v[3 * i + 1] = std::clamp(v[3 * i + 1], std::max<double>(std::log2(EqBand::kMinHz), hz - 0.67),
                                std::min<double>(std::log2(EqBand::kMaxHz), hz + 0.67));
      // Shelves ring above Q 1, and very narrow bells chase single notes.
      const double narrowest = start[i].type == EqBand::Type::bell ? 3.0 : 1.0;
      v[3 * i + 2] = std::clamp(v[3 * i + 2], std::min(q, std::log2(0.5)), std::max(q, std::log2(narrowest)));
    }
  };
  const auto residuals = [&](const Params& v) {
    Rows r{};
    const auto bands = toBands(v);
    std::array<EqFilter, 6> filters;
    for (std::size_t i = 0; i < 6; ++i) filters[i] = EqFilter(bands[i], sampleRate);
    for (int b = 0; b < kNumThirds; ++b) {
      const auto i = static_cast<std::size_t>(b);
      double gain = 0.0;
      for (const auto& f : filters) gain += f.gainDb(thirdHz(b), sampleRate);
      r[i] = weight[i] * (gain - target[i]);
      // Where nothing could be measured, change as little as possible.
      r[kNumThirds + i] = 0.15 * (1.0 - weight[i]) * (gain - before[i]);
    }
    for (std::size_t i = 0; i < 6; ++i) {
      r[2 * kNumThirds + 3 * i] = 0.03 * (v[3 * i] - origin[3 * i]);
      r[2 * kNumThirds + 3 * i + 1] = 0.5 * (v[3 * i + 1] - origin[3 * i + 1]);
      r[2 * kNumThirds + 3 * i + 2] = 0.4 * (v[3 * i + 2] - origin[3 * i + 2]);
    }
    return r;
  };
  const auto cost = [](const Rows& r) {
    double sum = 0.0;
    for (const double x : r) sum += x * x;
    return sum;
  };

  auto r = residuals(p);
  double best = cost(r), damping = 1e-3;
  for (int round = 0; round < 60 && damping < 1e8; ++round) {
    std::array<Rows, kParams> slope;
    for (std::size_t j = 0; j < kParams; ++j) {
      slope[j].fill(0.0);
      if (frozen[j / 3]) continue;
      auto nudged = p;
      nudged[j] += 1e-3;
      const auto moved = residuals(nudged);
      for (std::size_t i = 0; i < kRows; ++i) slope[j][i] = (moved[i] - r[i]) / 1e-3;
    }
    std::array<std::array<double, kParams + 1>, kParams> m{};
    for (std::size_t a = 0; a < kParams; ++a) {
      for (std::size_t b = 0; b < kParams; ++b)
        for (std::size_t i = 0; i < kRows; ++i) m[a][b] += slope[a][i] * slope[b][i];
      for (std::size_t i = 0; i < kRows; ++i) m[a][kParams] -= slope[a][i] * r[i];
    }
    bool better = false;
    while (!better && damping < 1e8) {
      auto s = m;
      for (std::size_t a = 0; a < kParams; ++a) s[a][a] += damping * (m[a][a] + 1e-6);
      // The damped matrix is positive definite, so plain elimination is safe.
      for (std::size_t a = 0; a < kParams; ++a)
        for (std::size_t b = a + 1; b < kParams; ++b) {
          const double factor = s[b][a] / s[a][a];
          for (std::size_t c = a; c <= kParams; ++c) s[b][c] -= factor * s[a][c];
        }
      auto next = p;
      std::array<double, kParams> move{};
      for (std::size_t a = kParams; a-- > 0;) {
        double sum = s[a][kParams];
        for (std::size_t c = a + 1; c < kParams; ++c) sum -= s[a][c] * move[c];
        move[a] = sum / s[a][a];
        next[a] += move[a];
      }
      limit(next);
      const auto tried = residuals(next);
      if (const double now = cost(tried); now < best) {
        const bool settled = best - now < 1e-7 * best;
        p = next;
        r = tried;
        best = now;
        damping = std::max(1e-7, damping * 0.2);
        better = true;
        if (settled) damping = 1e9;
      } else {
        damping *= 5.0;
      }
    }
  }

  Fit out;
  out.bands = toBands(p);
  double sum = 0.0, weights = 0.0;
  for (std::size_t i = 0; i < kNumThirds; ++i) {
    sum += r[i] * r[i];
    weights += weight[i] * weight[i];
    out.worstDb = std::max(out.worstDb, std::abs(r[i]));
  }
  out.errorDb = weights > 0.0 ? std::sqrt(sum / weights) : 0.0;
  return out;
}

// --- Suggestions ------------------------------------------------------------

// Mean difference and confidence where a band of the EQ does most of its work.
struct Around { double difference{0.0}, confidence{0.0}; };
Around around(const ToneMatchResult& m, double centreHz) {
  Around out;
  double weights = 0.0;
  for (int b = 0; b < kNumThirds; ++b) {
    const double octaves = std::abs(std::log2(thirdHz(b) / centreHz));
    if (octaves > 0.7) continue;
    const double w = 1.0 - octaves;
    weights += w;
    out.difference += w * m.differenceDb[static_cast<std::size_t>(b)];
    out.confidence += w * m.bandConfidence[static_cast<std::size_t>(b)];
  }
  if (weights > 0.0) {
    out.difference /= weights;
    out.confidence /= weights;
  }
  return out;
}

// How many dB of extra level into a soft clipper bring this signal's crest
// factor down to `crestDb`. The clipper starts where the signal peaks now.
float driveToReach(const juce::AudioBuffer<float>& audio, double sampleRate, float crestDb) {
  const float peak = audio.getMagnitude(0, audio.getNumSamples());
  if (peak <= 0.0f) return 0.0f;
  float low = 0.0f, high = 12.0f;
  // Ten seconds say as much about dynamics as ten minutes.
  juce::AudioBuffer<float> trial(audio.getNumChannels(), std::min(audio.getNumSamples(), static_cast<int>(10.0 * sampleRate)));
  const auto crestAt = [&](float driveDb) {
    const float gain = dbToGain(driveDb) / peak;
    for (int c = 0; c < trial.getNumChannels(); ++c) {
      const float* from = audio.getReadPointer(c);
      float* to = trial.getWritePointer(c);
      for (int i = 0; i < trial.getNumSamples(); ++i) to[i] = std::tanh(gain * from[i]);
    }
    ToneProfile p;
    measureDynamics(trial, sampleRate, p);
    return p.crestDb;
  };
  const float relief = crestAt(low);  // the clipper itself takes a little off even at rest
  crestDb = std::min(crestDb, relief);
  if (crestAt(high) > crestDb) return high;
  for (int i = 0; i < 6; ++i) {
    const float middle = 0.5f * (low + high);
    (crestAt(middle) > crestDb ? low : high) = middle;
  }
  return 0.5f * (low + high);
}

}  // namespace

ToneProfile profileTone(const juce::AudioBuffer<float>& audio, double sampleRate) { return profile(clean(audio), sampleRate); }

ToneMatchResult matchTone(const juce::AudioBuffer<float>& referenceIn, double referenceRate,
                          const juce::AudioBuffer<float>& playerIn, double playerRate, const EqBands& playerEq) {
  ToneMatchResult m;
  m.currentEq = m.suggestedEq = playerEq;
  if (!(std::min(referenceRate, playerRate) >= 8000.0)) {
    m.problem = "The sample rate must be at least 8 kHz";
    return m;
  }
  const auto reference = clean(referenceIn);
  auto player = clean(playerIn);
  m.reference = profile(reference, referenceRate);
  m.player = profile(player, playerRate);
  const auto tooShort = [](const ToneProfile& p, const char* whose) {
    return juce::String(whose) + " has " + text(p.activeSeconds) + " s of playing in it; at least " +
           text(kLeastSeconds, 0) + " s is needed";
  };
  if (m.reference.activeSeconds < kLeastSeconds || m.reference.loudnessLufs <= kSilenceDb) {
    m.problem = tooShort(m.reference, "The reference");
    return m;
  }
  if (m.player.activeSeconds < kLeastSeconds || m.player.loudnessLufs <= kSilenceDb) {
    m.problem = tooShort(m.player, "Your recording");
    return m;
  }
  m.enoughSignal = true;

  // How far each band can be trusted: both sides need energy there, and the
  // average must hold still from one passage to the next.
  const auto& a = m.reference;
  const auto& b = m.player;
  const double notes = std::min(a.bassEdgeHz, b.bassEdgeHz);
  const float loudestA = *std::max_element(a.bandDb.begin(), a.bandDb.end());
  const float loudestB = *std::max_element(b.bandDb.begin(), b.bandDb.end());
  for (int i = 0; i < kNumThirds; ++i) {
    const auto k = static_cast<std::size_t>(i);
    m.differenceDb[k] = a.bandDb[k] - b.bandDb[k];
    // Under the lowest note there is only thump and hum to compare.
    if (thirdHz(i) < 0.8 * notes || thirdHz(i) > 0.45 * std::min(referenceRate, playerRate)) continue;
    const double energy = std::min(a.bandDb[k] - loudestA, b.bandDb[k] - loudestB);
    const double wander = std::hypot(a.spreadDb[k], b.spreadDb[k]);
    m.bandConfidence[k] = clamp01((energy + 55.0) / 25.0) * static_cast<float>(1.0 / (1.0 + wander * wander / 4.0));
  }

  // A cut below the notes is judged on its own: there the reference is
  // meant to be empty.
  // Raising every band is the same as raising the level, so the level has to
  // be settled first. The median leaves a single boost looking like one, and
  // not like a cut of everything else.
  std::vector<float> trusted;
  for (std::size_t i = 0; i < kNumThirds; ++i)
    if (m.bandConfidence[i] > 0.3f) trusted.push_back(m.differenceDb[i]);
  const float level = trusted.empty() ? 0.0f : median(trusted);
  Thirds target;
  for (int i = 0; i < kNumThirds; ++i) {
    const auto k = static_cast<std::size_t>(i);
    m.differenceDb[k] -= level;
    target[k] = m.differenceDb[k] + static_cast<float>(eqGainDb(playerEq, thirdHz(i), playerRate));
  }
  auto start = playerEq;
  std::optional<ToneSuggestion> lowCut;
  double rumble = 0.0, rumbleLevel = kSilenceDb;
  int rumbleBands = 0;
  for (int i = thirdAt(30.0); thirdHz(i) < 0.8 * notes; ++i) {
    const auto k = static_cast<std::size_t>(i);
    if (b.bandDb[k] < loudestB - 45.0f) continue;  // nothing audible to remove
    rumble += m.differenceDb[k];
    rumbleLevel = std::max<double>(rumbleLevel, b.bandDb[k] - loudestB);
    ++rumbleBands;
  }
  if (rumbleBands > 0 && rumble / rumbleBands < -6.0 && !playerEq[0].isCut()) {
    double bestCost = 1e30;
    EqBand best{EqBand::Type::lowCut, 40.0f, 0.0f, 0.71f};
    for (double f = 30.0; f <= notes; f *= 1.03) {
      const EqBand trial{EqBand::Type::lowCut, static_cast<float>(f), 0.0f, 0.71f};
      const EqFilter filter(trial, playerRate);
      double cost = 0.0;
      for (int i = thirdAt(30.0); thirdHz(i) < 1.5 * notes; ++i) {
        const auto k = static_cast<std::size_t>(i);
        // Past 24 dB down it no longer matters how far down.
        const double miss = std::max(-24.0f, target[k]) - std::max(-24.0, filter.gainDb(thirdHz(i), playerRate));
        cost += miss * miss;
      }
      if (cost < bestCost) {
        bestCost = cost;
        best = trial;
      }
    }
    start[0] = best;
    ToneSuggestion s;
    s.band = 0;
    s.currentBand = playerEq[0];
    s.suggestedBand = best;
    s.current = 0.0f;
    s.suggested = best.hz;
    s.unit = "Hz";
    s.reason = "Below " + hzText(0.8 * notes) + " the reference is " + text(-rumble / rumbleBands) +
               " dB quieter than you, and neither of you plays notes there";
    s.confidence = clamp01((rumbleLevel + 45.0) / 25.0) * clamp01(-rumble / rumbleBands / 12.0);
    lowCut = s;
  }

  auto fit = fitEq(start, target, m.bandConfidence, playerRate);
  // Leave every band alone that the match does not need, smallest move first.
  std::array<bool, 6> frozen{};
  std::array<std::size_t, 6> order{0, 1, 2, 3, 4, 5};
  const auto full = fit;
  const auto change = [&](std::size_t i) { return std::abs(full.bands[i].gainDb - start[i].gainDb); };
  std::stable_sort(order.begin(), order.end(), [&](std::size_t x, std::size_t y) { return change(x) < change(y); });
  for (const auto i : order) {
    auto fewer = frozen;
    fewer[i] = true;
    const auto simpler = fitEq(start, target, m.bandConfidence, playerRate, fewer);
    if (simpler.worstDb > full.worstDb + 0.75) continue;
    fit = simpler;
    frozen = fewer;
  }
  m.suggestedEq = fit.bands;
  m.fitErrorDb = static_cast<float>(fit.errorDb);

  // --- What limits all of it ---
  const double shortest = std::min(a.activeSeconds, b.activeSeconds);
  double trust = std::min(1.0, shortest / kPlentySeconds);
  if (shortest < 5.0) m.warnings.add("Only " + text(shortest) + " s of playing to compare; ten or more is better");
  const auto share = [](const ToneProfile& p, double low, double high) {
    double sum = 0.0;
    for (int i = 0; i < kNumThirds; ++i)
      if (thirdHz(i) >= low && thirdHz(i) <= high) sum += std::pow(10.0, p.bandDb[static_cast<std::size_t>(i)] / 10.0);
    return static_cast<double>(powerToDb(sum));
  };
  const double sub = share(a, 28.0, 66.0), air = share(a, 9000.0, 17000.0);
  // A guitar or bass on its own has one of these at most.
  if (sub > -20.0 && air > -35.0 && (share(b, 28.0, 66.0) < sub - 8.0 || share(b, 9000.0, 17000.0) < air - 8.0)) {
    trust *= 0.3;
    m.warnings.add("The reference looks like a full mix: " + text(sub, 0) + " dB of its level is under 66 Hz and " +
                   text(air, 0) + " dB above 9 kHz. An isolated guitar gives a far better match");
  }
  double overlap = 0.0;
  for (int i = thirdAt(100.0); i <= thirdAt(5000.0); ++i)
    overlap += static_cast<double>(m.bandConfidence[static_cast<std::size_t>(i)]) / (thirdAt(5000.0) - thirdAt(100.0) + 1);
  if (overlap < 0.4) {
    trust *= clamp01(overlap / 0.4);
    m.warnings.add("The two recordings share little of their range (" + text(100.0 * overlap, 0) +
                   "% between 100 Hz and 5 kHz). Play something closer to the reference");
  }
  if (m.fitErrorDb > 3.0f) {
    trust *= 3.0 / m.fitErrorDb;
    m.warnings.add("The EQ cannot reach this tone: " + text(m.fitErrorDb) + " dB remains on average. Try another amp or cabinet");
  }
  m.confidence = static_cast<float>(trust);

  // --- One suggestion per change worth hearing ---
  if (lowCut) {
    lowCut->suggestedBand = fit.bands[0];
    lowCut->suggested = fit.bands[0].hz;
    lowCut->confidence *= m.confidence;
    m.suggestions.push_back(*lowCut);
  }
  for (std::size_t i = lowCut ? 1 : 0; i < 6; ++i) {
    const auto &now = playerEq[i], &next = fit.bands[i];
    if (now.isCut() || std::abs(next.gainDb - now.gainDb) < 1.0f) {
      m.suggestedEq[i] = now;
      continue;
    }
    const auto near = around(m, next.hz);
    ToneSuggestion s;
    s.band = static_cast<int>(i);
    s.currentBand = now;
    s.suggestedBand = next;
    s.current = now.gainDb;
    s.suggested = next.gainDb;
    s.reason = "Around " + hzText(next.hz) + " the reference is " + text(std::abs(near.difference)) + " dB " +
               (near.difference < 0.0 ? "quieter" : "louder") + " than you at the same loudness";
    s.confidence = static_cast<float>(near.confidence) * m.confidence;
    m.suggestions.push_back(s);
  }

  // Peaks are compared with the EQ change already in, so that brightness is
  // not mistaken for gain.
  auto undo = playerEq, redo = m.suggestedEq;
  for (std::size_t i = 0; i < 6; ++i) {
    undo[i].gainDb = -undo[i].gainDb;
    if (!playerEq[i].isCut()) continue;
    undo[i] = redo[i] = {};  // a cut cannot be undone; it stays as recorded
  }
  applyEq(undo, player, playerRate);
  applyEq(redo, player, playerRate);
  ToneProfile shaped = b;
  measureDynamics(player, playerRate, shaped);
  const float crest = a.crestDb - shaped.crestDb;
  const float fuller = a.harmonicDensity - b.harmonicDensity;
  const bool more = crest < 0.0f;
  if (std::abs(crest) > 1.5f && (more ? fuller > -0.05f : fuller < 0.05f)) {
    ToneSuggestion s;
    s.target = ToneSuggestion::Target::inputGain;
    const float drive = more ? driveToReach(player, playerRate, a.crestDb) : driveToReach(reference, referenceRate, shaped.crestDb);
    s.suggested = more ? drive : -drive;
    s.reason = juce::String("The reference is ") + (more ? "more" : "less") + " compressed: its peaks stand " + text(a.crestDb) +
               " dB above the average, yours " + text(shaped.crestDb) + " dB, and its harmonics fill " +
               text(100.0 * a.harmonicDensity, 0) + "% of the range from 500 Hz to 8 kHz against your " + text(100.0 * b.harmonicDensity, 0) + "%";
    // Playing style moves these too, so this never claims to be sure.
    s.confidence = m.confidence * 0.6f * clamp01(std::abs(crest) / 5.0) * (std::abs(fuller) > 0.05f ? 1.0f : 0.5f);
    m.suggestions.push_back(s);
  }

  if (a.room && b.room) {
    const auto &there = *a.room, &here = *b.room;
    const bool tailThere = there.decaySeconds > 0.15f && there.levelDb > -35.0f;
    const bool tailHere = here.decaySeconds > 0.15f && here.levelDb > -35.0f;
    const bool differs = tailThere != tailHere ||
                         (tailThere && (std::abs(there.levelDb - here.levelDb) > 6.0f ||
                                        std::abs(std::log2(there.decaySeconds / here.decaySeconds)) > 0.6f));
    if (differs) {
      const auto describe = [](const ToneProfile::Room& r, bool tail) {
        return tail ? "leaves a tail " + text(-r.levelDb, 0) + " dB down that takes " + text(r.decaySeconds) + " s to fade"
                    : juce::String("is dry");
      };
      ToneSuggestion s;
      s.target = ToneSuggestion::Target::roomDecay;
      s.unit = "s";
      s.current = tailHere ? here.decaySeconds : 0.0f;
      s.suggested = tailThere ? there.decaySeconds : 0.0f;
      s.reason = "When a note stops the reference " + describe(there, tailThere) + ", yours " + describe(here, tailHere) + " (" +
                 juce::String(there.noteOffs) + " and " + juce::String(here.noteOffs) + " stops measured)";
      s.confidence = m.confidence * 0.8f * clamp01(std::min(there.noteOffs, here.noteOffs) / 6.0);
      m.suggestions.push_back(s);
    }
  }

  if (a.width && std::abs(*a.width - b.width.value_or(0.0f)) > 0.05f) {
    ToneSuggestion s;
    s.target = ToneSuggestion::Target::stereoWidth;
    s.unit = "";
    s.current = b.width.value_or(0.0f);
    s.suggested = *a.width;
    s.reason = "The reference has " + text(100.0 * *a.width, 0) + "% of its energy in the sides, you have " +
               text(100.0 * s.current, 0) + "%";
    s.confidence = m.confidence * 0.8f;
    m.suggestions.push_back(s);
  }

  // Last, because every change above moves the level too.
  const float after = loudness(player, playerRate);
  if (std::abs(a.loudnessLufs - after) > 0.5f) {
    ToneSuggestion s;
    s.target = ToneSuggestion::Target::outputLevel;
    s.suggested = a.loudnessLufs - after;
    s.reason = "The reference plays at " + text(a.loudnessLufs) + " LUFS, you would be at " + text(after) + " LUFS after the EQ";
    s.confidence = m.confidence;
    m.suggestions.push_back(s);
  }
  return m;
}

}  // namespace resoniq
