// Is the rig well? What the engine measured about itself, read into plain
// structs, turned into findings (resoniq::diagnoseRig and a few that only the
// chain knows of), each with something to do about it. Message thread.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "model/ChainState.h"
#include "studio/analysis/RigDiagnostics.h"

namespace t3k::ui {

class Services;

// Processor::getPerformanceMetrics, typed.
struct RigLoad {
  struct Block {
    std::string id;
    juce::String name;
    ChainSide side = ChainSide::left;
    bool on = true;
    double us = 0, peakUs = 0;
    juce::int64 faults = 0;
  };
  double sampleRate = 0, budgetUs = 0, percent = 0, peakPercent = 0, latencyMs = 0;
  int bufferSize = 0, latencySamples = 0;
  juce::int64 callbacks = 0, overBudget = 0, runawayEvents = 0, nonFiniteEvents = 0;
  bool runaway = false;
  std::vector<Block> blocks;  // in signal order

  double seconds() const { return static_cast<double>(callbacks) * budgetUs / 1.0e6; }
  static RigLoad parse(const juce::var& metrics, const ChainState& chain);
};

// The highest levels seen while it was looked at, in dBFS.
struct RigPeaks {
  std::optional<float> input, output;  // input: at the interface, before the Input knob
  std::map<std::string, float> into;   // per block
  void raise(std::optional<float>& peak, float level) { peak = std::max(peak.value_or(level), level); }
};

struct RigFinding {
  using Severity = resoniq::Finding::Severity;
  // What the key on it does. `none`: something only the player can do.
  enum class Act { none, turnBlockDown, turnBlockUp, turnOutputDown, moveAfter, lighter, multiCore, bypass, settings, letThrough, loadAgain };
  Severity severity = Severity::note;
  juce::String title, evidence, fix;
  Act act = Act::none;
  juce::String label;     // of the key
  std::string block, other;  // what it is about; where to move it
  double db = 0;
};

std::vector<RigFinding> findingsFor(const RigLoad& load, const ChainState& chain, const RigPeaks& peaks);
// Do it through the engine's own controls. False when it could not be done.
bool remedy(const RigFinding& finding, Services& services);

}  // namespace t3k::ui
