// The captures and cabinets the app holds itself: in the rig, in its presets,
// and in folders the player named. Nothing is fetched. look() is for the message
// thread. list() and open() are for one worker at a time, and measure() may run
// beside them.
#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#include "studio/analysis/CaptureFeatures.h"

class ToneShelf {
public:
  struct Held {
    juce::String id;     // of its contents: one tone, however many hold it
    bool cabinet = false;
    juce::String title;    // of the tone
    juce::String capture;  // which one of the tone's
    juce::String gear;     // as in the catalog, "" when unknown
    int modelId = 0;       // as the rig's blocks name it
    juce::String place;    // the preset or the folder it was found in, "" for the rig
    juce::File file;       // where it lies: a preset, or the capture itself
  };
  // What the engine takes: the tone with this capture first, and its bytes.
  struct Contents {
    juce::String tone;
    std::vector<uint8_t> bytes;
  };

  virtual ~ToneShelf() = default;
  // Message thread: notes what is in the rig now.
  virtual void look() = 0;
  // What the rig holds first, then the presets in their order, then the
  // folders. Slow the first time; files that did not change are not read again.
  virtual std::vector<Held> list(const juce::StringArray& folders, const std::atomic<bool>& stop) = 0;
  // Empty bytes when it is gone.
  virtual Contents open(const Held& held) = 0;
  // Takes about as long as the capture needs for a few seconds of audio.
  virtual resoniq::CaptureFeatures measure(const Held& held, const Contents& contents, const std::atomic<bool>& stop) = 0;
};

// The one behind the app. `rig` gives the rig as saved, with the bytes of what it plays.
class PresetManager;
std::unique_ptr<ToneShelf> makeToneShelf(const PresetManager& presets, std::function<juce::ValueTree()> rig);
