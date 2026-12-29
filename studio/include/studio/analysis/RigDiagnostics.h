// Turns measured facts about a running rig into findings: what is wrong, the
// numbers that show it, and what to do. A fact that is not supplied is never
// guessed at, so it can lead to no finding.
#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <optional>
#include <vector>

namespace resoniq {

struct BlockFacts {
  enum class Kind { amp, cabinet, other };
  juce::String name;
  Kind kind{Kind::other};
  int lane{0}, position{0};  // order within the lane
  bool bypassed{false};
  std::optional<float> peakInDb, peakOutDb;  // dBFS, highest since the facts were last reset
  std::int64_t clippedSamples{0};            // that the block itself cut off
  std::optional<double> cpuMicros;           // per callback
  int latencySamples{0};                     // that it adds right now
  std::optional<double> nativeSampleRate;    // what a capture was made at
  bool resampled{false};                     // the engine converts for it
  std::optional<float> dcOffset;             // mean of the output, as a gain
};

struct LanePair {
  int first{0}, second{1};
  float correlation{0.0f};                   // -1..1, before they are mixed
  float firstDb{0.0f}, secondDb{0.0f};       // RMS at the mix
};

struct RigFacts {
  double sampleRate{0.0};
  int blockSize{0};
  std::optional<float> inputPeakDb, outputPeakDb;  // at the converters
  std::int64_t inputClips{0}, outputClips{0};      // samples at or over full scale
  std::int64_t dropouts{0};
  std::optional<double> chainMicros;               // whole callback; the blocks' sum if not given
  int deviceLatencySamples{0};                     // input and output together, buffers included
  std::vector<BlockFacts> blocks;
  std::vector<LanePair> lanes;
};

struct Finding {
  enum class Severity { problem, warning, note };  // audible now, likely to matter, worth knowing
  enum class Kind {
    inputClipping, outputClipping, blockClipping, tooHot, tooQuiet, phaseCancellation, cpu, latency, cabinetBeforeAmp,
    sampleRateMismatch, dcOffset
  };
  Severity severity{Severity::note};
  Kind kind{Kind::cpu};
  juce::String title, evidence, fix;
  int block{-1};       // index into RigFacts::blocks, -1 for the whole rig
  float weight{0.0f};  // orders findings of the same severity, 1 = at the limit
};

// Most serious first.
std::vector<Finding> diagnoseRig(const RigFacts& facts);

}  // namespace resoniq
