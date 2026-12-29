// Tremolo, Vibe and Rotary.
#include "fx/FxEngines.h"
#include "fx/FxParts.h"

namespace fx {
namespace {

class Tremolo final : public FxEngine {
  void clear() noexcept override {
    low = {};
    lfo.reset();
    depth.reset();
    harmonic.reset();
    lowLevel.reset();
    highLevel.reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    lfo.advance(v[0]);
    // Squares the sine off without ever making a corner that clicks.
    const float hardness = 0.0012f * v[2] * v[2];
    const float s = lfo.sine(0.0f);
    const float wave =
        s * std::sqrt((1.0f + hardness * hardness) / (1.0f + hardness * hardness * s * s));
    const float swing = 0.005f * depth.block(v[1]);
    const float opposite = harmonic.block(v[3] >= 0.5f ? 1.0f : 0.0f);
    const float up = 1.0f - swing + swing * wave, down = 1.0f - swing - swing * wave;
    lowGain = lowLevel.to(up);
    highGain = highLevel.to(up + opposite * (down - up));
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    const float split = onePole(700.0f);
    Ramp a, b;
    for (int c = 0; c < numCh; ++c) {
      a = lowGain;
      b = highGain;
      for (int i = 0; i < n; ++i) {
        const float body = low[static_cast<size_t>(c)].process(ch[c][i], split);
        ch[c][i] = body * a.next() + (ch[c][i] - body) * b.next();
      }
    }
    lowGain = a;
    highGain = b;
  }

  std::array<LowPass, 2> low;
  Lfo lfo;
  Glide depth, harmonic;
  Line lowLevel, highLevel;
  Ramp lowGain, highGain;
};

// Four all-pass stages tuned far apart, swept together by one lamp. The lamp
// lights faster than it cools and its light rises with the square of the
// drive, which is what makes the throb lopsided.
class Vibe final : public FxEngine {
  static constexpr size_t kStages = 4;
  static constexpr std::array<float, kStages> kSpread{0.2f, 0.6f, 1.9f, 7.0f};

  void clear() noexcept override {
    for (auto& s : stages)
      s.fill(0.0f);
    lamp = 0.25f;
    lfo.reset();
    depth.reset();
    colour.reset();
    vibrato.reset();
    dry.reset();
    wet.reset();
    for (auto& c : coefficient)
      c.reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    static constexpr float kStep = 1000.0f * kControlBlock / kRate;  // ms
    lfo.advance(v[0]);
    const float drive = 0.5f + 0.5f * lfo.sine(0.0f);
    const float light = drive * drive;
    lamp += (light - lamp) * std::min(1.0f, kStep / (light > lamp ? 9.0f : 38.0f));

    const float octaves = 0.032f * depth.block(v[1]) * (lamp - 0.35f);
    const float centre = 300.0f * std::exp2(0.022f * colour.block(v[2]) + octaves);
    for (size_t i = 0; i < kStages; ++i) {
      const float t = std::tan(kPi * std::min(0.4f * kRate, centre * kSpread[i]) / kRate);
      a[i] = coefficient[i].to((t - 1.0f) / (t + 1.0f));
    }
    // Vibrato is the moving path alone. Mixed with the straight one it throbs.
    const float only = vibrato.block(v[3] >= 0.5f ? 1.0f : 0.0f);
    dryGain = dry.to(kMix * (1.0f - only));
    wetGain = wet.to(kMix + only * (1.0f - kMix));
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    for (int i = 0; i < n; ++i) {
      std::array<float, kStages> k;
      for (size_t j = 0; j < kStages; ++j)
        k[j] = a[j].next();
      const float d = dryGain.next(), w = wetGain.next();
      for (int c = 0; c < numCh; ++c) {
        auto& z = stages[static_cast<size_t>(c)];
        float x = ch[c][i];
        for (size_t j = 0; j < kStages; ++j) {
          const float y = k[j] * x + z[j];
          z[j] = x - k[j] * y;
          x = y;
        }
        ch[c][i] = d * ch[c][i] + w * x;
      }
    }
  }

  static constexpr float kMix = 0.7071f;  // keeps the loudness of the two in one

  std::array<std::array<float, kStages>, 2> stages{};
  std::array<Line, kStages> coefficient;
  std::array<Ramp, kStages> a;
  float lamp = 0.25f;
  Lfo lfo;
  Glide depth, colour, vibrato;
  Line dry, wet;
  Ramp dryGain, wetGain;
};

// A horn above 800 Hz and a drum below it, each turning in front of a pair of
// microphones. Doppler and level both come from the distance between the mouth
// and the microphone; the horn also beams, so it dulls as it turns away.
// All of it runs oversampled: interpolating between base-rate samples would
// make the top octave flutter as the delay sweeps past them.
class Rotary final : public FxEngine {
  static constexpr float kRateUp = Oversampled::kShapeRate;
  static constexpr float kSound = 343.0f;  // m/s
  static constexpr float kCeiling = 0.5f;

