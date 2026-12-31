// Guided calibration of one instrument: be quiet, play softly, play hard,
// ring the open strings. From that come its input gain and gate threshold,
// and a record of how it measures. Feed it the raw input, before gain and
// gate, on one thread that is not the audio thread (AudioTap brings it over).
#pragma once

#include "studio/analysis/EqModel.h"
#include "studio/analysis/JsonFile.h"
#include "studio/analysis/Spectrum.h"

#include <memory>
#include <optional>
#include <vector>

namespace resoniq {

struct Instrument {
  juce::String name;
  std::vector<int> tuning{40, 45, 50, 55, 59, 64};  // MIDI notes, low to high

  float noiseDb{-120.0f};        // RMS at rest, dBFS
  float noisePeakDb{-120.0f};    // highest peak at rest from 80 Hz to 5 kHz, the range a gate listens to
  int humHz{0};                  // 50 or 60 when mains hum stands clear of the noise
  float humDb{-120.0f};          // of the hum with its harmonics, RMS
  float softRmsDb{0.0f}, softPeakDb{0.0f};
  float hardRmsDb{0.0f}, hardPeakDb{0.0f};
  float dynamicRangeDb{0.0f};    // hard against soft, RMS
  float brightnessHz{0.0f};      // balance point of the spectrum in hard playing, 60 Hz to 12 kHz

  struct String {
    int note{0};                 // MIDI
    float hz{0.0f}, cents{0.0f}; // as tuned, and how far that is off
    // Stretch of the partials, B in f(n) = n f sqrt(1 + B n^2). Empty when
    // too few partials were clear.
    std::optional<float> inharmonicity;
  };
  std::vector<String> strings;   // only those that were heard
  juce::var saved;               // as read, with fields a newer version added
};

struct PassportSettings {
  float inputGainDb{0.0f};       // -24 to 24
  float gateThresholdDb{-80.0f}; // dBFS after the input gain, -100 to 0
  float peakDb{0.0f};            // where hard playing will then peak
  juce::StringArray warnings;    // with the numbers behind them
};
// The gate opens 6 dB above the loudest noise at rest, and never closer than
// 6 dB to soft playing unless the noise leaves no room.
PassportSettings apply(const Instrument& instrument, float targetPeakDb = -12.0f);

class GuitarPassport {
public:
  enum class Stage { idle, silence, soft, hard, strings, done };

  void start(double sampleRate, const juce::String& name, const std::vector<int>& tuning = Instrument().tuning);
  void process(const float* input, int numSamples);
  // Ends the open strings early; those not heard are left out.
  void finishStrings();
  void repeatStage();

  Stage stage() const noexcept { return now; }
  float progress() const noexcept;        // 0..1 within the stage
  // Why the last attempt at this stage was thrown away. Nothing more is
  // measured until repeatStage().
  const juce::String& problem() const noexcept { return complaint; }
  // Filled in as the stages pass, complete at `done`.
  const Instrument& result() const noexcept { return instrument; }
  juce::StringArray remainingStrings() const;
  // The open strings as they come in, by their place in the tuning: how much
  // of what it takes is heard, 0 to 1, and the one that rings now, or -1.
  float heardOf(std::size_t string) const noexcept;
  int ringing() const noexcept { return ringingNow; }

private:
  void enter(Stage stage);
  void fail(const juce::String& why);
  void endBlock();   // 100 ms
  void finishSilence();
  void finishPlaying();
  void hearString();

  Stage now{Stage::idle};
  juce::String complaint;
  Instrument instrument;
  double rate{48000.0};
  int blockLength{4800}, settling{0};

  std::vector<float> block;                 // the 100 ms being gathered
  std::vector<float> take;                  // silence, or the playing that counts
  std::vector<float> levels, peaks;         // of each block that counts, dBFS
  std::vector<float> history;               // the latest window, for the strings
  std::unique_ptr<PowerSpectrum> spectrum;
  std::vector<float> power, scratch;
  float lastHz{0.0f};
  int steady{0}, ringingNow{-1};
  struct Heard { std::vector<float> hz, stretch; };
  std::vector<Heard> heard;                 // one for each string of the tuning
};

// Several instruments in one file.
class PassportBook {
public:
  std::vector<Instrument> instruments;
  juce::Result save(const juce::File& file) const;
  juce::Result load(const juce::File& file);  // on failure the book stays as it was

private:
  juce::var root;
};

}  // namespace resoniq
