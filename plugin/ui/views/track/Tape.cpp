#include "Tape.h"

#include <cmath>

#include "core/Paint.h"

namespace t3k::ui::track::tape {

namespace {
// A guitar's dynamics are wide: this keeps a quiet note to be seen.
constexpr float kCurve = 0.6f;
}  // namespace

juce::Path outline(juce::Rectangle<float> b, const resoniq::Clip* fades, double perPoint) {
  const float lean = std::min(kSlant, b.getWidth()) * 0.5f;
  const auto points = [&](const resoniq::Fade& f) { return std::min(b.getWidth(), static_cast<float>(static_cast<double>(f.length) / perPoint)); };
  const float in = fades != nullptr ? points(fades->fadeIn) : 0.0f, out = fades != nullptr ? points(fades->fadeOut) : 0.0f;
  constexpr int kSteps = 16;
  juce::Path p;
  const auto at = [&](float x, float level) {
    p.lineTo(x + (level * 2.0f - 1.0f) * lean, b.getBottom() - level * b.getHeight());
  };
  p.startNewSubPath(b.getX() - lean, b.getBottom());
  if (in > 3.0f)
    for (int i = 1; i < kSteps; ++i)
      at(b.getX() + in * static_cast<float>(i) / kSteps, fades->fadeIn.gainAt(fades->fadeIn.length * i / kSteps));
  at(b.getX() + (in > 3.0f ? in : 0.0f), 1.0f);
  at(b.getRight() - (out > 3.0f ? out : 0.0f), 1.0f);
  if (out > 3.0f)
    for (int i = kSteps; --i > 0;)
      at(b.getRight() - out * static_cast<float>(i) / kSteps, fades->fadeOut.gainAt(fades->fadeOut.length * i / kSteps));
  at(b.getRight(), 0.0f);
  p.closeSubPath();
  return p;
}

void drawBody(juce::Graphics& g, juce::Rectangle<float> box, const Look& look, const resoniq::Clip* fades, double perPoint) {
  const auto shape = outline(box, fades, perPoint);
  auto top = juce::Colour(0xff332a22), foot = juce::Colour(0xff211b16);
  if (look.recording) {
    top = top.interpolatedWith(theme::kAlert, 0.09f);
    foot = foot.interpolatedWith(theme::kAlert, 0.05f);
  }
  const float lift = look.selected ? 0.22f : look.over ? 0.10f : 0.0f;
  g.setGradientFill(juce::ColourGradient::vertical(top.brighter(lift), box.getY(), foot.brighter(lift), box.getBottom()));
  g.fillPath(shape);
  // Light along the upper edge and the cut ends.
  {
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(shape);
    const float lean = std::min(kSlant, box.getWidth()) * 0.5f;
    g.setColour(theme::kWhite.withAlpha(0.16f));
    g.fillRect(box.expanded(lean, 0.0f).withHeight(1.0f));
    g.setColour(theme::kWhite.withAlpha(0.30f));
    g.drawLine({box.getX() + lean + 0.5f, box.getY(), box.getX() - lean + 0.5f, box.getBottom()}, 1.0f);
    g.setColour(theme::kBlack.withAlpha(0.7f));
    g.drawLine({box.getRight() + lean - 0.5f, box.getY(), box.getRight() - lean - 0.5f, box.getBottom()}, 1.0f);
  }
  if (look.selected || look.recording) {
    g.setColour(look.recording ? theme::kAlert.withAlpha(0.7f) : theme::kWhite.withAlpha(0.85f));
    g.strokePath(outline(box.reduced(0.75f), fades, perPoint), juce::PathStrokeType(1.5f));
  }
}

void drawWave(juce::Graphics& g, const Timeline& t, const Strip& s, float x0, float middle, float reach, bool up, juce::Colour colour) {
  const auto clip = g.getClipBounds().toFloat();
  const double from = std::max<double>(clip.getX() - 2.0f, x0 + t.x(static_cast<double>(s.start)));
  const double to = std::min<double>(clip.getRight() + 2.0f, x0 + t.x(static_cast<double>(s.end)));
  if (to <= from) return;
  g.setColour(colour.withMultipliedAlpha(0.35f));
  g.fillRect(juce::Rectangle<float>(static_cast<float>(from), middle - 0.5f, static_cast<float>(to - from), 1.0f));
  if (s.shape == nullptr || s.shape->length() == 0) return;
  // On whole points of the timeline, so that no column changes as it is redrawn.
  const int first = static_cast<int>(std::floor(from - x0)), last = static_cast<int>(std::ceil(to - x0));
  juce::Path p;
  p.preallocateSpace((last - first + 4) * 3);
  p.startNewSubPath(static_cast<float>(std::max<double>(from, x0 + first)), middle);
  for (int i = first; i <= last; ++i) {
    const auto a = std::max(s.start, t.at(i)), b = std::min(s.end, t.at(i + 1));
    float level = b > a ? s.shape->peak(a - s.origin, b - s.origin) * static_cast<float>(s.gain) : 0.0f;
    if (s.fades != nullptr) level *= gainAt(*s.fades, a);
    const float h = std::pow(juce::jlimit(0.0f, 1.0f, level), kCurve) * reach;
    const float x = juce::jlimit(static_cast<float>(from), static_cast<float>(to), x0 + static_cast<float>(i) + 0.5f);
    p.lineTo(x, up ? middle - h : middle + h);
  }
  p.lineTo(static_cast<float>(std::min<double>(to, x0 + last + 1)), middle);
  p.closeSubPath();
  g.setGradientFill(juce::ColourGradient::vertical(colour.withMultipliedAlpha(0.95f), middle, colour.withMultipliedAlpha(0.62f),
                                                   up ? middle - reach : middle + reach));
  g.fillPath(p);
}

void drawTake(juce::Graphics& g, const Timeline& t, const resoniq::Clip& clip, const resoniq::Take& take, const Waveforms::Shape* dry,
              const Waveforms::Shape* wet, float x0, juce::Rectangle<float> area, float strength) {
  const float middle = std::round(area.getCentreY()), reach = area.getHeight() / 2.0f - 1.0f;
  const auto begins = clip.origin() + take.at;
  Strip s;
  s.start = std::max(clip.position, begins);
  s.end = std::min(clip.end(), begins + take.length);
  s.gain = juce::Decibels::decibelsToGain(clip.gainDb);
  s.fades = &clip;
  if (take.di.file.isNotEmpty()) {
    s.shape = dry;
    s.origin = begins - take.di.start;
    drawWave(g, t, s, x0, middle, reach, true, kDry.withAlpha(strength));
  }
  s.shape = wet;
  s.origin = begins - take.wet.start;
  s.gain *= juce::Decibels::decibelsToGain(take.gainDb);
  s.end = std::min(clip.end(), begins + take.length + take.tail);
  drawWave(g, t, s, x0, middle, reach, false, kWet.withAlpha(strength));
  // A file with no dry recording has nothing to stand above the line.
  if (take.di.file.isEmpty()) drawWave(g, t, s, x0, middle, reach, true, kWet.withAlpha(strength));
}

float gainAt(const resoniq::Clip& c, std::int64_t position) {
  float gain = 1.0f;
  if (const auto in = position - c.position; in < c.fadeIn.length) gain *= c.fadeIn.gainAt(std::max<std::int64_t>(0, in));
  if (const auto out = c.end() - position; out < c.fadeOut.length) gain *= c.fadeOut.gainAt(std::max<std::int64_t>(0, out));
  return gain;
}

juce::String gainText(double db) {
  if (std::abs(db) < 0.05) return "0.0";
  return juce::String::fromUTF8(db > 0.0 ? "+" : "\xe2\x88\x92") + juce::String(std::abs(db), 1);
}

}  // namespace t3k::ui::track::tape
