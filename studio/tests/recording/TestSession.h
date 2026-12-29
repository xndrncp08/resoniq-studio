// What the recording tests share: a folder that cleans up after itself, and
// short ways to make sessions and audio.
#pragma once

#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include "studio/recording/Session.h"

struct TempFolder {
  juce::File path = juce::File::createTempFile("studio-test");
  TempFolder() { path.createDirectory(); }
  ~TempFolder() {
    path.setReadOnly(false, true);
    path.deleteRecursively();
  }
  juce::File operator/(const juce::String& name) const { return path.getChildFile(name); }
};

inline std::unique_ptr<resoniq::Session> makeSession(const juce::File& folder, double sampleRate = 48000.0) {
  std::unique_ptr<resoniq::Session> session;
  const auto made = resoniq::Session::create(folder, sampleRate, session);
  EXPECT_TRUE(made.wasOk()) << made.getErrorMessage();
  return session;
}

inline bool same(float a, float b) { return juce::exactlyEqual(a, b); }

// A repeatable signal that is loud everywhere and never repeats itself.
inline float noiseAt(std::int64_t i, int seed = 0) {
  auto x = static_cast<std::uint64_t>(i) * 0x9e3779b97f4a7c15u + static_cast<std::uint64_t>(seed) * 0xbf58476d1ce4e5b9u;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9u;
  x ^= x >> 27;
  return static_cast<float>(static_cast<double>(x >> 40) / 16777216.0 - 0.5);
}

inline juce::AudioBuffer<float> readAudio(const juce::File& file) {
  juce::AudioFormatManager formats;
  formats.registerBasicFormats();
  const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
  if (reader == nullptr) return {};
  juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
  reader->read(audio.getArrayOfWritePointers(), audio.getNumChannels(), 0, audio.getNumSamples());
  return audio;
}

inline juce::String jsonOf(const resoniq::SessionData& d) { return juce::JSON::toString(resoniq::toVar(d)); }
