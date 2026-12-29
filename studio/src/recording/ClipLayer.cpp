#include "studio/recording/ClipLayer.h"

namespace resoniq::rec {

AudioFiles::AudioFiles(juce::File audioFolder, double sessionRate) : folder(std::move(audioFolder)), rate(sessionRate) {
  formats.registerBasicFormats();
}

void AudioFiles::read(const juce::String& name, std::int64_t start, int n, float* left, float* right) {
  auto found = std::find_if(open.begin(), open.end(), [&](const Open& o) { return o.name == name; });
  if (found == open.end()) {
    constexpr std::size_t kMostOpen = 48;  // macOS gives an app 256 files in all
    if (open.size() >= kMostOpen)
      open.erase(std::min_element(open.begin(), open.end(), [](const Open& a, const Open& b) { return a.lastUsed < b.lastUsed; }));
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(folder.getChildFile(name)));
    if (reader == nullptr) {
      failures.addIfNotAlreadyThere(name + " is missing or cannot be read.");
    } else if (std::abs(reader->sampleRate - rate) > 0.5) {
      failures.addIfNotAlreadyThere(name + " is at " + juce::String(reader->sampleRate) + " Hz, not at the session's rate.");
      reader.reset();
    }
    open.push_back({name, std::move(reader), 0});
    found = std::prev(open.end());
  }
  found->lastUsed = ++uses;
  float* const channels[2] = {left, right};
  if (found->reader == nullptr) {
    juce::FloatVectorOperations::clear(left, n);
    juce::FloatVectorOperations::clear(right, n);
    return;
  }
  const bool mono = found->reader->numChannels == 1;
  if (!found->reader->read(channels, mono ? 1 : 2, start, n)) failures.addIfNotAlreadyThere("Could not read all of " + name + ".");
  if (mono) juce::FloatVectorOperations::copy(right, left, n);
}

ClipLayer ClipLayer::of(const Track& track, bool dry, double sampleRate) {
  ClipLayer layer;
  layer.edge = juce::roundToInt(sampleRate * 0.005);
  for (const auto& clip : track.clips) {
    const auto* take = clip.take();
    if (take == nullptr) continue;
    const auto& source = dry ? take->di : take->wet;
    if (source.file.isEmpty()) continue;
    Part p;
    p.file = source.file;
    p.start = clip.position;
    p.end = clip.end();
    p.gain = juce::Decibels::decibelsToGain(static_cast<float>(clip.gainDb + (dry ? 0.0 : take->gainDb)));
    p.fadeIn = clip.fadeIn;
    p.fadeOut = clip.fadeOut;
    // A take that covers only part of its clip starts and stops softly there.
    const auto takeStart = clip.origin() + take->at, takeEnd = takeStart + take->length + (dry ? 0 : take->tail);
    p.fileOffset = source.start - takeStart;
    if (takeStart > p.start) {
      p.start = takeStart;
      p.fadeIn = {layer.edge, FadeCurve::linear};
    }
    if (takeEnd < p.end) {
      p.end = takeEnd;
      p.fadeOut = {layer.edge, FadeCurve::linear};
    }
    if (p.end > p.start) layer.parts.push_back(std::move(p));
  }
  return layer;
}

bool ClipLayer::isSameAs(const ClipLayer& o) const {
  const auto same = [](const Part& a, const Part& b) {
    return a.file == b.file && a.start == b.start && a.end == b.end && a.fileOffset == b.fileOffset &&
           juce::exactlyEqual(a.gain, b.gain) &&
           a.fadeIn.length == b.fadeIn.length && a.fadeIn.curve == b.fadeIn.curve &&
           a.fadeOut.length == b.fadeOut.length && a.fadeOut.curve == b.fadeOut.curve;
  };
  return edge == o.edge && std::equal(parts.begin(), parts.end(), o.parts.begin(), o.parts.end(), same);
}

namespace {

enum class Ramp { in, out };

// Adds [from, from + n) of the layer. Clips under way at `rampAt` get a ramp
// of `rampLength` that starts there; when ramping out, only those are heard.
void addLayer(const ClipLayer& layer, AudioFiles& files, std::int64_t from, int n, Ramp ramp, std::int64_t rampAt,
              std::int64_t rampLength, float* left, float* right) {
  constexpr int kChunk = 512;
  float l[kChunk], r[kChunk], gain[kChunk];
  for (const auto& p : layer.parts) {
    const bool underWay = p.start < rampAt;
    if (ramp == Ramp::out && !underWay) continue;
    const auto first = std::max(from, p.start);
    const auto last = std::min(from + n, p.end);
    for (auto at = first; at < last;) {
      const int count = static_cast<int>(std::min<std::int64_t>(kChunk, last - at));
      files.read(p.file, at + p.fileOffset, count, l, r);
      for (int i = 0; i < count; ++i) {
        const auto t = at + i;
        float g = p.gain * p.fadeIn.gainAt(t - p.start) * p.fadeOut.gainAt(p.end - t);
        if (underWay) {
          const auto done = std::clamp<std::int64_t>(t - rampAt, 0, rampLength);
          const float in = rampLength > 0 ? static_cast<float>(done) / static_cast<float>(rampLength) : 1.0f;
          g *= ramp == Ramp::in ? in : 1.0f - in;
        }
        gain[i] = g;
      }
      // Multiplied and added in separate steps: fused into one, a result could
      // depend on where the caller's blocks fall.
      juce::FloatVectorOperations::multiply(l, gain, count);
      juce::FloatVectorOperations::multiply(r, gain, count);
      juce::FloatVectorOperations::add(left + (at - from), l, count);
      juce::FloatVectorOperations::add(right + (at - from), r, count);
      at += count;
    }
  }
}

}  // namespace

LayerPath::LayerPath(std::int64_t start, std::int64_t from, std::int64_t to)
    : next(start), entered(start), loopStart(from), loopEnd(to), looping(to > from && start < to) {}

int LayerPath::beforeJump(int n) const noexcept {
  return looping ? static_cast<int>(std::min<std::int64_t>(n, loopEnd - next)) : n;
}

void LayerPath::advance(int n) noexcept {
  next += n;
  if (looping && next == loopEnd) {
    next = entered = loopStart;
    wrapped = true;
  }
}

void LayerPath::render(const ClipLayer& layer, AudioFiles& files, float* left, float* right, int n) {
  juce::FloatVectorOperations::clear(left, n);
  juce::FloatVectorOperations::clear(right, n);
  while (n > 0) {
    const int run = beforeJump(n);
    renderStretch(layer, files, left, right, run);
    advance(run);
    left += run;
    right += run;
    n -= run;
  }
}

void LayerPath::renderStretch(const ClipLayer& layer, AudioFiles& files, float* left, float* right, int n) {
  const auto ramp = wrapped ? std::min<std::int64_t>(layer.edge, loopEnd - loopStart) : layer.edge;
  addLayer(layer, files, next, n, Ramp::in, entered, ramp, left, right);
  const auto done = next - entered;
  if (wrapped && done < ramp)
    addLayer(layer, files, loopEnd + done, static_cast<int>(std::min<std::int64_t>(n, ramp - done)), Ramp::out, loopEnd, ramp, left, right);
}

}  // namespace resoniq::rec
