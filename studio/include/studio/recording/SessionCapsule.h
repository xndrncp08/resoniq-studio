// A whole session in one file, to keep or to send: a zip with the session, the
// audio its takes use, and the captures and cabinets the caller may pass on.
// These functions block, so call them from a background thread.
//
// Rigs travel exactly as they are in the session data. If one of yours holds
// the contents of a capture, or a path that names a person, take that out of
// the copy of the data given to exportCapsule.
#pragma once

#include "studio/recording/Exporter.h"

namespace resoniq {

struct CapsuleAsset {
  juce::File file;
  juce::String name, sourceId;   // sourceId: where to get it again
  bool redistributable{false};   // only if its licence allows passing it on
};

struct CapsuleReport {
  juce::File result;                  // the capsule, or the new session's folder
  std::vector<CapsuleAsset> assets;   // came along; after an import, `file` is where they are now
  std::vector<CapsuleAsset> leftOut;  // to be fetched again by name and sourceId
  juce::StringArray missingAudio;     // was already gone when the capsule was made
  bool cancelled{false};
};

struct CapsuleLimits {
  int files{20000};
  juce::int64 bytes{juce::int64{1} << 40};
};

// Replaces `target` only once the capsule is complete.
juce::Result exportCapsule(const SessionData&, const juce::File& audioFolder, const std::vector<CapsuleAsset>&,
                           const juce::File& target, CapsuleReport&, const Progress& = {});

// Makes `newFolder`, which must not exist, then Session::open() can read it.
// Everything is checked in a folder beside it first; if anything is wrong,
// nothing is left behind.
juce::Result importCapsule(const juce::File& capsule, const juce::File& newFolder, CapsuleReport&, const Progress& = {},
                           CapsuleLimits = {});

}  // namespace resoniq
