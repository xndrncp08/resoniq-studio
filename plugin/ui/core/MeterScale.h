// Shared meter scale and colour ramp (port of meterColor.ts + the level →
// colour math in BlockLed.tsx) for DbMeter, DotMeter, BlockLed and the
// gallery energy glow: titanium, then amber, then the alert colour.
#pragma once

#include <juce_graphics/juce_graphics.h>

#include <algorithm>

namespace t3k::ui::meter {

inline constexpr float kMinDb = -60.0f;
// Top of the scale = 0 dBFS: the last dot lights exactly at clipping.
inline constexpr float kMaxDb = 0.0f;

// Level → 0..1 along the scale, clamped.
inline float unit(float db) { return std::clamp((db - kMinDb) / (kMaxDb - kMinDb), 0.0f, 1.0f); }

// Dot colour along the rail: 0 = bottom, 1 = top. Quiet dots stay metal, so
// amber appears only once there is real signal.
inline juce::Colour gradientColour(float position) {
  const juce::Colour quiet(0xff8c8276), amber(0xffff9f2e), hot(0xfff0563a);
  if (position <= 0.6f) return quiet.interpolatedWith(amber, position / 0.6f);
  return amber.interpolatedWith(hot, (position - 0.6f) / 0.4f);
}

// Gallery tile energy (BlockLed.tsx useBlockEnergy)
struct Energy {
  juce::Colour colour;
  float unit;      // full-scale level 0..1
  float presence;  // noise-gated intensity 0..1
};

// NAM captures idle around -50..-40 dB, so the glow fades in across that band
// while its intensity keeps tracking the full scale up to 0 dBFS.
inline Energy energy(float db) {
  constexpr float kGateOffDb = -50.0f, kGateOnDb = -40.0f;
  const juce::Colour dark(0xff24221f), quiet(0xffa8641f), amber(0xffff9f2e), hot(0xfff0563a);

  const auto lerp = [](juce::Colour a, juce::Colour b, float t) {
    const auto mix = [t](juce::uint8 x, juce::uint8 y) {
      return static_cast<juce::uint8>(juce::roundToInt(x + (y - x) * t));
    };
    return juce::Colour(mix(a.getRed(), b.getRed()), mix(a.getGreen(), b.getGreen()),
                        mix(a.getBlue(), b.getBlue()));
  };
  // Dim and full amber plateaus with short crossfades, alert at the top.
  const auto levelColour = [&](float u) {
    constexpr float fade = 0.06f, toAmber = 0.5f, toHot = 0.85f;
    if (u < toAmber - fade) return quiet;
    if (u < toAmber + fade) return lerp(quiet, amber, (u - (toAmber - fade)) / (fade * 2));
    if (u < toHot - fade) return amber;
    if (u < toHot + fade) return lerp(amber, hot, (u - (toHot - fade)) / (fade * 2));
    return hot;
  };

  const float u = unit(db);
  const float gate = std::clamp((db - kGateOffDb) / (kGateOnDb - kGateOffDb), 0.0f, 1.0f);
  return {lerp(dark, levelColour(u), gate), u, gate * u};
}

}  // namespace t3k::ui::meter
