#include "studio/practice/Metronome.h"

#include <cmath>

#include "studio/practice/Common.h"

namespace resoniq {
using namespace practice;

namespace {
constexpr double kTwoPi = 6.283185307179586;

// A struck woodblock: a short tone that drops slightly, a quieter overtone and
// a knock. The first sample already sounds, so the click sits on the beat.
std::vector<float> makeClick(double sampleRate, double hz, double seconds, double gain) {
  std::vector<float> sound(static_cast<size_t>(sampleRate * seconds));
  double phase = 0.0;
  for (size_t i = 0; i < sound.size(); ++i) {
    const double t = static_cast<double>(i + 1) / sampleRate;
    phase += kTwoPi * hz * (1.0 + 0.25 * std::exp(-t / 0.0015)) / sampleRate;
    const double tone = std::sin(phase) + 0.35 * std::sin(2.71 * phase) * std::exp(-t / 0.004);
    const double body = std::exp(-t / (seconds * 0.18));
    const double end = 1.0 - static_cast<double>(i) / static_cast<double>(sound.size());
    sound[i] = static_cast<float>(gain * tone * body * end * (1.0 - std::exp(-t / 0.0002)));
  }
  return sound;
}
}  // namespace

void Metronome::prepare(double newSampleRate, int) {
  sampleRate = newSampleRate;
  accentSound = makeClick(sampleRate, 2100.0, 0.06, 0.9);
  beatSound = makeClick(sampleRate, 1500.0, 0.05, 0.7);
  tickSound = makeClick(sampleRate, 1150.0, 0.035, 0.35);
  voices.fill({});
  countLeft = 0;
  freeTick = 0.0;
  beatsToGo.store(0);
  shownBeat.store(-1);
}

void Metronome::setLevel(float gain) noexcept { level.store(bounded(gain, 0.0f, 2.0f)); }
void Metronome::setCountInBars(int bars) noexcept { countInBars.store(std::clamp(bars, 0, 4)); }

void Metronome::setAccent(int beat, Accent a) noexcept {
  if (beat < 0 || beat > 31) return;
  auto old = accents.load();
  while (!accents.compare_exchange_weak(
      old, (old & ~(3ull << (2 * beat))) | static_cast<std::uint64_t>(a) << (2 * beat))) {}
}

Metronome::Accent Metronome::accent(int beat) const noexcept {
  return beat < 0 || beat > 31 ? Accent::off : static_cast<Accent>(accents.load() >> (2 * beat) & 3);
}

int Metronome::beginCountIn(Transport& transport, int numSamples) noexcept {
  const int asked = request.exchange(kNothing);
  if (asked == kCancel) countLeft = 0;
  if (asked == kPlay || asked == kRecord) {
    countRecords = asked == kRecord;
    const auto tempo = transport.tempo();
    const int beats = countInBars.load() * tempo.beatsPerBar;
    // One sample more than the bars: rounding could otherwise begin just past the first click.
    countLeft = transport.isPlaying() || beats == 0
                    ? 0
                    : static_cast<std::int64_t>(std::ceil(beats * tempo.samplesPerBeat(sampleRate))) + 1;
    if (countLeft == 0) countRecords ? transport.setRecording(true) : transport.play();
  } else if (transport.isPlaying()) {
    countLeft = 0;
  }
  if (countLeft == 0) beatsToGo.store(0);
  return static_cast<int>(std::min<std::int64_t>(countLeft, numSamples));
}

void Metronome::endCountIn(Transport& transport, int counted) noexcept {
  countLeft -= counted;
  if (countLeft > 0) return;
  beatsToGo.store(0);
  countRecords ? transport.setRecording(true) : transport.play();
}

void Metronome::process(const Segment& s, float* const* out, int numChannels) noexcept {
  const bool counting = countLeft > 0 && !s.playing;
  const bool free = !counting && !s.playing && on.load() && freeRun.load();
  const int ticksPerBeat = perBeat.load();
  const double beat = s.tempo.samplesPerBeat(s.sampleRate);
  const double tick = beat / ticksPerBeat;

  std::int64_t position = s.position;
  if (counting) {
    position -= countLeft;
    beatsToGo.store(std::max(1, static_cast<int>(std::ceil(static_cast<double>(countLeft - 2) / beat))));
  } else if (free) {
    if (freeTick == 0.0) {
      freePosition = 0;
    } else if (freeTick < beat || freeTick > beat) {
      // New tempo: keep the same share of the beat still to go.
      const auto next = gridLineFrom(freePosition, freeTick);
      const auto togo = static_cast<double>(gridSample(next, freeTick) - freePosition) * beat / freeTick;
      freePosition = gridSample(next, beat) - std::llround(togo);
    }
    freeTick = beat;
    position = freePosition;
    freePosition += s.length;
  }
  if (!free) freeTick = 0.0;

  int done = 0;
  if (counting || free || (s.playing && on.load())) {
    for (auto n = gridLineFrom(position, tick);; ++n) {
      const auto at = gridSample(n, tick) - position;
      if (at >= s.length) break;
      render(out, numChannels, s.offset + done, s.offset + static_cast<int>(at));
      done = static_cast<int>(at);
      click(n, ticksPerBeat, s.tempo.beatsPerBar);
    }
  } else {
    shownBeat.store(-1);
  }
  render(out, numChannels, s.offset + done, s.offset + s.length);
}

void Metronome::click(std::int64_t tick, int ticksPerBeat, int beatsPerBar) noexcept {
  const auto* sound = &tickSound;
  if (floorMod(tick, ticksPerBeat) == 0) {
    const int beat = static_cast<int>(floorMod(floorDiv(tick, ticksPerBeat), beatsPerBar));
    shownBeat.store(beat);
    const auto a = accent(beat);
    if (a == Accent::off) return;
    sound = a == Accent::accent ? &accentSound : &beatSound;
  }
  // The fastest clicks overlap three deep, so there is always a free voice
  // unless something seeks every few samples; then a click is dropped.
  for (auto& v : voices)
    if (v.sound == nullptr) {
      v = {sound, 0, level.load()};
      return;
    }
}

void Metronome::render(float* const* out, int numChannels, int from, int to) noexcept {
  for (auto& v : voices) {
    for (int i = from; i < to && v.sound != nullptr; ++i) {
      const float y = (*v.sound)[v.next] * v.gain;
      addFrame(out, numChannels, i, y, y);
      if (++v.next == v.sound->size()) v.sound = nullptr;
    }
  }
}

}  // namespace resoniq
