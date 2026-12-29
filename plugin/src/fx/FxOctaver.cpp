// Octaver.
//
// Each voice replays what was just played at half, a quarter or twice the
// speed. That alone drifts out of step with the player, so it jumps back by
// whole periods of the note, where the waveform meets itself. There is no
// oscillator: a voice can only sound what the string is sounding, and any
// whole number of periods is a good jump, so mistaking the octave is harmless.
#include "fx/FxEngines.h"
#include "fx/FxParts.h"

namespace fx {
namespace {

// The last N samples in one contiguous run.
template <int N>
class History {
public:
  void push(float x) noexcept {
    data[static_cast<size_t>(position)] = data[static_cast<size_t>(position + N)] = x;
    position = position + 1 == N ? 0 : position + 1;
  }
  // One past the newest: end()[-1] is the latest, end()[-N] the oldest.
  const float* end() const noexcept { return data.data() + position + N; }
  void reset() noexcept { data.fill(0.0f); }

private:
  std::array<float, 2 * N> data{};
  int position = 0;
};

// How alike the last `window` samples are to those `lag` earlier: 1 for a
// repeating waveform, about 0 for unrelated ones.
float likeness(const float* end, int lag, int window) noexcept {
  const float* a = end - window;
  const float* b = a - lag;
  float product = 0.0f, energy = 0.0f;
  int i = 0;
  // Four sums side by side, which the compiler may not split out by itself.
  float p[4]{}, e[4]{};
  for (; i + 4 <= window; i += 4)
    for (int k = 0; k < 4; ++k) {
      p[k] += a[i + k] * b[i + k];
      e[k] += a[i + k] * a[i + k] + b[i + k] * b[i + k];
    }
  for (int k = 0; k < 4; ++k) {
    product += p[k];
    energy += e[k];
  }
  for (; i < window; ++i) {
    product += a[i] * b[i];
    energy += a[i] * a[i] + b[i] * b[i];
  }
  return energy > 1.0e-9f ? 2.0f * product / energy : 0.0f;
}

// Where a parabola through three equally spaced points peaks, from the middle.
float peakOffset(float before, float at, float after) noexcept {
  const float bend = before - 2.0f * at + after;
  return bend < 0.0f ? juce::jlimit(-0.5f, 0.5f, 0.5f * (before - after) / bend) : 0.0f;
}

// Finds the period of a single note from two periods of it.
class Tracker {
public:
  void reset() noexcept {
    low = {};
    coarse.reset();
    fine.reset();
    period = candidate = 0.0f;
    phase = 0;
  }

  void push(float x) noexcept {
    static const Split::Coefficients k = Split::at(900.0f);
    x = low[1].process(low[0].process(x, k).low, k).low;
    fine.push(x);
    if (++phase == kStep) {
      phase = 0;
      coarse.push(x);
    }
  }

  // A new attack: whatever was playing says nothing about what comes now.
  void forget() noexcept { period = candidate = 0.0f; }

  // True while the last stretch repeats itself; `period` is then up to date.
  bool analyse() noexcept {
    const float found = search();
    // Noise resembles itself by chance now and then, but not at the same lag
    // twice running. A multiple counts: the period may settle an octave down.
    const float ratio =
        std::max(found, candidate) / std::max(1.0f, std::min(found, candidate));
    const bool steady = found > 0.0f && candidate > 0.0f &&
                        std::abs(ratio - std::round(ratio)) < 0.04f * std::round(ratio);
    candidate = found;
    if (!steady)
      return false;
    period = refine(found);
    // Over several cycles the same error in the peak is that much less of one.
    const float cycles = std::floor(700.0f / period);
    if (cycles > 1.0f)
      period = refine(period * cycles) / cycles;
    return true;
  }

  float period = 0.0f;  // samples

private:
  static constexpr int kStep = 8;       // the search runs at 6 kHz
  static constexpr int kLongest = 204;  // 29 Hz
  static constexpr int kShortest = 7;   // a higher note is found at a multiple
  // Any less and a loud harmonic of the lowest string passes for the note.
  static constexpr int kMinWindow = 56;
  // Single strings stay above 0.96, chords mostly around 0.9.
  static constexpr float kAlike = 0.93f;

