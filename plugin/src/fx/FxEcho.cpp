// Tape Echo, Spring and Shimmer.
#include "fx/FxEngines.h"
#include "fx/FxParts.h"

namespace fx {
namespace {

class TapeEcho final : public FxEngine {
public:
  double tailSeconds(const FxValues& v) const noexcept override {
    return echoTailSeconds(v[0], 0.01 * v[1]);
  }

private:
  // Record head to playback head, and the machine's own speed errors.
  static constexpr float kRumbleHz = 60.0f;
  static constexpr float kWowHz = 0.55f, kFlutterHz = 6.1f, kScrapeHz = 9.7f;

  struct Track {
    DelayLine tape{static_cast<int>(1.25f * kRate)};
    LowPass low, high;
    double last = 0.0;
  };

  void clear() noexcept override {
    for (auto& t : tracks) {
      t.tape.reset();
      t.low = t.high = {};
      t.last = 0.0;
    }
    head.reset();
    for (Lfo* l : {&wow, &flutter, &scrape})
      l->reset();
    for (Glide* g : {&repeats, &wear, &tone})
      g->reset();
    for (Line* l : {&tap, &dulling, &strain})
      l->reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {

    const float worn = wear.block(0.01f * v[2]);
    wow.advance(kWowHz);
    flutter.advance(kFlutterHz);
    scrape.advance(kScrapeHz);
    // Speed errors of up to 1.2, 0.5 and 0.3 percent at full wear.
    const float drift = worn * worn *
                        (speedError(0.012f, kWowHz) * wow.sine(0.0f) +
                         speedError(0.005f, kFlutterHz) * flutter.sine(0.0f) +
                         speedError(0.003f, kScrapeHz) * scrape.sine(0.0f));
    // The averaging in antialiased() is half a sample late.
    distance = tap.to(head.towards(v[0] * 0.001f * kRate) + drift - 0.5f);

    // The two filters pass this much at the frequency they favour. Made up for,
    // so that Repeats is the gain of the loop at every setting of Tone.
    const float top = tone.block(v[3]) * (1.0f - 0.45f * worn);
    feedback = repeats.towards(0.01f * v[1] * (1.0f + kRumbleHz / top));
    damp = dulling.to(onePole(top));
    ceiling = strain.to(1.0f - 0.6f * worn);
  }

  static float speedError(float amount, float hz) noexcept { return amount * kRate / (kTwoPi * hz); }

  void render(float* const* ch, int numCh, int n) noexcept override {
    const float rumble = onePole(kRumbleHz);
    for (int i = 0; i < n; ++i) {
      const float d = distance.next(), fb = feedback.next();
      const float dull = damp.next(), top = ceiling.next();
      for (int c = 0; c < numCh; ++c) {
        Track& t = tracks[static_cast<size_t>(c)];
        float wet = t.low.process(t.tape.read(d), dull);
        wet -= t.high.process(wet, rumble);
        const double in = (ch[c][i] + fb * wet) / top;
        t.tape.push(top * antialiased(in, t.last, softCurve, softIntegral));
        ch[c][i] = wet;
      }
    }
  }

  std::array<Track, 2> tracks;
  Slide head;
  Lfo wow, flutter, scrape;
  Glide repeats, wear, tone;
  Line tap, dulling, strain;
  Ramp distance, feedback, damp, ceiling;
};

// Three springs a side. Each is a loop holding a long chain of first-order
// all-passes stretched to every kStretch-th sample: the closer to the top of
// the band, the later a frequency gets through, so every reflection chirps.
class Spring final : public FxEngine {
public:
  double tailSeconds(const FxValues& v) const noexcept override { return v[1]; }

private:
  static constexpr int kStretch = 5;  // puts the top of the band at 4.8 kHz
  static constexpr size_t kStages = 80;
  static constexpr size_t kCoils = 3;
  static constexpr float kDispersion = 0.62f;
  static constexpr float kCeiling = 0.35f;
  static constexpr int kLengths[2][kCoils]{{1579, 1931, 2297}, {1657, 1867, 2371}};

  // Stretched stages never look back less than kStretch samples, so a group
  // that long goes through the chain side by side.
  using Group = std::array<float, kStretch>;

