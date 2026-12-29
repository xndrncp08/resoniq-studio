#include "studio/recording/WavFile.h"

namespace resoniq::rec {

namespace {

constexpr int kHeaderBytes = 80;

// The room RF64 needs is kept from the start as a JUNK chunk, so growing past
// 4 GB only rewrites the header.
juce::MemoryBlock header(double sampleRate, int channels, std::int64_t dataBytes) {
  juce::MemoryOutputStream out;
  const auto riffBytes = dataBytes + kHeaderBytes - 8;
  const bool large = dataBytes >= 0xffffffffLL;
  const auto size32 = [large](std::int64_t v) {
    return large ? -1 : static_cast<int>(static_cast<std::uint32_t>(std::min<std::int64_t>(v, 0xfffffffeLL)));
  };
  out.write(large ? "RF64" : "RIFF", 4);
  out.writeInt(size32(riffBytes));
  out.write(large ? "WAVEds64" : "WAVEJUNK", 8);
  out.writeInt(28);
  out.writeInt64(large ? riffBytes : 0);
  out.writeInt64(large ? dataBytes : 0);
  out.writeInt64(large ? dataBytes / (4 * channels) : 0);
  out.writeInt(0);
  out.write("fmt ", 4);
  out.writeInt(16);
  out.writeShort(3);  // IEEE float
  out.writeShort(static_cast<short>(channels));
  out.writeInt(juce::roundToInt(sampleRate));
  out.writeInt(juce::roundToInt(sampleRate) * 4 * channels);
  out.writeShort(static_cast<short>(4 * channels));
  out.writeShort(32);
  out.write("data", 4);
  out.writeInt(size32(dataBytes));
  jassert(out.getDataSize() == kHeaderBytes);
  return out.getMemoryBlock();
}

}  // namespace

juce::Result WavWriter::open(const juce::File& target, double sampleRate, int numChannels) {
  file = target;
  rate = sampleRate;
  channels = numChannels;
  if (file.exists()) return result = juce::Result::fail(file.getFileName() + " already exists.");
  out = std::make_unique<juce::FileOutputStream>(file, 1 << 18);
  if (out->failedToOpen()) {
    result = juce::Result::fail("Could not create " + file.getFileName() + ": " + out->getStatus().getErrorMessage());
    out.reset();
    return result;
  }
  const auto start = header(rate, channels, 0);
  if (!out->write(start.getData(), start.getSize())) {
    fail();
    file.deleteFile();
  }
  return result;
}

bool WavWriter::write(const float* interleaved, std::int64_t frames) {
  if (out == nullptr) return false;
  if (!out->write(interleaved, static_cast<std::size_t>(frames * channels) * sizeof(float))) return fail();
  numFrames += frames;
  return true;
}

bool WavWriter::writeSilence(std::int64_t frames) {
  if (out == nullptr) return false;
  if (!out->writeRepeatedByte(0, static_cast<std::size_t>(frames * channels) * sizeof(float))) return fail();
  numFrames += frames;
  return true;
}

bool WavWriter::flush() {
  if (out == nullptr) return false;
  const auto end = out->getPosition();
  const auto start = header(rate, channels, end - kHeaderBytes);
  // Moving back writes out the samples first, so the header never promises
  // more than the file holds.
  if (!out->setPosition(0) || out->getStatus().failed() || !out->write(start.getData(), start.getSize()) ||
      !out->setPosition(end))
    return fail();
  out->flush();
  if (out->getStatus().failed() || file.getSize() < end) return fail();
  return true;
}

bool WavWriter::close() {
  const bool good = flush();
  out.reset();
  return good;
}

bool WavWriter::fail() {
  const auto why = out->getStatus().failed() ? out->getStatus().getErrorMessage() : juce::String("the disk is full");
  out.reset();
  result = juce::Result::fail("Could not write " + file.getFileName() + ": " + why);
  if (repairWav(file, rate, channels, numFrames).failed()) numFrames = 0;
  return false;
}

juce::Result repairWav(const juce::File& file, double sampleRate, int numChannels, std::int64_t& numFrames) {
  numFrames = 0;
  if (file.getSize() < kHeaderBytes) return juce::Result::fail(file.getFileName() + " holds no audio.");
  juce::FileOutputStream out(file, 0);
  if (out.failedToOpen()) return juce::Result::fail("Could not open " + file.getFileName() + ".");
  const auto frame = static_cast<std::int64_t>(4 * numChannels);
  const auto whole = (file.getSize() - kHeaderBytes) / frame;
  if (!out.setPosition(kHeaderBytes + whole * frame) || out.truncate().failed() || !out.setPosition(0))
    return juce::Result::fail("Could not repair " + file.getFileName() + ".");
  const auto start = header(sampleRate, numChannels, whole * frame);
  out.write(start.getData(), start.getSize());
  out.flush();
  if (out.getStatus().failed()) return juce::Result::fail("Could not repair " + file.getFileName() + ".");
  numFrames = whole;
  return juce::Result::ok();
}

}  // namespace resoniq::rec