  float search() const noexcept {
    std::array<float, kLongest + 2> match;
    const float* end = coarse.end();
    for (int lag = kShortest - 1; lag <= kLongest + 1; ++lag)
      match[static_cast<size_t>(lag)] = likeness(end, lag, std::max(lag, kMinWindow));

    // Any slow wave resembles itself a moment later, so peaks only count once
    // the match has fallen away.
    const auto isPeak = [&match](int lag) {
      const auto i = static_cast<size_t>(lag);
      return match[i] > kAlike && match[i] >= match[i - 1] && match[i] > match[i + 1];
    };
    int start = kShortest;
    while (start <= kLongest && match[static_cast<size_t>(start)] > 0.6f)
      ++start;
    float best = 0.0f;
    for (int lag = start; lag <= kLongest; ++lag)
      if (isPeak(lag))
        best = std::max(best, match[static_cast<size_t>(lag)]);
    // One strong harmonic passes for the note over a short stretch. A period
    // shorter than the one established has to hold for all of that one.
    const int established = std::min(kLongest, juce::roundToInt(period / kStep));
    const auto holds = [&](int lag) {
      return 4 * lag > 3 * established || likeness(end, lag, established) > best - 0.05f;
    };
    for (int lag = start; lag <= kLongest; ++lag)
      if (isPeak(lag) && match[static_cast<size_t>(lag)] >= best - 0.02f && holds(lag)) {
        const auto i = static_cast<size_t>(lag);
        return kStep * (static_cast<float>(lag) + peakOffset(match[i - 1], match[i], match[i + 1]));
      }
    return 0.0f;
  }

  // The same peak at the full rate. The voices' pitch is only as exact as this.
  float refine(float around) const noexcept {
    constexpr int kReach = 6;
    const int centre = juce::roundToInt(around);
    const int window = juce::jlimit(512, 1632, centre);
    std::array<float, 2 * kReach + 1> match;
    for (int i = 0; i <= 2 * kReach; ++i)
      match[static_cast<size_t>(i)] = likeness(fine.end(), centre - kReach + i, window);
    const auto top = std::clamp<long>(std::max_element(match.begin(), match.end()) - match.begin(),
                                      1, 2 * kReach - 1);
    const auto i = static_cast<size_t>(top);
    return static_cast<float>(centre - kReach + static_cast<int>(top)) +
           peakOffset(match[i - 1], match[i], match[i + 1]);
  }

  std::array<Split, 2> low;
  History<2 * (kLongest + 4)> coarse;
  History<3400> fine;
  float candidate = 0.0f;
  int phase = 0;
};

// One reading head. `drift` is how far it falls behind per sample.
struct Head {
  float delay = 0.0f, from = 0.0f;
  int fade = 0, fadeLength = 1;

  float read(const DelayLine& line, float drift) noexcept {
    float y = line.read(delay);
    if (fade > 0) {
      const float old = static_cast<float>(fade) / static_cast<float>(fadeLength);
      y += old * (line.read(from) - y);
      from += drift;
      --fade;
    }
    delay += drift;
    return y;
  }
  void jump(float by, int length) noexcept {
    from = delay;
    delay += by;
    fade = fadeLength = length;
  }
  void park(float at) noexcept {
    delay = at;
    fade = 0;
  }
};

class Octaver final : public FxEngine {
public:
  double tailSeconds(const FxValues&) const noexcept override { return kPatience / kRate; }

private:
  static constexpr int kAnalysisBlocks = 4;       // every 2.7 ms
  static constexpr float kNearest = 24.0f;        // samples behind the input
  static constexpr float kFloor = 5.0e-4f;        // -66 dB: below it there is no note
  static constexpr int kLowFade = 256, kUpFade = 96;
  // How long a voice carries on without a clear pitch: two periods of the
  // lowest note, so that a fresh attack is never cut off.
  static constexpr int kPatience = 4320;  // 90 ms

  // Once it has given up, only a new attack or this many clear readings in a
  // row bring a voice back: a chord that passes for a note now and then must
  // not make it flicker.
  static constexpr int kConvinced = 24;  // 64 ms

  struct Voice {
    DelayLine line{16000};
    std::array<Split, 2> top;
    LowPass dc;
    Tracker tracker;
    Head low, lower, up;
    float level = 0.0f, average = 0.0f, block = 0.0f;
    int lost = kPatience;
    int streak = 0;
    bool pitched = false, rising = false;
    float lowOpen = 0.0f, upOpen = 0.0f;
    Ramp lowGate, upGate;
  };

  void clear() noexcept override {
    for (Voice& v : voices) {
      v.line.reset();
      v.top = {};
      v.dc = {};
      v.tracker.reset();
      v.low = v.lower = v.up = {};
      v.level = v.average = v.block = 0.0f;
      v.lost = kPatience;
      v.streak = 0;
      v.pitched = v.rising = false;
      v.lowOpen = v.upOpen = 0.0f;
    }
    count = 0;
    for (Glide* g : {&sub1, &sub2, &octaveUp})
      g->reset();
  }

