// MIDI mapping engine snapshot (port of midiMap.ts).
#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace t3k::ui {

enum class MidiSource { cc, note, program };

struct MidiMapping {
  juce::String targetId;
  MidiSource source = MidiSource::cc;
  int number = 0;
  // The span of the target's travel it plays (0..1, either way round), and how.
  double min = 0, max = 1;
  bool invert = false;
  juce::String curve{"linear"};  // "linear", "log" or "s"
  // "absolute" (a pedal), "toggle" or "momentary"; "trigger" has no choice.
  juce::String mode{"absolute"};
  bool highRes = false;  // CC n with CC n + 32, for a finer sweep
};

struct MidiMapState {
  // 0 = omni, 1-16 = that channel only.
  int channel = 0;
  // Target armed for learn ("" when idle).
  juce::String learnTargetId;
  std::vector<MidiMapping> mappings;

  static MidiMapState parse(const juce::var& v);
  const MidiMapping* mappingFor(const juce::String& targetId) const;
};

}  // namespace t3k::ui
