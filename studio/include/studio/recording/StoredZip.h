// Zip files without compression, of any size: JUCE's own stop at 4 GB and hold
// whole entries in memory. Any unzip program opens what this writes.
//
// The reader is for files from strangers. It takes only what the writer makes,
// so there is nothing to expand, and trusts no number in the file.
#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

namespace resoniq::rec {

struct ZipEntry {
  juce::String name;
  juce::int64 size{0};
  juce::int64 headerAt{0};
  juce::uint32 crc{0};
};

// Told the bytes just copied. Return false to stop.
using CopyProgress = std::function<bool(juce::int64)>;

class ZipWriter {
public:
  // Sizes and places from `zip64From` on use the wide fields; lower in tests.
  explicit ZipWriter(juce::OutputStream& target, juce::int64 zip64From = 0xffffffff) : out(target), wide(zip64From) {}
  // Copies exactly `size` bytes. Gives their SHA-256 as hex.
  juce::Result add(const juce::String& name, juce::InputStream&, juce::int64 size, juce::String& sha256, const CopyProgress& = {});
  juce::Result finish();

private:
  juce::OutputStream& out;
  juce::int64 wide;
  std::vector<ZipEntry> entries;
};

class ZipReader {
public:
  juce::Result open(const juce::File&, int maxEntries, juce::int64 maxBytes);
  const std::vector<ZipEntry>& entries() const noexcept { return list; }
  const ZipEntry* find(const juce::String& name) const noexcept;
  // Writes one entry to a file that must not exist yet.
  juce::Result extract(const ZipEntry&, const juce::File& target, juce::String& sha256, const CopyProgress& = {});
  juce::Result read(const ZipEntry&, juce::int64 maxBytes, juce::String& text);

private:
  bool goToData(const ZipEntry&);

  std::unique_ptr<juce::FileInputStream> in;
  std::vector<ZipEntry> list;
};

}  // namespace resoniq::rec
