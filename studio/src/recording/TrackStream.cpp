#include "TrackStream.h"

namespace resoniq::rec {

namespace {
int blocksFor(double sampleRate, int block) { return static_cast<int>(2.0 * sampleRate / block) + 2; }
}  // namespace

TrackStream::TrackStream(ClipLayer clips, int early, std::int64_t from, std::int64_t to, double sampleRate)
    : layer(std::move(clips)),
      lead(early),
      loopStart(from),
      loopEnd(to),
      audio(2, blocksFor(sampleRate, kBlock) * kBlock),
      labels(static_cast<std::size_t>(blocksFor(sampleRate, kBlock))),
      fifo(blocksFor(sampleRate, kBlock)) {}

bool TrackStream::isFor(const ClipLayer& clips, int early, std::int64_t from, std::int64_t to) const {
  return lead == early && loopStart == from && loopEnd == to && layer.isSameAs(clips);
}

int TrackStream::fill(AudioFiles& files, std::int64_t playhead, int mostBlocks) {
  if (const int asked = wanted.load(); asked != serial) {
    const auto start = asked == 0 ? playhead : wantedPosition.load();
    if (wanted.load() != asked) return 0;  // asked again just now; next time round
    serial = asked;
    blocksMade = 0;
    clock = content = LayerPath(start, loopStart, loopEnd);
    for (int left = lead; left > 0;) {
      const int step = content.beforeJump(left);
      content.advance(step);
      left -= step;
    }
    if (lead > 0) content = LayerPath(content.position(), loopStart, loopEnd);
  }
  int made = 0;
  for (; made < mostBlocks; ++made) {
    int index, size, unused1, unused2;
    fifo.prepareToWrite(1, index, size, unused1, unused2);
    if (size == 0) break;
    const int n = clock.beforeJump(kBlock);
    const int at = index * kBlock;
    content.render(layer, files, audio.getWritePointer(0, at), audio.getWritePointer(1, at), n);
    labels[static_cast<std::size_t>(index)] = {serial, clock.position(), n, blocksMade == 0};
    clock.advance(n);
    fifo.finishedWrite(1);
    if (++blocksMade == static_cast<int>(labels.size()) / 8) primed.store(serial);
  }
  return made;
}

void TrackStream::drop() noexcept {
  fifo.finishedRead(1);
  used = 0;
}

int TrackStream::head() noexcept {
  for (;;) {
    int index, size, unused1, unused2;
    fifo.prepareToRead(1, index, size, unused1, unused2);
    if (size == 0) return -1;
    const auto& label = labels[static_cast<std::size_t>(index)];
    onFirst = label.first;
    if (label.serial == wanted.load(std::memory_order_relaxed) && used < label.length) return index;
    drop();
  }
}

TrackStream::Found TrackStream::find(std::int64_t position) noexcept {
  for (int index; (index = head()) >= 0; drop()) {
    const auto& label = labels[static_cast<std::size_t>(index)];
    if (position < label.position + used) return Found::elsewhere;
    if (position < label.position + label.length) {
      used = static_cast<int>(position - label.position);
      return Found::yes;
    }
  }
  return Found::notYet;
}

int TrackStream::read(std::int64_t position, float* left, float* right, int n) noexcept {
  int done = 0;
  while (done < n) {
    const int index = head();
    if (index < 0) break;
    const auto& label = labels[static_cast<std::size_t>(index)];
    if (position >= 0 && label.position + used != position + done) break;
    const int count = std::min(n - done, label.length - used);
    juce::FloatVectorOperations::copy(left + done, audio.getReadPointer(0, index * kBlock + used), count);
    juce::FloatVectorOperations::copy(right + done, audio.getReadPointer(1, index * kBlock + used), count);
    used += count;
    done += count;
    if (used == label.length) drop();
  }
  return done;
}

void TrackStream::request(std::int64_t position) noexcept {
  wantedPosition.store(position);
  wanted.fetch_add(1);
}

std::int64_t TrackStream::after(std::int64_t position, int n) const noexcept {
  const auto end = position + n;
  return position < loopEnd && end == loopEnd ? loopStart : end;
}

}  // namespace resoniq::rec
