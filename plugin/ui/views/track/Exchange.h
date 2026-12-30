// What comes into a session from outside, and what may leave it: audio files,
// and the captures and cabinets of its rigs with the licences they are under.
// Everything here runs on any thread.
#pragma once

#include "studio/recording/SessionCapsule.h"

namespace t3k::ui::track {

inline constexpr const char* kCapsuleExtension = ".resoniqsession";

// Copies a file into the session's Audio folder at the session's rate, as a
// take with nothing but what is heard. Nothing is left behind if it fails.
juce::Result importAudio(const juce::File& from, const juce::File& audioFolder, double sampleRate, resoniq::Take&,
                         const resoniq::Progress& = {});
bool isAudio(const juce::File&);
// Onto that track, or a new audio track named after the file.
bool placeAudio(resoniq::SessionData&, const resoniq::Take&, const juce::String& trackId, std::int64_t start);

// A session to give away. Its rigs hold no path of this computer, and each file
// they use is listed with whether its licence lets it be passed on.
struct Parcel {
  resoniq::SessionData data;
  std::vector<resoniq::CapsuleAsset> assets;
};
Parcel parcelOf(const resoniq::SessionData&, const juce::File& rigFiles);
// Only what plainly may be: public domain, and attribution without a ban on
// commercial use or changes. Anything else, and anything unknown, stays.
bool mayBeShared(const juce::String& licence);

// "Name, Name and 3 more", each once.
juce::String listOf(const std::vector<resoniq::CapsuleAsset>&, int most = 3);

}  // namespace t3k::ui::track
