// Reading and writing the small files that must never be left half done.
#pragma once

#include <juce_core/juce_core.h>

namespace resoniq::rec {

// Writes a new file. JUCE's own stream says nothing when the last piece only
// half fits on the disk; this one compares the file with what went into it.
class CheckedOutput final : public juce::OutputStream {
public:
  // `outcome` is final once this object is gone and all is on the disk itself.
  CheckedOutput(const juce::File&, juce::Result& outcome);
  ~CheckedOutput() override;
  void flush() override;
  bool setPosition(juce::int64) override;
  juce::int64 getPosition() override { return file.getPosition(); }
  bool write(const void*, std::size_t) override;

private:
  bool check(bool good);

  juce::FileOutputStream file;
  juce::Result& result;
  juce::int64 end{0};
};

// The old contents stay in place until the new ones are safely on the disk.
juce::Result writeAtomically(const juce::File&, const juce::String& text);

// Fails, with a reason, on a missing or damaged file.
juce::Result readJson(const juce::File&, juce::var& out);
juce::String toJson(const juce::var&);

// True for a name that can only mean a file directly inside a folder.
bool isPlainName(const juce::String&);

// Makes a name typed by a person safe to use as part of a file name.
juce::String fileNameFrom(const juce::String& typed, const juce::String& fallback);

}  // namespace resoniq::rec
