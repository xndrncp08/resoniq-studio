#include "studio/recording/SafeFile.h"

namespace resoniq::rec {

CheckedOutput::CheckedOutput(const juce::File& target, juce::Result& outcome) : file(target, 1 << 18), result(outcome) {
  result = file.getStatus();
}

CheckedOutput::~CheckedOutput() { flush(); }

void CheckedOutput::flush() {
  file.flush();
  check(file.getFile().getSize() >= end);
}

bool CheckedOutput::setPosition(juce::int64 position) {
  // Moving writes out what was buffered, so by now it should all be there.
  return check(file.setPosition(position) && file.getFile().getSize() >= end);
}

bool CheckedOutput::write(const void* data, std::size_t size) {
  if (result.failed()) return false;
  const bool written = file.write(data, size);
  end = std::max(end, file.getPosition());
  return check(written);
}

bool CheckedOutput::check(bool good) {
  if (result.wasOk()) result = file.getStatus();
  if (result.wasOk() && !good) result = juce::Result::fail("The disk is full.");
  return result.wasOk();
}

juce::Result writeAtomically(const juce::File& target, const juce::String& text) {
  const auto failed = [&](const juce::String& why) {
    return juce::Result::fail("Could not save " + target.getFileName() + ": " + why);
  };
  const juce::TemporaryFile temporary(target, juce::TemporaryFile::useHiddenFile);
  auto written = juce::Result::ok();
  CheckedOutput(temporary.getFile(), written).write(text.toRawUTF8(), text.getNumBytesAsUTF8());
  if (written.failed()) return failed(written.getErrorMessage());
  if (!temporary.overwriteTargetFileWithTemporary()) return failed("the folder cannot be written to.");
  return juce::Result::ok();
}

juce::Result readJson(const juce::File& file, juce::var& out) {
  juce::FileInputStream in(file);
  if (in.failedToOpen()) return juce::Result::fail("Could not open " + file.getFileName() + ".");
  const auto parsed = juce::JSON::parse(in.readEntireStreamAsString(), out);
  if (parsed.failed()) return juce::Result::fail(file.getFileName() + " is damaged: " + parsed.getErrorMessage());
  return juce::Result::ok();
}

juce::String toJson(const juce::var& v) {
  // 0 decimal places means as many as it takes to read back the same number.
  return juce::JSON::toString(v, juce::JSON::FormatOptions{}.withMaxDecimalPlaces(0));
}

bool isPlainName(const juce::String& name) {
  if (name.isEmpty() || name.length() > 250 || name.startsWithChar('.') || name.containsAnyOf("/\\:")) return false;
  for (auto c = name.getCharPointer(); !c.isEmpty();)
    if (c.getAndAdvance() < 32) return false;
  return true;
}

juce::String fileNameFrom(const juce::String& typed, const juce::String& fallback) {
  const auto legal = juce::File::createLegalFileName(typed).trim().trimCharactersAtStart(".").substring(0, 60).trim();
  return legal.isEmpty() ? fallback : legal;
}

}  // namespace resoniq::rec
