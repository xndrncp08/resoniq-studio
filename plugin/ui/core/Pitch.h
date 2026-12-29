// Chromatic tuner math: frequency → nearest note + cents offset.
#pragma once

#include <juce_core/juce_core.h>

#include <cmath>

namespace t3k::ui::pitch {

// Cents window considered "in tune".
inline constexpr float kInTuneCents = 5;

struct Note {
  juce::String name;  // "C" .. "B", sharps as "C♯"
  int octave = 0;
  float cents = 0;  // -50 .. 50 from the nearest semitone
};

inline Note fromFrequency(float hz) {
  static const char* const kNames[] = {"C", "C\xe2\x99\xaf", "D", "D\xe2\x99\xaf", "E",  "F",
                                       "F\xe2\x99\xaf", "G", "G\xe2\x99\xaf", "A", "A\xe2\x99\xaf", "B"};
  const double midi = 69 + 12 * std::log2(hz / 440.0);
  const int nearest = static_cast<int>(std::round(midi));
  Note note;
  note.name = juce::String::fromUTF8(kNames[((nearest % 12) + 12) % 12]);
  note.octave = static_cast<int>(std::floor(nearest / 12.0)) - 1;
  note.cents = static_cast<float>((midi - nearest) * 100);
  return note;
}

}  // namespace t3k::ui::pitch
