// Ranks cabinet IRs for an amp capture from what both measure, by adding
// their response curves and looking at the balance that results.
#pragma once

#include "studio/analysis/CaptureFeatures.h"

#include <vector>

namespace resoniq {

// Where the finished tone should lie. Levels are averages over each region
// against 100 Hz to 5 kHz. These defaults are a starting range chosen for
// guitar, not a standard: change them for bass or for taste.
struct BalanceTarget {
  struct Range { float low, high; };
  Range lowsDb{-6.0f, 2.0f};       // 80 to 250 Hz
  Range midsDb{-2.0f, 5.0f};       // 400 Hz to 1.6 kHz
  Range presenceDb{-8.0f, 3.0f};   // 2.5 to 5 kHz
  Range fizzDb{-60.0f, -14.0f};    // 8 to 16 kHz
  float harshLimitDb{4.0f};        // tallest third octave from 2 to 5 kHz above those on both sides
  float buildUpLimitDb{6.0f};      // tallest third octave from 80 to 250 Hz above the mids
};

struct CabCandidate { juce::String id, name; CaptureFeatures features; };

struct CabMatch {
  juce::String id, name;
  // How far the pair falls outside the target, RMS over the six measures
  // below. The ranking goes by this; 0 means everything is inside.
  float missDb{0.0f};
  float evennessDb{0.0f};     // by how much the cab evens out the amp from 100 Hz to 5 kHz, breaks ties
  float lowsDb{0.0f}, midsDb{0.0f}, presenceDb{0.0f}, fizzDb{0.0f};  // of the pair
  float harshDb{0.0f}, harshHz{0.0f};
  float buildUpDb{0.0f}, buildUpHz{0.0f};
  Thirds combinedDb{};        // for drawing
  juce::String reason;
};

// Best first; the same input always gives the same order. Items that were
// never measured are left out. Empty when the amp itself was not.
std::vector<CabMatch> rankCabinets(const CaptureFeatures& amp, const std::vector<CabCandidate>& cabinets,
                                   const BalanceTarget& target = {});

}  // namespace resoniq
