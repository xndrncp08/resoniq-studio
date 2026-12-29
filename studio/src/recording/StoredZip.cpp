#include "studio/recording/StoredZip.h"

#include <CommonCrypto/CommonDigest.h>

#include <array>

#include "studio/recording/SafeFile.h"

namespace resoniq::rec {

namespace {

constexpr int kChunk = 1 << 20;
constexpr juce::int64 kNarrow = 0xffffffff;
constexpr int kLocal = 0x04034b50, kCentral = 0x02014b50, kEnd = 0x06054b50, kEnd64 = 0x06064b50, kLocator64 = 0x07064b50;
constexpr int kEndSize = 22, kLocatorSize = 20, kEnd64Size = 56;
constexpr int kNotCompressed = 0, kUtf8Names = 0x0800;

juce::uint32 crc32(juce::uint32 crc, const void* data, std::size_t size) {
  static const auto table = [] {
    std::array<juce::uint32, 256> t{};
    for (juce::uint32 i = 0; i < 256; ++i) {
      t[i] = i;
      for (int bit = 0; bit < 8; ++bit) t[i] = (t[i] >> 1) ^ (t[i] & 1 ? 0xedb88320u : 0u);
    }
    return t;
  }();
  crc = ~crc;
  for (const auto* p = static_cast<const juce::uint8*>(data); size-- > 0; ++p) crc = (crc >> 8) ^ table[(crc ^ *p) & 0xff];
  return ~crc;
}

class Sha256 {
public:
  Sha256() { CC_SHA256_Init(&context); }
  void add(const void* data, int size) { CC_SHA256_Update(&context, data, static_cast<CC_LONG>(size)); }
  juce::String finish() {
    std::array<juce::uint8, CC_SHA256_DIGEST_LENGTH> digest{};
    CC_SHA256_Final(digest.data(), &context);
    return juce::String::toHexString(digest.data(), static_cast<int>(digest.size()), 0);
  }

private:
  CC_SHA256_CTX context;
};

int narrow(juce::int64 v) { return static_cast<int>(static_cast<juce::uint32>(v)); }
juce::int64 widen(int v) { return static_cast<juce::int64>(static_cast<juce::uint32>(v)); }
int count16(juce::InputStream& in) { return static_cast<int>(static_cast<juce::uint16>(in.readShort())); }

juce::Result writeFailed() { return juce::Result::fail("The file could not be written. The disk may be full."); }

}  // namespace

juce::Result ZipWriter::add(const juce::String& name, juce::InputStream& source, juce::int64 size, juce::String& sha256, const CopyProgress& progress) {
  const ZipEntry entry{name, size, out.getPosition(), 0};
  const bool big = size >= wide;
  const auto bytes = static_cast<short>(name.getNumBytesAsUTF8());
  out.writeInt(kLocal);
  out.writeShort(big ? 45 : 20);
  out.writeShort(kUtf8Names);
  out.writeShort(kNotCompressed);
  out.writeShort(0);     // midnight, 1 January 1980: a capsule says nothing about
  out.writeShort(0x21);  // when its files were made
  out.writeInt(0);       // the checksum, once it is known
  out.writeInt(narrow(big ? kNarrow : size));
  out.writeInt(narrow(big ? kNarrow : size));
  out.writeShort(bytes);
  out.writeShort(big ? 20 : 0);
  out.write(name.toRawUTF8(), static_cast<std::size_t>(bytes));
  if (big) {
    out.writeShort(1);
    out.writeShort(16);
    out.writeInt64(size);
    out.writeInt64(size);
  }
  juce::HeapBlock<char> buffer(kChunk);
  Sha256 sha;
  juce::uint32 crc = 0;
  for (auto left = size; left > 0;) {
    const int n = source.read(buffer, static_cast<int>(std::min<juce::int64>(kChunk, left)));
    if (n <= 0) return juce::Result::fail(name + " could not be read to its end.");
    sha.add(buffer, n);
    crc = crc32(crc, buffer, static_cast<std::size_t>(n));
    if (!out.write(buffer, static_cast<std::size_t>(n))) return writeFailed();
    left -= n;
    if (progress && !progress(n)) return juce::Result::fail("Cancelled.");
  }
  sha256 = sha.finish();
  const auto end = out.getPosition();
  if (!out.setPosition(entry.headerAt + 14) || !out.writeInt(static_cast<int>(crc)) || !out.setPosition(end)) return writeFailed();
  entries.push_back(entry);
  entries.back().crc = crc;
  return juce::Result::ok();
}

juce::Result ZipWriter::finish() {
  const auto start = out.getPosition();
  for (const auto& e : entries) {
    const bool big = e.size >= wide, far = e.headerAt >= wide;
    const auto bytes = static_cast<short>(e.name.getNumBytesAsUTF8());
    out.writeInt(kCentral);
    out.writeShort((3 << 8) | 45);  // made on Unix, so the permissions below count
    out.writeShort(big || far ? 45 : 20);
    out.writeShort(kUtf8Names);
    out.writeShort(kNotCompressed);
    out.writeShort(0);
    out.writeShort(0x21);
    out.writeInt(static_cast<int>(e.crc));
    out.writeInt(narrow(big ? kNarrow : e.size));
    out.writeInt(narrow(big ? kNarrow : e.size));
    out.writeShort(bytes);
    out.writeShort(static_cast<short>(big || far ? 4 + (big ? 16 : 0) + (far ? 8 : 0) : 0));
    out.writeShort(0);
    out.writeShort(0);
    out.writeShort(0);
    out.writeInt(narrow(juce::int64{0100644} << 16));
    out.writeInt(narrow(far ? kNarrow : e.headerAt));
    out.write(e.name.toRawUTF8(), static_cast<std::size_t>(bytes));
    if (big || far) {
      out.writeShort(1);
      out.writeShort(static_cast<short>((big ? 16 : 0) + (far ? 8 : 0)));
      if (big) {
        out.writeInt64(e.size);
        out.writeInt64(e.size);
      }
      if (far) out.writeInt64(e.headerAt);
    }
  }
  const auto size = out.getPosition() - start;
  const auto count = static_cast<juce::int64>(entries.size());
  if (start >= wide || size >= wide || count >= 0xffff) {
    const auto at = out.getPosition();
    out.writeInt(kEnd64);
    out.writeInt64(kEnd64Size - 12);
    out.writeShort((3 << 8) | 45);
    out.writeShort(45);
    out.writeInt(0);
    out.writeInt(0);
    out.writeInt64(count);
    out.writeInt64(count);
    out.writeInt64(size);
    out.writeInt64(start);
    out.writeInt(kLocator64);
    out.writeInt(0);
    out.writeInt64(at);
    out.writeInt(1);
  }
  out.writeInt(kEnd);
  out.writeShort(0);
  out.writeShort(0);
  out.writeShort(static_cast<short>(std::min<juce::int64>(count, 0xffff)));
  out.writeShort(static_cast<short>(std::min<juce::int64>(count, 0xffff)));
  out.writeInt(narrow(size >= wide ? kNarrow : size));
  out.writeInt(narrow(start >= wide ? kNarrow : start));
  return out.writeShort(0) ? juce::Result::ok() : writeFailed();
}

juce::Result ZipReader::open(const juce::File& file, int maxEntries, juce::int64 maxBytes) {
  list.clear();
  in = std::make_unique<juce::FileInputStream>(file);
  if (in->failedToOpen()) return juce::Result::fail("Could not open " + file.getFileName() + ".");
  const auto damaged = [&] { return juce::Result::fail(file.getFileName() + " is damaged, or is not a session capsule."); };
  const auto length = in->getTotalLength();
  if (length < kEndSize || !in->setPosition(length - kEndSize) || in->readInt() != kEnd) return damaged();
  in->skipNextBytes(6);
  juce::int64 count = count16(*in);
  auto size = widen(in->readInt()), start = widen(in->readInt());
  auto listEnd = length - kEndSize;
  if (count16(*in) != 0) return damaged();
  if (count == 0xffff || size == kNarrow || start == kNarrow) {
    if (listEnd < kLocatorSize + kEnd64Size || !in->setPosition(listEnd - kLocatorSize) || in->readInt() != kLocator64) return damaged();
    in->skipNextBytes(4);
    const auto at = in->readInt64();
    listEnd -= kLocatorSize + kEnd64Size;
    if (at != listEnd || !in->setPosition(at) || in->readInt() != kEnd64) return damaged();
    in->skipNextBytes(28);
    count = in->readInt64();
    size = in->readInt64();
    start = in->readInt64();
  }
  if (count < 1 || size < 0 || start < 0 || start > listEnd || size != listEnd - start) return damaged();
  if (count > maxEntries) return juce::Result::fail(file.getFileName() + " holds too many files.");
  if (!in->setPosition(start)) return damaged();
  juce::int64 next = 0;  // the entries fill the file from its start without gaps, so none can overlap
  for (juce::int64 i = 0; i < count; ++i) {
    ZipEntry e;
    if (in->readInt() != kCentral) return damaged();
    in->skipNextBytes(4);
    const int flags = count16(*in), method = count16(*in);
    in->skipNextBytes(4);
    e.crc = static_cast<juce::uint32>(in->readInt());
    auto packed = widen(in->readInt());
    e.size = widen(in->readInt());
    const int nameBytes = count16(*in);
    int extra = count16(*in);
    const int comment = count16(*in);
    in->skipNextBytes(8);
    e.headerAt = widen(in->readInt());
    if (flags != kUtf8Names || method != kNotCompressed || comment != 0 || nameBytes < 1 || nameBytes > 1024) return damaged();
    std::array<char, 1024> name{};
    if (in->read(name.data(), nameBytes) != nameBytes || !juce::CharPointer_UTF8::isValidString(name.data(), nameBytes)) return damaged();
    e.name = juce::String::fromUTF8(name.data(), nameBytes);
    if (static_cast<int>(e.name.getNumBytesAsUTF8()) != nameBytes) return damaged();  // it hides a zero
    if (extra > 0) {
      const int wanted = (e.size == kNarrow ? 8 : 0) + (packed == kNarrow ? 8 : 0) + (e.headerAt == kNarrow ? 8 : 0);
      if (count16(*in) != 1 || count16(*in) != wanted || extra != wanted + 4) return damaged();
      if (e.size == kNarrow) e.size = in->readInt64();
      if (packed == kNarrow) packed = in->readInt64();
      if (e.headerAt == kNarrow) e.headerAt = in->readInt64();
    }
    if (e.size < 0 || packed != e.size || e.headerAt != next || e.size > start - next) return damaged();
    const auto here = in->getPosition();
    if (!goToData(e) || e.size > start - in->getPosition()) return damaged();
    next = in->getPosition() + e.size;
    if (!in->setPosition(here)) return damaged();
    list.push_back(std::move(e));
  }
  if (in->getPosition() != listEnd || next != start) return damaged();
  if (start > maxBytes) return juce::Result::fail(file.getFileName() + " is larger than allowed.");
  return juce::Result::ok();
}

const ZipEntry* ZipReader::find(const juce::String& name) const noexcept {
  for (const auto& e : list)
    if (e.name == name) return &e;
  return nullptr;
}

bool ZipReader::goToData(const ZipEntry& e) {
  if (!in->setPosition(e.headerAt) || in->readInt() != kLocal) return false;
  in->skipNextBytes(22);
  const int nameBytes = count16(*in), extra = count16(*in);
  juce::MemoryBlock name;
  return in->readIntoMemoryBlock(name, nameBytes) == static_cast<std::size_t>(nameBytes) &&
         name.matches(e.name.toRawUTF8(), e.name.getNumBytesAsUTF8()) && in->setPosition(in->getPosition() + extra);
}

juce::Result ZipReader::extract(const ZipEntry& e, const juce::File& target, juce::String& sha256, const CopyProgress& progress) {
  if (target.exists()) return juce::Result::fail(e.name + " is in the file twice.");
  if (!goToData(e)) return juce::Result::fail(e.name + " could not be read.");
  auto written = juce::Result::ok();
  Sha256 sha;
  {
    CheckedOutput out(target, written);
    juce::HeapBlock<char> buffer(kChunk);
    for (auto left = e.size; left > 0 && written.wasOk();) {
      const int n = in->read(buffer, static_cast<int>(std::min<juce::int64>(kChunk, left)));
      if (n <= 0) return juce::Result::fail(e.name + " could not be read to its end.");
      sha.add(buffer, n);
      out.write(buffer, static_cast<std::size_t>(n));
      left -= n;
      if (progress && !progress(n)) return juce::Result::fail("Cancelled.");
    }
  }
  sha256 = sha.finish();
  return written.wasOk() ? written : juce::Result::fail(e.name + " could not be written: " + written.getErrorMessage());
}

juce::Result ZipReader::read(const ZipEntry& e, juce::int64 maxBytes, juce::String& text) {
  if (e.size > maxBytes || !goToData(e)) return juce::Result::fail(e.name + " could not be read.");
  juce::MemoryBlock bytes;
  if (in->readIntoMemoryBlock(bytes, static_cast<ssize_t>(e.size)) != static_cast<std::size_t>(e.size)) return juce::Result::fail(e.name + " could not be read.");
  text = bytes.toString();
  return juce::Result::ok();
}

}  // namespace resoniq::rec