  void update(const FxValues& v, int numCh, bool) noexcept override {
    // 100% is +6 dB: the voices usually sit under a dry signal at half level.
    lowLevel = sub1.towards(0.02f * v[0]);
    lowerLevel = sub2.towards(0.02f * v[1]);
    upLevel = octaveUp.towards(0.02f * v[2]);
    const bool analyse = ++count % kAnalysisBlocks == 0;
    for (int c = 0; c < numCh; ++c)
      follow(voices[static_cast<size_t>(c)], analyse);
  }

  static void follow(Voice& v, bool analyse) noexcept {
    // A new attack earns fresh patience, whatever came before it.
    v.level = std::max(v.block, v.level * 0.992f);
    v.block = 0.0f;
    const bool rising = v.level > 1.6f * v.average + 0.002f;
    v.average += (v.level > v.average ? 0.022f : 0.007f) * (v.level - v.average);
    if (rising && !v.rising) {
      v.lost = 0;
      v.pitched = false;
      v.tracker.forget();
    }
    v.rising = rising;

    v.lost = std::min(v.lost + kControlBlock, kPatience);
    if (analyse) {
      v.pitched = v.level > kFloor && v.tracker.analyse();
      v.streak = v.pitched ? v.streak + 1 : 0;
      if (v.pitched && (v.lost < kPatience || v.streak >= kConvinced))
        v.lost = 0;
    }

    const bool sounding = v.lost < kPatience && v.level > kFloor;
    if (v.lowOpen == 0.0f && !sounding) {
      v.low.park(kNearest);
      v.lower.park(kNearest);
    }
    v.lowGate = slew(v.lowOpen, sounding, 0.25f, 0.04f);

    // The octave up catches up with the input and has to stop there until the
    // period is known. It closes in the time it has left.
    const float period = v.tracker.period;
    const bool ahead = v.up.delay > kNearest + kUpFade + 4 * kControlBlock || v.up.fade > 0;
    if (v.upOpen == 0.0f && v.pitched && sounding) {
      v.up.park(kNearest + kUpFade + kControlBlock +
                period * std::ceil(6.0f * kControlBlock / period));
      v.upGate = slew(v.upOpen, true, 0.25f, 0.25f);
    } else {
      v.upGate = slew(v.upOpen, sounding && (v.pitched || ahead), 0.25f, 0.34f);
    }
  }

  static Ramp slew(float& gate, bool open, float opening, float closing) noexcept {
    const float start = gate;
    gate = open ? std::min(1.0f, gate + opening) : std::max(0.0f, gate - closing);
    return {start, (gate - start) / kControlBlock};
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    static const Split::Coefficients top = Split::at(4200.0f);
    static const float dcCut = onePole(18.0f);
    Ramp a, b, u;
    for (int c = 0; c < numCh; ++c) {
      Voice& v = voices[static_cast<size_t>(c)];
      a = lowLevel;
      b = lowerLevel;
      u = upLevel;
      const float period = v.tracker.period;
      for (int i = 0; i < n; ++i) {
        // Doubling the speed doubles the frequency of all this, so it has to
        // stop well short of a quarter of the sample rate.
        float x = ch[c][i] - v.dc.process(ch[c][i], dcCut);
        x = v.top[1].process(v.top[0].process(x, top).low, top).low;
        v.block = std::max(v.block, std::abs(x));
        v.tracker.push(x);
        v.line.push(x);

        if (v.pitched) {
          catchUp(v.low, period);
          catchUp(v.lower, period);
          if (v.up.fade == 0 && v.up.delay < kNearest + kUpFade)
            v.up.jump(period * std::ceil((kUpFade + 64.0f) / period), kUpFade);
        }
        v.up.delay = std::max(v.up.delay, 3.0f);  // parked against the input
        const float gate = v.lowGate.next(), upGate = v.upGate.next();
        ch[c][i] = gate * (a.next() * v.low.read(v.line, 0.5f) + b.next() * v.lower.read(v.line, 0.75f)) +
                   upGate * u.next() * v.up.read(v.line, -1.0f);
      }
    }
    lowLevel = a;
    lowerLevel = b;
    upLevel = u;
  }

  static void catchUp(Head& head, float period) noexcept {
    if (head.fade == 0 && head.delay - period > kNearest)
      head.jump(-period * std::floor((head.delay - kNearest) / period), kLowFade);
  }

  std::array<Voice, 2> voices;
  Glide sub1, sub2, octaveUp;
  Ramp lowLevel, lowerLevel, upLevel;
  int count = 0;
};

}  // namespace

std::unique_ptr<FxEngine> makeOctaver() { return std::make_unique<Octaver>(); }

}  // namespace fx
