#include "TimeStretch.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "studio/practice/Common.h"

namespace resoniq {
using namespace practice;

namespace {
// Seconds of output.
constexpr double kPatience = 0.006;    // this far off its place it starts looking for a good jump
constexpr double kLimit = 0.022;       // and this far off it takes any that leaves attacks alone
constexpr double kLastResort = 0.036;  // and this far off, the best of all
constexpr double kSmallest = 0.006;    // jump
constexpr double kOverlap = 0.012;
constexpr double kJumpOverlap = 0.005;
constexpr double kCheckEvery = 0.006;
constexpr double kLookAhead = 0.030;  // for attacks, when speeding up
constexpr double kLookAheadSlow = 0.012;
constexpr double kOnTime = 0.004;     // how exactly an attack is to be placed
constexpr double kEnergyFrame = 0.002;

constexpr int kKernelSteps = 512;       // table entries per zero crossing
constexpr double kZeroCrossings = 32.0;

double bessel(double x) {
  double sum = 1.0, term = 1.0;
  for (int k = 1; k < 40; ++k) sum += term *= (x / (2.0 * k)) * (x / (2.0 * k));
  return sum;
}

// Correlation of both channels together, 1 for the same sound at any level.
float similarity(const float* al, const float* ar, const float* bl, const float* br, int length) {
  double both = 1.0e-9, first = 1.0e-9, second = 1.0e-9;
  for (int i = 0; i < length; ++i) {
    both += al[i] * bl[i] + ar[i] * br[i];
    first += al[i] * al[i] + ar[i] * ar[i];
    second += bl[i] * bl[i] + br[i] * br[i];
  }
  return static_cast<float>(both / std::sqrt(first * second));
}
}  // namespace

void TimeStretch::Window::need(std::int64_t from, std::int64_t to, int keepBehind, const Reader& produce) {
  if (from >= begin && to <= begin + filled) return;
  const auto capacity = static_cast<std::int64_t>(left.size());
  if (from < begin || from > begin + filled) {
    begin = from - keepBehind;
    filled = 0;
  } else if (to > begin + capacity) {
    const auto shift = std::clamp<std::int64_t>(from - keepBehind - begin, 0, filled);
    std::move(left.begin() + shift, left.begin() + filled, left.begin());
    std::move(right.begin() + shift, right.begin() + filled, right.begin());
    begin += shift;
    filled -= static_cast<int>(shift);
  }
  // Some more than was asked for, so that this does not run for every few frames.
  const int count = static_cast<int>(std::min(capacity, to + 1024 - begin)) - filled;
  produce(begin + filled, count, left.data() + filled, right.data() + filled);
  filled += count;
}

void TimeStretch::prepare(double deviceRate, Reader r) {
  sampleRate = deviceRate;
  reader = std::move(r);
  const auto size = static_cast<size_t>(0.4 * deviceRate) + 4096;
  output.left.assign(size, 0.0f);
  output.right.assign(size, 0.0f);
  const auto overlap = static_cast<size_t>(kOverlap * deviceRate) + 1;
  tailLeft.assign(overlap, 0.0f);
  tailRight.assign(overlap, 0.0f);
  configure(1.0, 0.0, 1.0);
}

void TimeStretch::configure(double speed, double semitones, double rateRatio) {
  const double pitch = std::exp2(semitones / 12.0);
  ratio = pitch * rateRatio;
  stretch = speed / pitch;
  source.filled = output.filled = 0;
  if (std::abs(ratio - 1.0) < 1.0e-9) return;  // passes through

  // Windowed sinc, cut off below whichever of the two rates is lower.
  const double cutoff = 0.95 * std::min(1.0, 1.0 / ratio);
  kernelScale = cutoff * kKernelSteps;
  kernelReach = kZeroCrossings / cutoff;
  kernel.resize(static_cast<size_t>(kZeroCrossings) * kKernelSteps + 2);
  for (size_t i = 0; i < kernel.size(); ++i) {
    const double x = static_cast<double>(i) / kKernelSteps;
    const double edge = std::min(1.0, x / kZeroCrossings);
    const double angle = 3.14159265358979 * x;
    kernel[i] = static_cast<float>(cutoff * (i == 0 ? 1.0 : std::sin(angle) / angle) * bessel(8.0 * std::sqrt(1.0 - edge * edge)) / bessel(8.0));
  }
  const auto size = static_cast<size_t>(4.0 * kernelReach + 0.1 * sampleRate * ratio) + 16384;
  source.left.assign(size, 0.0f);
  source.right.assign(size, 0.0f);
}

void TimeStretch::resample(std::int64_t start, int count, float* left, float* right) {
  constexpr int kChunk = 256;
  for (int done = 0; done < count; done += kChunk) {
    const int n = std::min(kChunk, count - done);
    const double first = static_cast<double>(start + done) * ratio;
    const auto from = static_cast<std::int64_t>(std::floor(first - kernelReach));
    const auto to = static_cast<std::int64_t>(std::ceil(first + n * ratio + kernelReach)) + 1;
    source.need(from, to, static_cast<int>(2.0 * kernelReach), reader);
    for (int i = 0; i < n; ++i) {
      const double at = static_cast<double>(start + done + i) * ratio;
      const auto begin = static_cast<std::int64_t>(std::ceil(at - kernelReach));
      const auto end = static_cast<std::int64_t>(std::floor(at + kernelReach));
      const float *l = source.l(begin), *r = source.r(begin);
      float sumLeft = 0.0f, sumRight = 0.0f;
      for (std::int64_t k = begin; k <= end; ++k, ++l, ++r) {
        const auto place = static_cast<float>(std::abs(static_cast<double>(k) - at) * kernelScale);
        const auto index = static_cast<size_t>(place);
        const float weight = kernel[index] + (kernel[index + 1] - kernel[index]) * (place - static_cast<float>(index));
        sumLeft += *l * weight;
        sumRight += *r * weight;
      }
      left[done + i] = sumLeft;
      right[done + i] = sumRight;
    }
  }
}

void TimeStretch::needOutput(std::int64_t from, std::int64_t to) {
  const auto behind = static_cast<int>(0.1 * sampleRate);
  if (std::abs(ratio - 1.0) < 1.0e-9) output.need(from, to, behind, reader);
  else output.need(from, to, behind, [this](std::int64_t start, int count, float* l, float* r) { resample(start, count, l, r); });
}

void TimeStretch::start(double sourceFrame) {
  origin = sourceFrame / ratio;
  rendered = 0;
  next = std::llround(origin);
  spliceLength = spliceDone = 0;
  untilCheck = 0;
}

void TimeStretch::jump(double sourceFrame) {
  const auto position = std::llround(sourceFrame / ratio);
  spliceTo(position, static_cast<int>(kJumpOverlap * sampleRate));
  origin = sourceFrame / ratio;
  rendered = 0;
}

// Moves on to `position`, crossfading from whatever would have come next.
void TimeStretch::spliceTo(std::int64_t position, int length) {
  std::vector<float> left(tailLeft.size()), right(tailRight.size());
  plain(left.data(), right.data(), length);
  needOutput(position, position + length);
  spliceSimilarity = std::max(0.0f, similarity(left.data(), right.data(), output.l(position), output.r(position), length));
  tailLeft.swap(left);
  tailRight.swap(right);
  spliceLength = length;
  spliceDone = 0;
  next = position;
}

// Sound from `next` on, with no thought for where it should be.
void TimeStretch::plain(float* left, float* right, int frames) {
  needOutput(next, next + frames);
  std::copy_n(output.l(next), frames, left);
  std::copy_n(output.r(next), frames, right);
  for (int i = 0; i < frames && spliceDone < spliceLength; ++i, ++spliceDone) {
    const float in = fadeCurve(static_cast<float>(spliceDone + 1) / static_cast<float>(spliceLength + 1)), fading = 1.0f - in;
    // Keeps the loudness level however alike the two sounds are.
    const float level = 1.0f / std::sqrt(in * in + fading * fading + 2.0f * spliceSimilarity * in * fading);
    const auto at = static_cast<size_t>(spliceDone);
    left[i] = level * (in * left[i] + fading * tailLeft[at]);
    right[i] = level * (in * right[i] + fading * tailRight[at]);
  }
  next += frames;
}

void TimeStretch::render(float* left, float* right, int frames) {
  while (frames > 0) {
    if (untilCheck == 0) {
      if (spliceDone == spliceLength) considerSplice();
      untilCheck = static_cast<int>(kCheckEvery * sampleRate);
    }
    const int n = std::min(frames, untilCheck);
    plain(left, right, n);
    rendered += n;
    untilCheck -= n;
    frames -= n;
    left += n;
    right += n;
  }
}

void TimeStretch::considerSplice() {
  const double off = (static_cast<double>(next) - target()) / sampleRate;  // seconds; ahead of its place when slowed down
  if (std::abs(off) < 0.001) return;

  const auto samples = [this](double seconds) { return static_cast<std::int64_t>(seconds * sampleRate); };
  const auto overlap = samples(kOverlap), limit = samples(kLimit);
  const auto place = std::llround(target());
  // Back from here, or on, to at most the limit beyond its place.
  auto from = off > 0 ? place - limit : next + samples(kSmallest), to = off > 0 ? next - samples(kSmallest) : place + limit;

  const auto frame = static_cast<int>(samples(kEnergyFrame));
  const int before = 20;  // energy frames an attack stands out from: longer than chords take to beat
  const auto begin = std::min(place, next) - 2 * limit - before * frame, end = std::max(place, next) + 2 * limit + overlap + samples(kLookAhead);
  needOutput(begin, end);

  // Attacks: the energy of the fast movements leaps above all there was lately.
  const auto frames = static_cast<size_t>((end - begin) / frame);
  energy.assign(frames, 0.0f);
  attack.assign(frames, false);
  for (size_t f = 0; f < frames; ++f) {
    const auto at = begin + static_cast<std::int64_t>(f) * frame;
    const float *l = output.l(at), *r = output.r(at);
    float sum = 1.0e-8f * static_cast<float>(frame);
    for (int i = 1; i < frame; ++i) {
      const float move = l[i] + r[i] - l[i - 1] - r[i - 1];
      sum += move * move;
    }
    energy[f] = sum;
    if (f < static_cast<size_t>(before)) continue;
    const auto now = energy.begin() + static_cast<std::ptrdiff_t>(f);
    attack[f] = sum > 3.0f * *std::max_element(now - before, now);
  }
  // The first attack from a to b, or -1.
  const auto attackIn = [&](std::int64_t a, std::int64_t b) -> std::int64_t {
    for (auto f = std::max<std::int64_t>(0, (a - begin) / frame); f <= (b - begin) / frame && f < static_cast<std::int64_t>(frames); ++f)
      if (attack[static_cast<size_t>(f)]) return begin + f * frame;
    return -1;
  };

  // The further off, the less choosy.
  const double urgency = (std::abs(off) - kPatience) / (kLimit - kPatience);
  auto aim = place;
  bool aimed = false;
  // Before an attack, jump to where playing on makes it sound exactly on
  // time. It covers the jump, and the next one is not due until it is over.
  const auto ahead = attackIn(next + overlap, next + overlap + samples(stretch < 1.0 ? kLookAheadSlow : kLookAhead));
  if (ahead >= 0) {
    const auto ideal = ahead - std::llround(static_cast<double>(ahead - place) / stretch);
    const auto near = samples(kOnTime);
    if (std::abs(ideal - next) <= near) return;
    if (std::abs(ideal - place) < 2 * limit - near && attackIn(std::min(ideal, next), std::max(ideal, next) + overlap + near) < 0) {
      aimed = true;
      aim = ideal;
      from = ideal - near;
      to = ideal + near;
    }
  }
  // On the other side of its place, where an aimed jump leaves it, it comes
  // back by itself.
  if (!aimed && (urgency < 0.0 || (off > 0.0) != (stretch < 1.0))) return;

  // Look on a coarse grid first: about 12 kHz is plenty to line up waveforms.
  const int coarse = std::max(1, static_cast<int>(sampleRate / 12000.0));
  const auto points = static_cast<size_t>((end - begin) / coarse);
  guide.assign(points, 0.0f);
  for (size_t p = 0; p < points; ++p) {
    const float *l = output.l(begin + static_cast<std::int64_t>(p) * coarse), *r = output.r(begin + static_cast<std::int64_t>(p) * coarse);
    for (int i = 0; i < coarse; ++i) guide[p] += l[i] + r[i];
  }
  const auto length = static_cast<size_t>(overlap / coarse);
  const auto* here = guide.data() + (next - begin) / coarse;
  double hereEnergy = 1.0e-9;
  for (size_t i = 0; i < length; ++i) hereEnergy += here[i] * here[i];
  std::int64_t best = next;
  double bestScore = -9.0;
  bool bestIsClean = false;
  for (auto candidate = from; candidate <= to; candidate += coarse) {
    const auto* there = guide.data() + (candidate - begin) / coarse;
    double both = 1.0e-9, energyThere = 1.0e-9;
    for (size_t i = 0; i < length; ++i) {
      both += here[i] * there[i];
      energyThere += there[i] * there[i];
    }
    // Of equally good places the one nearest to where it should be.
    const double score = both / std::sqrt(hereEnergy * energyThere) - 0.15 * std::abs(static_cast<double>(candidate - aim)) / static_cast<double>(limit);
    if (score <= bestScore && bestIsClean) continue;
    const bool clean = attackIn(std::min(candidate, next), std::max(candidate, next) + overlap) < 0;
    if (clean == bestIsClean ? score > bestScore : clean) {
      best = candidate;
      bestScore = score;
      bestIsClean = clean;
    }
  }
  if (std::abs(off) < kLastResort && (!bestIsClean || (!aimed && urgency < 1.0 && bestScore < 0.95 - 0.5 * urgency))) return;

  auto exact = best;
  float alike = -1.0f;
  for (auto candidate = best - coarse; candidate <= best + coarse; ++candidate)
    if (const float s = similarity(output.l(next), output.r(next), output.l(candidate), output.r(candidate), static_cast<int>(overlap)); s > alike) {
      alike = s;
      exact = candidate;
    }
  spliceTo(exact, static_cast<int>(overlap));
}

}  // namespace resoniq