  struct Coil {
    DelayLine loop{2400};
    std::array<Group, kStages> state{};
    LowPass damp;
    Glide strength;
    Ramp gain;
  };
  struct Side {
    std::array<Coil, kCoils> coils;
    std::array<Split, 3> top;
    LowPass bottom, toneA, toneB;
    double last = 0.0;  // of the oversampled driver
    Group in{}, out{};
  };

  void clear() noexcept override {
    driver.reset();
    for (auto& s : sides) {
      for (auto& coil : s.coils) {
        coil.loop.reset();
        coil.state = {};
        coil.damp = {};
        coil.strength.reset();
      }
      s.top = {};
      s.bottom = s.toneA = s.toneB = {};
      s.last = 0.0;
      s.in = s.out = {};
    }
    filled = 0;
    for (Glide* g : {&dwell, &loudness, &tone, &feed[0], &feed[1]})
      g->reset();
  }

  void update(const FxValues& v, int, bool) noexcept override {
    const float db = 2.4f * v[0];
    gain = Oversampled::stretched(dwell.towards(dbToGain(db) / kCeiling));
    makeup = Oversampled::stretched(loudness.towards(0.85f * kCeiling * dbToGain(-0.6f * db)));
    cutoff = tone.towards(onePole(900.0f * std::pow(7.0f, 0.1f * v[2])));
    // What the chain adds to a trip in the middle of the band.
    constexpr float kChain = 0.28f * static_cast<float>(kStretch * kStages);
    for (size_t c = 0; c < 2; ++c) {
      float energy = 0.0f;
      for (size_t k = 0; k < kCoils; ++k) {
        const float trip = static_cast<float>(kLengths[c][k]) + kChain;
        const float g = std::pow(10.0f, -3.0f * trip / (kRate * v[1]));
        Coil& coil = sides[c].coils[k];
        coil.gain = coil.strength.towards(g);
        energy += g * g;
      }
      input[c] = feed[c].towards(std::sqrt(1.0f - energy / static_cast<float>(kCoils)));
    }
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    static const Split::Coefficients top = Split::at(4700.0f);
    const float bottom = onePole(110.0f);
    Ramp next, nextMakeup, nextCutoff;
    driver.process(ch, numCh, n, [&](size_t c, float* x, int count) {
      next = gain;
      nextMakeup = makeup;
      for (int i = 0; i < count; ++i)
        x[i] = nextMakeup.next() * antialiased(x[i] * next.next(), sides[c].last, softCurve, softIntegral);
    });
    gain = next;
    makeup = nextMakeup;
    int position = filled;
    for (int c = 0; c < numCh; ++c) {
      Side& s = sides[static_cast<size_t>(c)];
      position = filled;
      nextCutoff = cutoff;
      for (int i = 0; i < n; ++i) {
        float x = ch[c][i];
        for (Split& stage : s.top)
          x = stage.process(x, top).low;
        x -= s.bottom.process(x, bottom);
        const auto p = static_cast<size_t>(position);
        s.in[p] = x * input[static_cast<size_t>(c)].next();
        const float f = nextCutoff.next();
        ch[c][i] = s.toneB.process(s.toneA.process(s.out[p], f), f);
        for (Coil& coil : s.coils)
          coil.gain.next();
        if (++position == kStretch) {
          position = 0;
          reflect(s, kLengths[c]);
        }
      }
    }
    filled = position;
    cutoff = nextCutoff;
  }

  static void reflect(Side& s, const int (&lengths)[kCoils]) noexcept {
    static const float damping = onePole(15000.0f);
    s.out = {};
    for (size_t k = 0; k < kCoils; ++k) {
      Coil& coil = s.coils[k];
      Group x;
      for (int i = 0; i < kStretch; ++i) {
        const float back = coil.loop.at(lengths[k] - i);
        s.out[static_cast<size_t>(i)] += k == 1 ? -back : back;
        // Reflected upside down at the end of the spring.
        x[static_cast<size_t>(i)] =
            s.in[static_cast<size_t>(i)] - coil.gain.value * coil.damp.process(back, damping);
      }
      for (Group& z : coil.state) {
        for (size_t i = 0; i < kStretch; ++i) {
          const float y = kDispersion * x[i] + z[i];
          z[i] = x[i] - kDispersion * y;
          x[i] = y;
        }
      }
      for (const float y : x)
        coil.loop.push(y);
    }
  }

