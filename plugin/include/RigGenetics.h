// Tone Genetics: controlled variations of a rig's settings. Pure: settings
// in, settings out, and the same input always gives the same child. The
// processor's side (candidates, auditions, lineage) is ProcessorGenetics.cpp.
//
//  - Mutation moves each setting by at most `amount` times its own reach: a
//    little for output levels, further for drive, tone and time. Switches
//    never mutate, nor does anything that isn't heard (a block or an EQ that
//    is off, a fully wet or fully dry mix, a flat EQ band outside an amp).
//  - Crossover takes each block's settings from one parent or the other, its
//    EQ separately, so the gains that were balanced together stay together.
//  - The level guard keeps the moves that make a rig louder, added up, under
//    kLevelGuardDb, and those that make it quieter too. Gains give way before
//    character does. It works on estimates, not on a rendering.
#pragma once

#include <juce_core/juce_core.h>

#include <vector>

#include "BlockControls.h"

struct Gene {
  int block = 0;  // position in the rig; the genes of one block share it
  BlockControl control;
  ControlSpec spec;
  const char* param = "";  // a pedal parameter's id and unit (FxParamSpec)
  const char* unit = "";
  bool isAmp = false;  // of a NAM block: its input gain is drive
  float a = 0.0f;      // what each parent has it at; the same for one parent
  float b = 0.0f;
  bool locked = false;  // stays at `a`
};

class RigGenetics {
public:
  static constexpr float kLevelGuardDb = 4.0f;

  enum class Group { Gains, Eq, Effects };  // what is locked together
  static Group groupOf(BlockControl control) noexcept;

  // Position of a value along its control's travel, 0..1 (in octaves for a
  // frequency or a time).
  static float travelOf(const ControlSpec& spec, float value) noexcept;
  // The furthest a full amount moves this setting, as a share of its travel.
  static float reachOf(const Gene& gene) noexcept;

  explicit RigGenetics(std::vector<Gene> genes) : genes(std::move(genes)) {}

  // Child `index` of `seed`, a value per gene in their order. `amount` 0..1;
  // at 0 the child is the parent, or a pure crossover of two.
  std::vector<float> breed(juce::uint32 seed, int index, float amount) const;

  // The most a set of values can be louder (first) and quieter (second)
  // than another, in dB, by the guard's estimates.
  std::pair<float, float> levelShift(const std::vector<float>& from,
                                     const std::vector<float>& to) const;

private:
  std::vector<float> cross(juce::uint64 seed) const;
  bool isHeard(size_t gene, const std::vector<float>& values) const;
  float levelOf(const std::vector<float>& values) const;

  std::vector<Gene> genes;
};
