// What the recording tests share: a folder that cleans up after itself, and
// short ways to make sessions and audio.
#pragma once

#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <sys/resource.h>

#include <csignal>

#include "studio/recording/Session.h"
#include "studio/recording/WavFile.h"

struct TempFolder {
  juce::File path = juce::File::createTempFile("studio-test");
  TempFolder() { path.createDirectory(); }
  ~TempFolder() {
    path.setReadOnly(false, true);
    path.deleteRecursively();
  }
  juce::File operator/(const juce::String& name) const { return path.getChildFile(name); }
};

// While this exists the system lets no file grow past `bytes`, as a full disk would.
struct FullDisk {
  rlimit before{};
  void (*old)(int);
  explicit FullDisk(rlim_t bytes) : old(std::signal(SIGXFSZ, SIG_IGN)) {
    getrlimit(RLIMIT_FSIZE, &before);
    const rlimit small{bytes, before.rlim_max};
    setrlimit(RLIMIT_FSIZE, &small);
  }
  ~FullDisk() {
    setrlimit(RLIMIT_FSIZE, &before);
    std::signal(SIGXFSZ, old);
  }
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

// Writes a float WAV into the session's Audio folder, sample(channel, i).
template <class Sample>
void writeAudio(const juce::File& file, double sampleRate, int channels, int frames, Sample&& sample) {
  std::vector<float> interleaved(static_cast<std::size_t>(channels * frames));
  for (int i = 0; i < frames; ++i)
    for (int c = 0; c < channels; ++c) interleaved[static_cast<std::size_t>(i * channels + c)] = sample(c, i);
  resoniq::rec::WavWriter wav;
  ASSERT_TRUE(wav.open(file, sampleRate, channels).wasOk());
  ASSERT_TRUE(wav.write(interleaved.data(), frames));
}

// A clip that plays `file` from its first sample.
inline juce::String placeFile(resoniq::SessionData& d, const juce::String& track, const juce::String& file,
                              std::int64_t position, std::int64_t length) {
  resoniq::Clip c;
  c.id = resoniq::newId();
  c.position = position;
  c.length = length;
  auto& t = c.takes.emplace_back();
  t.id = c.takeId = resoniq::newId();
  t.wet.file = file;
  t.length = length;
  resoniq::findTrack(d, track)->clips.push_back(c);
  return c.id;
}