  Oversampled driver;
  std::array<Side, 2> sides;
  int filled = 0;
  Glide dwell, loudness, tone;
  Ramp gain, makeup, cutoff;
  std::array<Glide, 2> feed;
  std::array<Ramp, 2> input;
};

// Reads its line at another speed, crossfading between two passes over a
// window so it never runs out.
class PitchShift {
public:
  static constexpr float kWindow = 2880.0f;  // 60 ms

  void reset(float startPhase) noexcept {
    line.reset();
    phase = startPhase;
  }
  float process(float x, float ratio) noexcept {
    line.push(x);
    phase += (1.0f - ratio) / kWindow;
    phase -= std::floor(phase);
    const float other = phase < 0.5f ? phase + 0.5f : phase - 0.5f;
    return kPower * (pass(phase) + pass(other));
  }

private:
  // Parabolas half a window apart sum to an almost constant power.
  static constexpr float kPower = 0.968f;
  float pass(float p) const noexcept {
    return 4.0f * p * (1.0f - p) * line.read(2.0f + kWindow * p);
  }
  DelayLine line{static_cast<int>(kWindow) + 8};
  float phase = 0.0f;
};

// Third-order Butterworth, both sides at once. They hold the power of the whole
// between them and add up to an all-pass, so one side can be sent through a
// pitch shifter and the loop still loses nothing.
struct Fork {
  struct Coefficients {
    float g, a1, single;
  };
  static Coefficients at(float hz) noexcept {
    const float g = std::tan(kPi * hz / kRate);
    return {g, 1.0f / (1.0f + g * (g + 1.0f)), g / (1.0f + g)};
  }
  struct Sides {
    float low, high;
  };
  Sides process(float x, const Coefficients& k) noexcept {
    const float band = k.a1 * (ic1 + k.g * (x - ic2));
    const float second = ic2 + k.g * band;
    ic1 = 2.0f * band - ic1;
    ic2 = 2.0f * second - ic2;
    const float step = k.single * (second - ic3);
    const float low = ic3 + step;
    ic3 = low + step;
    return {low, x - 2.0f * band - low};
  }

private:
  float ic1 = 0.0f, ic2 = 0.0f, ic3 = 0.0f;
};

// The reverb's tank with half its lines handing part of what they carry to
// pitch shifters inside the loop. Whatever the shifting and the damping do to
// the spectrum, one trip round the loop costs the power Decay says and no more:
// nothing builds up, and a tail that climbs out of reach does not end early.
class Shimmer final : public FxEngine {
public:
  // Sets the shifters apart from each other.
  Shimmer() { clear(); }

  double tailSeconds(const FxValues& v) const noexcept override { return v[0]; }

private:
  static constexpr size_t kShifters = 4;
  static constexpr std::array<size_t, kShifters> kTapped{0, 3, 5, 6};  // two a side

  struct Hall {
    Tank tank;
    std::array<PitchShift, kShifters> shifters;
    std::array<Fork, kShifters> bottom, top;
    std::array<LowPass, Tank::kLines> damp;
    float before = 0.0f, after = 0.0f, averageBefore = 0.0f, averageAfter = 0.0f;
    Line level;
    Ramp gain;

    void reset() noexcept {
      tank.reset();
      for (size_t s = 0; s < kShifters; ++s)
        shifters[s].reset(static_cast<float>(s) / (2.0f * kShifters));
      bottom = top = {};
      damp = {};
      before = after = averageBefore = averageAfter = 0.0f;
      level.reset();
    }

    void settle(float decay) noexcept {
      // Well inside the time the tail itself takes to fade, or the gain would
      // still be answering for the bright start of a sound that has gone.
      const float speed = kControlBlock / (kRate * juce::jlimit(0.01f, 0.15f, 0.02f * decay));
      averageBefore += speed * (before - averageBefore);
      averageAfter += speed * (after - averageAfter);
      before = after = 0.0f;
      const float wanted =
          averageAfter > 1.0e-12f ? std::sqrt(averageBefore / averageAfter) : 1.0f;
      // At most 1.15, or heavy damping would turn the lost treble into bass.
      gain = level.to(juce::jlimit(0.7f, std::min(1.15f, tank.headroom()), wanted));
    }
  };

