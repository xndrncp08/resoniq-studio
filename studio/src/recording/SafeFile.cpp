#include "studio/recording/SafeFile.h"

namespace resoniq::rec {

juce::Result writeAtomically(const juce::File& target, const juce::String& text) {
  const auto failed = [&](const juce::String& why) {
    return juce::Result::fail("Could not save " + target.getFileName() + ": " + why);
  };
  const juce::TemporaryFile temporary(target, juce::TemporaryFile::useHiddenFile);
  const auto bytes = text.getNumBytesAsUTF8();
  {
    juce::FileOutputStream out(temporary.getFile());
    if (out.failedToOpen()) return failed(out.getStatus().getErrorMessage());
    out.write(text.toRawUTF8(), bytes);
    out.flush();  // to the disk itself, so a power cut cannot leave an empty file behind
    if (out.getStatus().failed()) return failed(out.getStatus().getErrorMessage());
  }
  if (temporary.getFile().getSize() != static_cast<juce::int64>(bytes)) return failed("the disk is full");
  if (!temporary.overwriteTargetFileWithTemporary()) return failed("the folder cannot be written to");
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
