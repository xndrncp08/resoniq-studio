// Faders, automation and routing, worked out once from the session so the
// audio thread only has to read them. The player and offline rendering both
// mix through mixBlock().
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include "studio/recording/SessionData.h"

namespace resoniq::rec {

// Level and pan of one strip. Automation is worked out every 256 samples of
// the timeline and slides in between, so the result does not depend on the
// block size and a step in it never clicks.
struct StripGain {
  bool audible{true};  // mute and solo
  float left{1.0f}, right{1.0f};  // the faders, where nothing is automated
  double levelDb{0.0}, pan{0.0};
  AutomationLane level, position;  // used where they have points

  void fill(std::int64_t at, bool moving, float* left, float* right, int n) const noexcept;

private:
  void evaluate(std::int64_t at, float& left, float& right) const noexcept;
};

struct MixPlan {
  struct Strip {
    StripGain gain;
    bool isBus{false};
    int bus{-1};  // where it goes: the number of a bus, or -1 for the master
    int number{-1};  // of this bus
  };
  std::vector<Strip> strips;  // in the order of the session's tracks
  StripGain master;
  int numBuses{0};

  explicit MixPlan(const SessionData&);
};

// 0 dB on both sides in the middle, and 3 dB up on the side it is turned to,
// so a sound keeps its power as it moves.
void panGains(double pan, float& left, float& right) noexcept;

// Buffers for mixing blocks of up to maxBlock.
struct MixBuffers {
  juce::AudioBuffer<float> strip, gains, master, buses;
  MixBuffers(int numBuses, int maxBlock) : strip(2, maxBlock), gains(2, maxBlock), master(2, maxBlock), buses(2 * std::max(1, numBuses), maxBlock) {}
};

// What differs between playing live and rendering offline.
struct MixSource {
  virtual ~MixSource() = default;
  // Puts a strip's audio before its fader into two channels. False if silent.
  virtual bool pull(int strip, float* left, float* right, int n) noexcept = 0;
  // May smooth the gains about to be used, and look at the result. Strip -1 is the master.
  virtual void adjustGains(int /*strip*/, float* /*left*/, float* /*right*/, int /*n*/) noexcept {}
  // While a strip moves to another bus: how much of it still goes to the old one.
  struct OldRoute {
    const float* share{nullptr};
    int bus{-1};
  };
  virtual OldRoute oldRoute(int /*strip*/, int /*n*/) noexcept { return {}; }
  virtual void meter(int /*strip*/, const float* /*left*/, const float* /*right*/, int /*n*/) noexcept {}
};

// Mixes [at, at + n) and adds it to `left` and `right`. n is at most the size
// of the buffers. When not `moving`, the timeline stands still at `at`.
void mixBlock(const MixPlan&, MixBuffers&, MixSource&, std::int64_t at, bool moving, float* left, float* right, int n) noexcept;

}  // namespace resoniq::rec