  void clear() noexcept override {
    for (Hall& hall : halls)
      hall.reset();
    cut = {};
    for (Glide* g : {&damper, &amount, &lateness})
      g->reset();
    unmoved.reset();
    moved.reset();
    apart = false;
  }

  void update(const FxValues& v, int numCh, bool independent) noexcept override {
    // One tank mixes its two sides, so separate takes need one each.
    const bool wanted = numCh > 1 && independent;
    if (wanted && !apart)
      halls[1].reset();
    apart = wanted;
    for (size_t h = 0; h < (apart ? 2 : 1); ++h) {
      halls[h].tank.update(v[0], 0.75f);
      halls[h].settle(v[0]);
    }
    damping = damper.towards(onePole(v[3]));
    ratio = std::exp2(fxSpec(FxKind::Shimmer).sanitize(2, v[2]) / 12.0f);
    // Outside these a voice stays where it is and decays: below, waves are too
    // slow for the shifters' window and would add up instead of moving, and
    // going down there is only mud; above, the next step up would fold over.
    const bool up = ratio > 1.0f;
    floor = Fork::at(up ? 160.0f : 220.0f);
    ceiling = Fork::at(up ? 2600.0f : 12000.0f);
    const float angle = 0.5f * kPi * amount.block(0.01f * v[1]);
    const float share = std::sin(angle);
    straight = unmoved.to(std::cos(angle));
    shifted = moved.to(share);
    // What is shifted takes half a window longer round the loop than the lines
    // were set up for.
    overdue = lateness.towards(
        std::pow(10.0f, -1.5f * share * share * PitchShift::kWindow / (kRate * v[0])));
  }

  // The knobs at one sample: two halls may need the same one.
  struct Knobs {
    float damping, straight, shifted, overdue;
  };

  void lift(Hall& hall, std::array<float, Tank::kLines>& out, const Knobs& k) const noexcept {
    for (size_t l = 0; l < Tank::kLines; ++l) {
      hall.before += out[l] * out[l];
      out[l] = hall.damp[l].process(out[l], k.damping);
    }
    for (size_t s = 0; s < kShifters; ++s) {
      float& x = out[kTapped[s]];
      const auto [low, rest] = hall.bottom[s].process(x, floor);
      const auto [middle, high] = hall.top[s].process(rest, ceiling);
      const float y = hall.shifters[s].process(middle, ratio);
      x = k.overdue * (low + high + k.straight * middle + k.shifted * 4.0f * softLimit(0.25f * y));
    }
    const float gain = hall.gain.next();
    for (float& x : out) {
      hall.after += x * x;
      x *= gain;
    }
  }

  void render(float* const* ch, int numCh, int n) noexcept override {
    static const float lowCut = onePole(130.0f);
    for (int i = 0; i < n; ++i) {
      const Knobs k{damping.next(), straight.next(), shifted.next(), overdue.next()};
      float in[2]{};
      for (int c = 0; c < numCh; ++c)
        in[c] = ch[c][i] - cut[static_cast<size_t>(c)].process(ch[c][i], lowCut);
      if (numCh > 1 && !apart) {
        float wet[2];
        halls[0].tank.tick(in[0], in[1], wet, [&](auto& out) { lift(halls[0], out, k); });
        ch[0][i] = wet[0];
        ch[1][i] = wet[1];
      } else {
        for (int c = 0; c < numCh; ++c) {
          Hall& hall = halls[static_cast<size_t>(c)];
          ch[c][i] = hall.tank.tickMono(in[c], [&](auto& out) { lift(hall, out, k); });
        }
      }
    }
  }

  std::array<Hall, 2> halls;
  bool apart = false;
  std::array<LowPass, 2> cut;
  Fork::Coefficients floor{}, ceiling{};
  Glide damper, amount, lateness;
  Line unmoved, moved;
  Ramp damping, straight, shifted, overdue;
  float ratio = 2.0f;
};

}  // namespace

std::unique_ptr<FxEngine> makeTapeEcho() { return std::make_unique<TapeEcho>(); }
std::unique_ptr<FxEngine> makeSpring() { return std::make_unique<Spring>(); }
std::unique_ptr<FxEngine> makeShimmer() { return std::make_unique<Shimmer>(); }

}  // namespace fx
