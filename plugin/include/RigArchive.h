// A rig as JSON, for what outlives the moment: the take it was recorded with,
// its earlier versions, a session sent to someone else. The parts of a rig that
// are files (captures, cabinet responses, artwork) are kept once each in a
// folder, named by their contents, and the JSON holds the names.
#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace t3k::rig_archive {

// Where the files are kept. Nothing in here is ever thrown away by itself: a
// recording from last year still needs its amp.
juce::File defaultStore();

// {"node": type, <properties>, "parts": [children]}; a binary property becomes
// {"file": name}. Void, with `error` set, if a file could not be written.
juce::var fromTree(const juce::ValueTree&, const juce::File& store, juce::String& error);

// Invalid if this is no rig. A file that is gone leaves its property out, and
// its name in `missing`.
juce::ValueTree toTree(const juce::var&, const juce::File& store, juce::StringArray* missing = nullptr);

}  // namespace t3k::rig_archive
