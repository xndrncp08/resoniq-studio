// Reading and writing the small files that must never be left half done.
#pragma once

#include <juce_core/juce_core.h>

namespace resoniq::rec {

// The old contents stay in place until the new ones are safely on the disk.
juce::Result writeAtomically(const juce::File&, const juce::String& text);

// Fails, with a reason, on a missing or damaged file.
juce::Result readJson(const juce::File&, juce::var& out);
juce::String toJson(const juce::var&);

// True for a name that can only mean a file directly inside a folder.
bool isPlainName(const juce::String&);

// Makes a name typed by a person safe to use as part of a file name.
juce::String fileNameFrom(const juce::String& typed, const juce::String& fallback);

}  // namespace resoniq::rec