  struct Rotor {
    float radius;                 // m
    float beam;                   // how much quieter it is facing away
    float slowHz, fastHz;
    float spinUp, spinDown;       // s, time constants
    float hz = -1.0f, phase = 0.0f;

    void turn(bool fast) noexcept {
      const float target = fast ? fastHz : slowHz;
      if (hz < 0.0f)
        hz = target;  // already up to speed when the pedal is switched in
      hz += (target - hz) *
            std::min(1.0f, kControlBlock / (kRate * (target > hz ? spinUp : spinDown)));
      phase += hz * kControlBlock / kRate;
      phase -= std::floor(phase);
    }
  };

  // One rotor as one microphone hears it.
  struct Path {
    DelayLine line{512};
    LowPass shade;
    Line delay, level, shadow;
    Ramp tap, gain, dull;

    void reset() noexcept {
      line.reset();
      shade = {};
      delay.reset();
      level.reset();
      shadow.reset();
    }
    void aim(const Rotor& r, float beam, float mic, float distance, float amount) noexcept {
      const float facing = std::cos(kTwoPi * (r.phase + mic));
      const float path = std::sqrt(distance * distance + r.radius * r.radius -
                                   2.0f * distance * r.radius * facing);
      const float away = 0.5f - 0.5f * facing;
      tap = Oversampled::stretched(
          delay.to(2.0f + (path - (distance - r.radius)) * kRateUp / kSound));
      gain = Oversampled::stretched(level.to(amount * (1.0f - beam * away) * distance / path));
      dull = Oversampled::stretched(
          shadow.to(onePole(11000.0f - 15000.0f * beam * away, kRateUp)));
    }
    float hear(float x) noexcept {
      line.push(x);
      return line.read(tap.next()) * gain.next();
    }
  };

  void clear() noexcept override {
    oversampled.reset();
    shapers = {};
    crossovers = {};
    for (auto& side : paths)
      for (auto& path : side)
        path.reset();
    horn.hz = drum.hz = -1.0f;
    horn.phase = drum.phase = 0.0f;
    drive.reset();
    loudness.reset();
    balance.reset();
    distance.reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    const bool fast = v[0] >= 0.5f;
    horn.turn(fast);
    drum.turn(fast);
    const float db = 3.0f * v[1];
    gain = Oversampled::stretched(drive.towards(dbToGain(db) / kCeiling));
    makeup = Oversampled::stretched(loudness.towards(kCeiling * dbToGain(-0.55f * db)));
    const float far = 0.01f * distance.block(v[3]);
    const float metres = 0.35f + 1.25f * far;
    // Further back the room fills in the side that faces away.
    const float direct = 1.0f - 0.6f * far;
    const float tilt = 0.02f * balance.block(v[2]);  // 1 = both at full level
    for (size_t c = 0; c < 2; ++c) {
      const float mic = c == 0 ? -0.125f : 0.125f;  // a right angle apart
      paths[c][0].aim(horn, direct * horn.beam, mic, metres, kLevel * std::min(1.0f, tilt));
      paths[c][1].aim(drum, direct * drum.beam, mic, metres, kLevel * std::min(1.0f, 2.0f - tilt));
    }
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    static const Split::Coefficients split = Split::at(800.0f, kRateUp);
    Ramp next, nextMakeup;
    oversampled.process(ch, numCh, n, [&](size_t c, float* x, int count) {
      next = gain;
      nextMakeup = makeup;
      auto& [top, bottom] = paths[c];
      for (int i = 0; i < count; ++i) {
        const float y = nextMakeup.next() *
                        antialiased(x[i] * next.next(), shapers[c], softCurve, softIntegral);
        const auto [low, high] = crossovers[c].process(y, split);
        x[i] = top.shade.process(top.hear(high), top.dull.next()) + bottom.hear(low);
      }
    });
    gain = next;
    makeup = nextMakeup;
  }

  static constexpr float kLevel = 1.0f;  // what beaming and distance take away on average

  Rotor horn{0.18f, 0.5f, 0.8f, 6.7f, 0.4f, 0.7f};
  Rotor drum{0.14f, 0.35f, 0.67f, 5.7f, 1.9f, 2.3f};
  Oversampled oversampled;
  std::array<double, 2> shapers{};
  std::array<Crossover, 2> crossovers;
  std::array<std::array<Path, 2>, 2> paths;
  Glide drive, loudness, balance, distance;
  Ramp gain, makeup;
};

}  // namespace

std::unique_ptr<FxEngine> makeTremolo() { return std::make_unique<Tremolo>(); }
std::unique_ptr<FxEngine> makeVibe() { return std::make_unique<Vibe>(); }
std::unique_ptr<FxEngine> makeRotary() { return std::make_unique<Rotary>(); }

}  // namespace fx
