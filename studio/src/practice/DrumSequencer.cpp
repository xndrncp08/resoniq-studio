#include "studio/practice/DrumSequencer.h"

#include <cmath>

#include "DrumSynth.h"

namespace resoniq {
using namespace practice;

// Where the sequence is: a step of one part, in one pass through the song.
// Without a song, the chosen pattern is a song of one part.
struct DrumSequencer::Place {
  std::int64_t pass{0};
  int part{0}, step{0};     // step counts through every repeat of the part
  double partStart{0.0};    // quarters from the start of the pass
  double passLength{1.0};   // quarters
  bool song{false};
  int single{0};

  int patternIndex(const DrumProject& p) const noexcept { return song ? p.song[static_cast<size_t>(part)].pattern : single; }
  const DrumPattern& pattern(const DrumProject& p) const noexcept { return p.patterns[static_cast<size_t>(patternIndex(p))]; }
  int repeats(const DrumProject& p) const noexcept { return song ? p.song[static_cast<size_t>(part)].repeats : 1; }
  int stepCount(const DrumProject& p) const noexcept { return pattern(p).stepsPerBar * pattern(p).bars * repeats(p); }
  double length(const DrumProject& p) const noexcept { return pattern(p).quartersPerBar() * pattern(p).bars * repeats(p); }

  std::int64_t sample(const DrumProject& p, double quarter) const noexcept {
    const auto& pat = pattern(p);
    const double late = step % pat.stepsPerBar % 2 == 1 ? 0.5 * pat.swing : 0.0;
    const double quarters = static_cast<double>(pass) * passLength + partStart +
                            (step + late) * pat.quartersPerBar() / pat.stepsPerBar;
    return std::llround(quarters * quarter);
  }
  void advance(const DrumProject& p) noexcept {
    if (++step < stepCount(p)) return;
    partStart += length(p);
    step = 0;
    if (!song || ++part == static_cast<int>(p.song.size())) {
      part = 0;
      partStart = 0.0;
      ++pass;
    }
  }
};

DrumSequencer::DrumSequencer() : synth(std::make_unique<DrumSynth>()) {}
DrumSequencer::~DrumSequencer() = default;

void DrumSequencer::prepare(double sampleRate, int) {
  synth->prepare(sampleRate);
  shown.store(0);
}

void DrumSequencer::setProject(DrumProject p) {
  p.clamp();
  project.send(std::make_unique<const DrumProject>(std::move(p)));
}

// The first step at or after a position.
DrumSequencer::Place DrumSequencer::find(const DrumProject& p, std::int64_t position, double quarter) const noexcept {
  Place at;
  at.song = songMode.load() && !p.song.empty();
  at.single = pattern;
  at.passLength = 0.0;
  const int parts = at.song ? static_cast<int>(p.song.size()) : 1;
  for (at.part = 0; at.part < parts; ++at.part) at.passLength += at.length(p);
  const double quarters = static_cast<double>(position) / quarter;
  at.pass = static_cast<std::int64_t>(std::floor(quarters / at.passLength));
  const double within = quarters - static_cast<double>(at.pass) * at.passLength;
  for (at.part = 0; at.part < parts - 1 && within >= at.partStart + at.length(p); ++at.part) at.partStart += at.length(p);
  const auto& pat = at.pattern(p);
  at.step = std::clamp(static_cast<int>((within - at.partStart) * pat.stepsPerBar / pat.quartersPerBar()), 0, at.stepCount(p) - 1);
  while (at.sample(p, quarter) < position) at.advance(p);
  return at;
}

void DrumSequencer::process(const Segment& s, float* const* out, int numChannels) noexcept {
  const auto* p = project.receive();
  if (p == nullptr) return;
  const int count = static_cast<int>(p->patterns.size());
  const int wanted = std::clamp(wantedPattern.load(), 0, std::max(0, count - 1));
  const float master = level.load();
  for (size_t v = 0; v < pads.size(); ++v)
    if (const int velocity = pads[v].exchange(0); velocity > 0)
      synth->hit(static_cast<DrumVoice>(v), static_cast<float>(velocity) / 127.0f, p->kit[v], roll());
  int done = 0;
  if (s.playing && on.load() && count > 0) {
    if (s.jumped || pattern >= count) pattern = wanted;
    const double quarter = s.sampleRate * 60.0 / s.tempo.bpm;
    auto place = find(*p, s.position, quarter);
    for (;;) {
      const auto at = place.sample(*p, quarter) - s.position;
      if (at >= s.length) break;
      const int perBar = place.pattern(*p).stepsPerBar;
      if (!place.song && pattern != wanted && place.step % perBar == 0) {
        pattern = wanted;
        place = find(*p, s.position + at, quarter);
        continue;
      }
      synth->render(p->kit, master, out, numChannels, s.offset + done, s.offset + static_cast<int>(at));
      done = static_cast<int>(at);
      const int step = place.step % (perBar * place.pattern(*p).bars);
      play(place.pattern(*p), *p, step);
      shown.store((step + 1) | (place.patternIndex(*p) + 1) << 8 | (place.song ? place.part + 1 : 0) << 16);
      place.advance(*p);
    }
  } else {
    pattern = wanted;
    shown.store(0);
  }
  synth->render(p->kit, master, out, numChannels, s.offset + done, s.offset + s.length);
}

std::uint32_t DrumSequencer::roll() noexcept {
  dice ^= dice << 13;
  dice ^= dice >> 17;
  dice ^= dice << 5;
  return dice;
}

void DrumSequencer::play(const DrumPattern& pat, const DrumProject& p, int step) noexcept {
  for (int v = 0; v < kDrumVoices; ++v) {
    const auto& hit = pat.at(static_cast<DrumVoice>(v), step / pat.stepsPerBar, step % pat.stepsPerBar);
    if (hit.velocity == 0) continue;
    const auto seed = roll();
    if (hit.chance < 100 && seed % 100 >= hit.chance) continue;
    synth->hit(static_cast<DrumVoice>(v), hit.velocity / 127.0f, p.kit[static_cast<size_t>(v)], seed);
  }
}

}  // namespace resoniq
