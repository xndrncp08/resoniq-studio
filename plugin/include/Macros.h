// Macro knobs: what one holds, and the curves a control can follow.
// How they behave is in plugin/docs/macros.md; the processor's side is
// ProcessorMacros.cpp.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <string>
#include <vector>

#include "BlockControls.h"

enum class ControlCurve { Linear, Log, S };

inline const char* controlCurveName(ControlCurve curve) {
  switch (curve) {
    case ControlCurve::Log: return "log";
    case ControlCurve::S: return "s";
    case ControlCurve::Linear: break;
  }
  return "linear";
}
inline ControlCurve controlCurveFromName(const juce::String& name) {
  if (name == "log") return ControlCurve::Log;
  if (name == "s") return ControlCurve::S;
  return ControlCurve::Linear;
}

// Where a knob at `position` (0..1) puts something that runs from `from` to
// `to` (either may be the larger). Both ends are exact.
//  - Linear: equal steps.
//  - Log: equal ratios, so a frequency moves in octaves. A range that
//    touches zero has none, and takes the 20:1 taper of an audio pot.
//  - S: slow at both ends, quick through the middle.
inline float curveValue(ControlCurve curve, float position, float from, float to) noexcept {
  if (position <= 0.0f)
    return from;
  if (position >= 1.0f)
    return to;
  if (curve == ControlCurve::S) {
    position *= position * (3.0f - 2.0f * position);
  } else if (curve == ControlCurve::Log) {
    const float ratio = from > 0.0f && to > 0.0f ? to / from : to > from ? 20.0f : 0.05f;
    if (std::abs(ratio - 1.0f) > 1.0e-3f)
      position = (std::pow(ratio, position) - 1.0f) / (ratio - 1.0f);
  }
  return from + (to - from) * position;
}

struct MacroAssignment {
  std::string blockId;  // empty: a faceplate parameter
  juce::String target;  // the control's id (BlockControls.h), or the parameter's
  BlockControl control;                         // of a block
  juce::RangedAudioParameter* param = nullptr;  // of the faceplate
  float min = 0.0f;  // where the target sits at 0 and at 1, in its own unit;
  float max = 1.0f;  // `min` above `max` inverts
  ControlCurve curve = ControlCurve::Linear;
};

struct Macro {
  juce::String name;
  std::vector<MacroAssignment> assignments;
};
