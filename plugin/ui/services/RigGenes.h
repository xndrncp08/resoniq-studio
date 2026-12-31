// The settings of a rig laid out in a row, so that two versions of it can be
// put next to each other: what differs, by how much, and in which words.
#pragma once

#include <vector>

#include "model/ChainState.h"

namespace t3k::ui {

struct RigGene {
  std::string block;
  juce::String owner;   // the tone it belongs to
  juce::String name;    // "Input", "Decay", "EQ 800 Hz"
  double value = 0;     // 0 to 1 along its own travel
  juce::String figure;  // "+2.1 dB"
};
std::vector<RigGene> genesOf(const ChainState& state);

struct RigChange {
  size_t gene = 0;      // in the row of the first
  juce::String owner, name, from, to;
  double by = 0;        // -1 to 1 of its travel
};
// In signal order. A block that only one of them has is left out: variations
// never add or remove one.
std::vector<RigChange> changesBetween(const std::vector<RigGene>& before, const std::vector<RigGene>& after);

}  // namespace t3k::ui
