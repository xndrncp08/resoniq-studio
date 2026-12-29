#include "DrumSynth.h"

#include <cmath>

namespace resoniq {
using namespace practice;

namespace {
constexpr float kTwoPi = 6.28318531f;

// Times are time constants in milliseconds (the time to fall to 37 %).
struct Recipe {
  float gain;
  // Tones: the second is `ratio` times the first. Pitch starts (1 + bend) times higher.
  float hz, ratio, bend, bendMs, tone, toneMs, tone2, tone2Ms, drive;
  // Noise: a hard burst over a quieter tail. `bursts` more than one is a clap.
  float noise, noiseHz, noiseQ;
  float burstMs, tail, tailMs;
  int bursts;
  float metal, metalHz, metalMs, shimmer;  // shimmer widens each partial from a line into a narrow band
  float click, clickMs;
  float riseMs;
  float giveWayMs;  // how long this sound rings on when it is struck again
};

constexpr std::array<Recipe, kDrumVoices> kRecipes{{
    // kick
    {0.70f, 49.0f, 1.62f, 4.2f, 9.0f, 1.0f, 125.0f, 0.18f, 40.0f, 2.0f,
     4.20f, 3300.0f, 0.7f, 5.0f, 0.0f, 1.0f, 1, 0.0f, 0.0f, 1.0f, 0.000f, 1.20f, 0.9f, 0.10f, 12.0f},
    // snare
    {0.46f, 186.0f, 1.76f, 0.55f, 7.0f, 0.62f, 58.0f, 0.38f, 36.0f, 1.20f,
     1.90f, 4100.0f, 0.5f, 13.0f, 0.50f, 88.0f, 1, 0.0f, 0.0f, 1.0f, 0.000f, 0.22f, 1.2f, 0.06f, 40.0f},
    // closed hat
    {0.25f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.80f,
     1.10f, 8800.0f, 0.8f, 9.0f, 0.35f, 34.0f, 1, 0.95f, 6400.0f, 30.0f, 0.040f, 0.20f, 0.7f, 0.05f, 12.0f},
    // open hat
    {0.15f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.80f,
     1.10f, 8000.0f, 0.7f, 18.0f, 0.50f, 230.0f, 1, 0.95f, 5600.0f, 260.0f, 0.040f, 0.18f, 0.7f, 0.05f, 25.0f},
    // clap
    {0.52f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.10f,
     1.70f, 1350.0f, 1.1f, 5.0f, 0.34f, 75.0f, 4, 0.0f, 0.0f, 1.0f, 0.000f, 0.08f, 1.0f, 0.05f, 40.0f},
    // rim
    {0.62f, 1680.0f, 0.29f, 0.12f, 3.0f, 0.80f, 8.0f, 0.55f, 15.0f, 1.50f,
     0.90f, 2900.0f, 0.9f, 6.0f, 0.0f, 1.0f, 1, 0.0f, 0.0f, 1.0f, 0.000f, 0.25f, 0.6f, 0.05f, 15.0f},
    // low tom
    {0.56f, 84.0f, 1.58f, 0.85f, 26.0f, 1.0f, 170.0f, 0.24f, 85.0f, 1.20f,
     1.60f, 1900.0f, 0.7f, 7.0f, 0.06f, 60.0f, 1, 0.0f, 0.0f, 1.0f, 0.000f, 0.30f, 1.0f, 0.10f, 45.0f},
    // high tom
    {0.52f, 138.0f, 1.58f, 0.75f, 20.0f, 1.0f, 135.0f, 0.24f, 68.0f, 1.20f,
     1.60f, 2500.0f, 0.7f, 6.0f, 0.06f, 50.0f, 1, 0.0f, 0.0f, 1.0f, 0.000f, 0.30f, 0.9f, 0.08f, 45.0f},
    // crash
    {0.14f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.80f,
     1.50f, 5200.0f, 0.45f, 110.0f, 0.45f, 620.0f, 1, 1.0f, 1300.0f, 640.0f, 0.055f, 0.12f, 1.5f, 0.35f, 350.0f},
    // ride
    {0.13f, 3150.0f, 1.71f, 0.0f, 1.0f, 0.40f, 230.0f, 0.26f, 150.0f, 0.80f,
     0.45f, 6200.0f, 0.6f, 26.0f, 0.32f, 420.0f, 1, 0.62f, 3600.0f, 460.0f, 0.016f, 0.50f, 0.8f, 0.04f, 260.0f},
}};

constexpr float kBurstSeconds = 0.0105f;  // between the hands of a clap
constexpr int kForgotten = 9;             // time constants until a sound is 78 dB down

// Six partials with no common ratio, in pairs that bend each other.
constexpr std::array<float, 6> kMetalHz{3217.0f, 2081.0f, 4463.0f, 1373.0f, 5903.0f, 2749.0f};

float random(std::uint32_t& state) noexcept {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return static_cast<float>(static_cast<std::int32_t>(state)) * 4.6566129e-10f;
}

// A parabola that passes for a sine where nobody can hear its harmonics.
float metalWave(float phase) noexcept {
  const float x = 2.0f * (phase - std::floor(phase)) - 1.0f;
  return 4.0f * x * (1.0f - std::abs(x));
}
}  // namespace

void DrumSynth::Filter::set(double hz, double q, double rate) noexcept {
  const double g = std::tan(3.14159265358979 * std::min(hz, 0.45 * rate) / rate);
  k = static_cast<float>(1.0 / q);
  a1 = static_cast<float>(1.0 / (1.0 + g * (g + 1.0 / q)));
  a2 = static_cast<float>(g) * a1;
  a3 = static_cast<float>(g) * a2;
  s1 = s2 = 0.0f;
}

DrumSynth::Filter::Bands DrumSynth::Filter::next(float in) noexcept {
  const float v3 = in - s2;
  const float v1 = a1 * s1 + a2 * v3;
  const float v2 = s2 + a2 * s1 + a3 * v3;
  s1 = 2.0f * v1 - s1;
  s2 = 2.0f * v2 - s2;
  return {k * v1, in - k * v1 - v2};
}

void DrumSynth::prepare(double newSampleRate) noexcept {
  sampleRate = newSampleRate;
  glide = Glide::rateFor(sampleRate);
  // White noise spreads over the whole band: keep the audible share the same.
  noiseLevel = static_cast<float>(std::sqrt(sampleRate / 48000.0));
  voices = {};
}

void DrumSynth::giveWay(Voice& voice, float seconds) noexcept {
  for (auto& h : voice.hits) {
    if (!h.active) continue;
    // Already making room for the hit before: out of the way now.
    const float time = h.fadeStep > 0.0f ? 0.005f : seconds;
    h.fadeStep = std::max(h.fadeStep, 1.0f / (time * static_cast<float>(sampleRate)));
  }
}

void DrumSynth::hit(DrumVoice which, float velocity, const DrumProject::Mix& mix, std::uint32_t seed) noexcept {
  const auto index = static_cast<size_t>(which);
  const auto& r = kRecipes[index];
  auto& voice = voices[index];
  giveWay(voice, r.giveWayMs * 0.001f);
  if (which == DrumVoice::closedHat) giveWay(voices[static_cast<size_t>(DrumVoice::openHat)], 0.012f);

  // Hits 5 ms apart or more always find room; closer ones have nothing to add.
  Hit* free = nullptr;
  for (auto& h : voice.hits)
    if (!h.active) free = &h;
  if (free == nullptr) return;

  const float pitch = std::exp2(mix.tune / 12.0f);
  const auto fall = [this](float ms) { return static_cast<float>(std::exp(-1000.0 / (ms * sampleRate))); };
  auto& h = *free = Hit{};
  h.active = true;
  h.noise = seed | 1u;
  h.gain = r.gain * std::pow(velocity, 1.4f);
  h.bright = 0.45f + 0.55f * velocity;  // a soft hit is duller, not only quieter
  h.hz = r.hz * pitch / static_cast<float>(sampleRate);
  h.bendFall = fall(r.bendMs);
  h.tone1Fall = fall(r.toneMs * mix.decay);
  h.tone2Fall = fall(r.tone2Ms * mix.decay);
  h.burstFall = fall(r.burstMs);
  h.tailFall = fall(r.tailMs * mix.decay);
  h.metalFall = fall(r.metalMs * mix.decay);
  h.clickFall = fall(r.clickMs);
  h.riseFall = fall(r.riseMs);
  h.rise = h.riseFall;  // the first sample already sounds
  h.noiseFilter.set(r.noiseHz * pitch, r.noiseQ, sampleRate);
  h.metalFilter.set(std::max(20.0f, r.metalHz * pitch), 0.7, sampleRate);
  for (size_t i = 0; i < kMetalHz.size(); ++i) {
    h.metalStep[i] = kMetalHz[i] * pitch / static_cast<float>(sampleRate);
    h.metalPhase[i] = 0.5f + 0.5f * random(h.noise);
  }
  const float ring = std::max({r.tone > 0.0f ? r.toneMs : 0.0f, r.tail > 0.0f ? r.tailMs : 0.0f,
                               r.metal > 0.0f ? r.metalMs : 0.0f});
  h.life = static_cast<int>(kForgotten * std::max(ring * mix.decay, r.burstMs + r.clickMs) * 0.001 * sampleRate);
}

float DrumSynth::next(Hit& h, int which) const noexcept {
  const auto& r = kRecipes[static_cast<size_t>(which)];
  float y = 0.0f;
  if (r.tone > 0.0f) {
    const float hz = h.hz * (1.0f + r.bend * h.bend);
    h.phase1 += hz;
    h.phase2 += hz * r.ratio;
    h.phase1 -= std::floor(h.phase1);
    h.phase2 -= std::floor(h.phase2);
    y = r.tone * h.tone1 * std::sin(kTwoPi * h.phase1) + r.tone2 * h.tone2 * std::sin(kTwoPi * h.phase2);
    h.bend *= h.bendFall;
    h.tone1 *= h.tone1Fall;
    h.tone2 *= h.tone2Fall;
  }
  const float white = random(h.noise) * noiseLevel;
  if (r.bursts > 1 && h.age > 0) {
    const auto gap = static_cast<int>(kBurstSeconds * static_cast<float>(sampleRate));
    if (h.age % gap == 0 && h.age / gap < r.bursts) h.burst = h.tail = 1.0f;
  }
  y += h.bright * r.noise * h.noiseFilter.next(white).band * (h.burst + r.tail * h.tail);
  h.burst *= h.burstFall;
  h.tail *= h.tailFall;
  if (r.metal > 0.0f) {
    float cluster = 0.0f;
    // A random walk: its width per second must not depend on the sample rate.
    const float wander = r.shimmer * white / (noiseLevel * noiseLevel);
    for (size_t i = 0; i < 6; i += 2) {
      h.metalPhase[i] += h.metalStep[i] + wander;
      h.metalPhase[i + 1] += h.metalStep[i + 1] - wander;
      cluster += metalWave(h.metalPhase[i] + 0.45f * metalWave(h.metalPhase[i + 1]));
      h.metalPhase[i] -= std::floor(h.metalPhase[i]);
      h.metalPhase[i + 1] -= std::floor(h.metalPhase[i + 1]);
    }
    y += h.bright * r.metal * 0.5f * h.metalFilter.next(cluster).high * h.metal;
    h.metal *= h.metalFall;
  }
  y += h.bright * r.click * h.click * (white - h.previousNoise);
  h.previousNoise = white;
  h.click *= h.clickFall;

  y = std::tanh(r.drive * y) / r.drive;  // rounds the peaks off, as a hot microphone channel does
  y *= h.gain * h.fade * (1.0f - h.rise);
  h.rise *= h.riseFall;
  h.fade -= h.fadeStep;
  if (++h.age >= h.life || h.fade <= 0.0f) h.active = false;
  return y;
}

void DrumSynth::render(const std::array<DrumProject::Mix, kDrumVoices>& kit, float master, float* const* out,
                       int numChannels, int from, int to) noexcept {
  if (from >= to) return;
  for (int v = 0; v < kDrumVoices; ++v) {
    auto& voice = voices[static_cast<size_t>(v)];
    const auto& mix = kit[static_cast<size_t>(v)];
    const Pan pan(mix.pan);
    const float left = master * mix.level * pan.left, right = master * mix.level * pan.right;
    for (int i = from; i < to; ++i) {
      float y = 0.0f;
      bool sounding = false;
      for (auto& h : voice.hits)
        if (h.active) {
          y += next(h, v);
          sounding = true;
        }
      if (!sounding) {  // and it stays that way until the next hit
        voice.left = left;
        voice.right = right;
        break;
      }
      voice.left += (left - voice.left) * glide;
      voice.right += (right - voice.right) * glide;
      addFrame(out, numChannels, i, y * voice.left, y * voice.right);
    }
  }
}

}  // namespace resoniq
