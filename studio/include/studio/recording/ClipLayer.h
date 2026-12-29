// One track's clips as audio: everything that happens before the fader.
// Reads files, so never on the audio thread. The player's streaming thread and
// offline rendering use the same code, which is why they sound the same.
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "studio/recording/SessionData.h"

namespace resoniq::rec {

// The files of a session's Audio folder, opened when first needed.
class AudioFiles {
public:
  explicit AudioFiles(juce::File audioFolder, double sessionRate);
  // Fills two channels with n samples. Mono goes to both. Silence outside the
  // file, and for a file that cannot be read, which is then in problems().
  void read(const juce::String& name, std::int64_t start, int n, float* left, float* right);
  const juce::StringArray& problems() const noexcept { return failures; }

private:
  struct Open {
    juce::String name;
    std::unique_ptr<juce::AudioFormatReader> reader;  // null: failed before
    std::int64_t lastUsed{0};
  };
  juce::File folder;
  double rate;
  juce::AudioFormatManager formats;
  std::vector<Open> open;
  std::int64_t uses{0};
  juce::StringArray failures;
};

struct ClipLayer {
  struct Part {
    juce::String file;
    std::int64_t start{0}, end{0};  // on the timeline
    std::int64_t fileOffset{0};     // file sample = timeline sample + this
    float gain{1.0f};
    Fade fadeIn, fadeOut;
  };
  std::vector<Part> parts;
  int edge{240};  // length of the ramps where playing starts or jumps

  // The heard takes of a track: their wet files, or the dry ones.
  static ClipLayer of(const Track&, bool dry, double sampleRate);
  bool isSameAs(const ClipLayer&) const;
};

// Renders a layer along the way the transport goes: from a start, and round
// the loop if there is one.
//
// Where playing starts, and where it jumps back, a clip that is already under
// way is ramped in, and at a jump what was sounding is ramped out. A clip that
// begins right there is left alone, so its attack is untouched and a loop cut
// to length stays seamless.
class LayerPath {
public:
  LayerPath() = default;
  LayerPath(std::int64_t start, std::int64_t loopStart, std::int64_t loopEnd);
  std::int64_t position() const noexcept { return next; }
  void render(const ClipLayer&, AudioFiles&, float* left, float* right, int n);
  int beforeJump(int n) const noexcept;  // how many of the next n samples follow on from each other
  void advance(int n) noexcept;          // n is at most what beforeJump() allows

private:
  void renderStretch(const ClipLayer&, AudioFiles&, float* left, float* right, int n);
  std::int64_t next{0}, entered{0};  // `entered`: where the current run began
  std::int64_t loopStart{0}, loopEnd{0};
  bool looping{false}, wrapped{false};
};

}  // namespace resoniq::rec
