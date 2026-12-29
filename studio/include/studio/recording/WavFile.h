// 32-bit float WAV that can be cut off at any moment and still be read.
//
// JUCE's own writer goes on counting samples after the disk has refused some,
// and its header is only final once it is closed. Here one routine makes the
// header from the number of bytes that are really there, both while writing
// and when repairing what a crash left behind. Past 4 GB it becomes RF64.
#pragma once

#include <juce_core/juce_core.h>

#include <memory>

namespace resoniq::rec {

class WavWriter {
public:
  ~WavWriter() { close(); }
  juce::Result open(const juce::File&, double sampleRate, int numChannels);
  // False once the disk has refused anything; the file then ends at the last
  // whole frame that reached it.
  bool write(const float* interleaved, std::int64_t numFrames);
  bool writeSilence(std::int64_t numFrames);
  bool flush();  // after this a crash or power cut loses nothing written so far
  bool close();
  std::int64_t frames() const noexcept { return numFrames; }
  const juce::Result& status() const noexcept { return result; }
  const juce::File& path() const noexcept { return file; }

private:
  bool fail();
  juce::File file;
  double rate{0.0};
  int channels{0};
  std::int64_t numFrames{0};
  std::unique_ptr<juce::FileOutputStream> out;
  juce::Result result{juce::Result::ok()};
};

// Makes the header of a file written by WavWriter match its real length, and
// drops a last frame that is only half there. Gives the length in frames.
juce::Result repairWav(const juce::File&, double sampleRate, int numChannels, std::int64_t& numFrames);

}  // namespace resoniq::rec
