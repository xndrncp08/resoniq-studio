// The drum sounds. Each is a recipe of the same four ingredients: two falling
// tones, filtered noise, a cluster of metallic partials and a stick click.
#pragma once

#include <array>
#include <cstdint>

#include "studio/practice/DrumSequencer.h"

namespace resoniq {

class DrumSynth {
public:
  void prepare(double sampleRate) noexcept;
  // audio thread. velocity 0..1; the seed makes the noise of this hit.
  void hit(DrumVoice, float velocity, const DrumProject::Mix&, std::uint32_t seed) noexcept;
  void render(const std::array<DrumProject::Mix, kDrumVoices>&, float master, float* const* out, int numChannels,
              int from, int to) noexcept;

private:
  // State-variable filter that stays stable at any setting (Zavalishin's form).
  struct Filter {
    float a1{0}, a2{0}, a3{0}, k{1}, s1{0}, s2{0};
    void set(double hz, double q, double rate) noexcept;
    struct Bands { float band, high; };
    Bands next(float in) noexcept;
  };
  struct Hit {
    bool active{false};
    int age{0}, life{0};
    std::uint32_t noise{1};
    float gain{0}, bright{0};
    float fade{1}, fadeStep{0};  // giving way to a newer hit
    float phase1{0}, phase2{0}, bend{1}, tone1{1}, tone2{1}, burst{1}, tail{1}, metal{1}, click{1}, rise{1};
    float hz{0}, bendFall{0}, tone1Fall{0}, tone2Fall{0}, burstFall{0}, tailFall{0}, metalFall{0}, clickFall{0}, riseFall{0};
    float previousNoise{0};
    std::array<float, 6> metalPhase{}, metalStep{};
    Filter noiseFilter, metalFilter;
  };
  static constexpr int kHits = 4;
  struct Voice {
    std::array<Hit, kHits> hits;
    float left{0}, right{0};  // gliding gains
  };

  void giveWay(Voice&, float seconds) noexcept;
  float next(Hit&, int voice) const noexcept;

  std::array<Voice, kDrumVoices> voices;
  double sampleRate{48000.0};
  float glide{0.01f}, noiseLevel{1.0f};
};

}  // namespace resoniq
