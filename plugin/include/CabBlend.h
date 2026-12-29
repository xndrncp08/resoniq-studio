#pragma once
// Up to four microphones on one cabinet, blended into a single kernel: each
// microphone's impulse response is levelled, panned, delayed, filtered and
// flipped offline, and the sum is convolved once. The result is what a
// cabinet block per microphone, side by side, would add up to.
//
// Pure maths on buffers. Allocates freely: never call it on the audio thread.

#include <juce_audio_basics/juce_audio_basics.h>

#include <cstdint>
#include <optional>
#include <vector>

namespace cab_blend {

constexpr int kMaxMics = 4;

// Hard cap on loaded IR length. Bounds memory and engine-build time for
// arbitrary downloads while comfortably covering any published reverb IR
// (the longest cathedral tails run ~8 s).
constexpr double kMaxIrSeconds = 10.0;

struct Mic {
  float levelDb{0.0f};    // -60 .. +12, on top of the file's unit-energy gain
  float pan{0.5f};        // 0 = left, 1 = right; centre leaves both sides at unity
  float delayMs{0.0f};    // 0 .. 50
  float lowCutHz{0.0f};   // 20 .. 2000, 12 dB per octave; 0 = off
  float highCutHz{0.0f};  // 500 .. 20000, 12 dB per octave; 0 = off
  bool invert{false};
  bool on{true};
  bool solo{false};  // while any microphone is soloed, only those play

  /** Set a control by its chain-state name, clamped to its range. False for
      a name or a value there is no such thing as. */
  bool set(const juce::String& name, const juce::var& value);
  void write(juce::DynamicObject& out) const;

  bool operator==(const Mic& o) const {
    return levelDb == o.levelDb && pan == o.pan && delayMs == o.delayMs &&
           lowCutHz == o.lowCutHz && highCutHz == o.highCutHz && invert == o.invert &&
           on == o.on && solo == o.solo;
  }
  bool operator!=(const Mic& o) const { return !(*this == o); }
};

/** The controls Mic::set takes and Mic::write writes. */
inline constexpr const char* kMicControls[] = {"level",   "pan",    "delay", "lowCut",
                                               "highCut", "invert", "on",    "solo"};

struct Ir {
  juce::AudioBuffer<float> samples;  // one or two channels, at sampleRate
  double sampleRate{0.0};
  float unitGain{1.0f};  // see unitEnergyGain
};

/** An audio file's bytes as an IR; nothing if they don't hold one. */
std::optional<Ir> decode(const std::vector<uint8_t>& fileBytes);

/** Attenuation-only gain that brings an IR to unit energy as convolved at
    the chain's base rate. */
float unitEnergyGain(const juce::AudioBuffer<float>& samples, double sampleRate);

/** The kernel JUCE convolves for Trim::yes, Normalise::no at the base rate
    (juce_Convolution.cpp). `trimStart` off keeps the silence ahead of it. */
juce::AudioBuffer<float> baseRateKernel(const juce::AudioBuffer<float>& file, int numChannels,
                                        double fileSampleRate, bool trimStart = true);

/** Every IR at the base rate on one time line: only the silence they all
    start with is gone, so the microphones keep the distances they were
    recorded at. Missing IRs come back empty. */
std::vector<juce::AudioBuffer<float>> align(const std::vector<std::optional<Ir>>& irs);

struct Kernels {
  juce::AudioBuffer<float> mono;    // the left channels, pans left out
  juce::AudioBuffer<float> stereo;  // empty when every microphone sounds the same on both sides
};

/** The combined kernel of `mics`, `irs[i]` belonging to `mics[i]`. Silent
    when no microphone plays. */
Kernels blend(const std::vector<Mic>& mics, const std::vector<std::optional<Ir>>& irs);

}  // namespace cab_blend
