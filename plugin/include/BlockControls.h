// One control of a chain block, addressed by name.
//
// Macros, Tone Morph and Tone Genetics all read and move the same controls
// the knobs do. This is the one list of what those controls are, the unit
// each is stored in, and how a value travels between two settings: gains in
// dB, frequencies and times in octaves, shares straight.
//
// Values are the ones the setters take: 0..1 for the block's gains (even in
// dB over ±24) and mix, 0 or 1 for switches, dB and Hz for the EQ, a pedal
// parameter in its own unit (FxParamSpec).
#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include <optional>
#include <vector>

struct ChainBlock;

struct BlockControl {
  enum class Kind : juce::uint8 {
    Enabled, Normalize, InputGain, OutputGain, Mix,
    EqEnabled, EqPre, EqType, EqFreq, EqGain, EqQ,
    Fx
  };
  Kind kind = Kind::Enabled;
  int index = 0;  // EQ band or pedal parameter

  bool operator==(const BlockControl&) const = default;
};

struct ControlSpec {
  float min = 0.0f;
  float max = 1.0f;
  bool isLog = false;
  bool isSwitch = false;

  // `position` 0 gives exactly `a`, 1 exactly `b`; a switch flips halfway.
  float between(float a, float b, float position) const noexcept;
};

namespace block_controls {

// Every control a snapshot holds, for a block of this type.
std::vector<BlockControl> of(const ChainBlock& block);

ControlSpec spec(const ChainBlock& block, BlockControl control) noexcept;

float get(const ChainBlock& block, BlockControl control) noexcept;
// Audio thread (under chainMutex) or message thread (same): out-of-range
// values clamp, and nothing allocates. The value lands where the knob would
// put it, so the control's own glide carries the sound there.
void set(ChainBlock& block, BlockControl control, float value) noexcept;

// The same control in a stored block (serializeBlockSettings). Reading what
// isn't there gives the default a restore would.
float get(const juce::ValueTree& settings, const ChainBlock& block, BlockControl control);
void set(juce::ValueTree& settings, const ChainBlock& block, BlockControl control, float value);

// "enabled", "inputGain", "outputGain", "mix", "normalize", "eqEnabled",
// "eqPre", "eq0.type" / ".freq" / ".gain" / ".q" (the band index
// setBlockEqBand takes), "fx.<parameter id>". Persisted: never change one.
juce::String id(const ChainBlock& block, BlockControl control);
std::optional<BlockControl> fromId(const ChainBlock& block, const juce::String& id);

}  // namespace block_controls
