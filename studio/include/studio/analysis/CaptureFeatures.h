// What an amp capture or a cabinet IR sounds like, as numbers with units.
// The same capture always gives the same numbers, so they can be cached.
#pragma once

#include "studio/analysis/Spectrum.h"

#include <functional>

namespace resoniq {

struct CaptureFeatures {
  // Raise this when a measurement changes meaning, so caches are redone.
  static constexpr int kVersion = 1;

  bool valid{false};
  juce::String problem;  // why not, when valid is false

  // Gain per third octave at playing level. 0 dB is the average from 100 Hz
  // to 5 kHz, which every level below refers to.
  Thirds responseDb{};
  float centroidHz{0.0f};        // balance point of the curve between 50 Hz and 12 kHz
  float tiltDbPerOctave{0.0f};   // slope from 100 Hz to 6.3 kHz
  float lowDb{0.0f};             // 80 to 250 Hz
  float midDb{0.0f};             // 400 Hz to 1.6 kHz
  float presenceDb{0.0f};        // 2.5 to 6.3 kHz
  float lowEdgeHz{0.0f}, highEdgeHz{0.0f};  // where the curve ends, 10 dB down

  // An IR is linear and silent, and reads exactly these defaults.
  float onsetDb{0.0f};           // input peak in dBFS where a 220 Hz tone has lost 1 dB; 0 = clean to full scale
  float compressionDb{0.0f};     // what is lost of a 24 dB step in playing level
  std::array<float, 4> harmonicDb{-120.0f, -120.0f, -120.0f, -120.0f};  // 2nd to 5th, tone at -12 dBFS
  float noiseDb{-120.0f};        // output with nothing going in, against the output of a tone at -18 dBFS
  float attackDb{0.0f};          // how much a pick attack is pushed down towards the body of the note

  // The features as comparable numbers: hertz as octaves, floors where a
  // difference can no longer be heard.
  static constexpr int kCount = 14;
  std::array<float, kCount> vector() const noexcept;
  struct Info {
    const char* key;
    const char* low;   // in words, for a value below average
    const char* high;
    const char* unit;
    float scale;       // a clearly audible difference; one step on the map
    float direction;   // which way is "brighter" or "more driven", to fix the map's signs
  };
  static const std::array<Info, kCount>& info() noexcept;
};

// Runs mono audio through the capture in place, in blocks of up to
// `blockSize`. Not for the audio thread: takes as long as the capture needs
// for kMeasureSeconds of audio.
using CaptureProcess = std::function<void(float*, int)>;
inline constexpr double kMeasureSeconds = 7.6;
CaptureFeatures measureCapture(const CaptureProcess& process, double sampleRate, int blockSize = 512);

// Straight from an impulse response's samples.
CaptureFeatures measureIr(const float* samples, int count, double sampleRate);

}  // namespace resoniq
