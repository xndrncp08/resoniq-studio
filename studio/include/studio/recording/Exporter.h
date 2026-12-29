// Bounces a session to files: the same mix the player makes, sample for
// sample, as fast as the disk allows. These functions block, so call them from
// a background thread with a copy of the session's data.
//
// Guitar tracks are exported from their wet files. A track that is playing
// through the live rig has to be reamped first to sound the same.
#pragma once

#include <functional>

#include "studio/recording/SessionData.h"

namespace resoniq {

// Called with 0 to 1. Return false to cancel: nothing is left behind.
using Progress = std::function<bool(double)>;

struct ExportSettings {
  enum class Type { wav, aiff, flac };
  Type type{Type::wav};
  int bits{24};            // 16 or 24, or 32 for float (WAV only)
  double sampleRate{0.0};  // 0 for the session's own
  bool dither{true};       // triangular, one step wide; 16 and 24 bit only
  bool normalise{false};   // stems share one gain, so they still add up to the mix
  double peakDb{-1.0};     // where normalising puts the highest sample
  std::int64_t start{0}, end{-1};  // -1: the end of the last clip
};

struct ExportReport {
  struct Item {
    juce::File file;
    juce::String name;
    float peakDb{-100.0f};  // over 0 a 16 or 24 bit file is clipped
  };
  std::vector<Item> files;
  juce::StringArray problems;  // audio that was missing, and is silent in the export
  bool cancelled{false};
};

// Replaces `target` only once the new file is complete.
juce::Result exportMix(const SessionData&, const juce::File& audioFolder, const ExportSettings&, const juce::File& target,
                       ExportReport&, const Progress& = {});
// One file per track that can be heard, through its bus and the master, into `folder`.
juce::Result exportStems(const SessionData&, const juce::File& audioFolder, const ExportSettings&, const juce::File& folder,
                         ExportReport&, const Progress& = {});

}  // namespace resoniq
