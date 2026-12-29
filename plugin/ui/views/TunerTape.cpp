#include "TunerTape.h"

#include "core/Fonts.h"
#include "core/Theme.h"

namespace t3k::ui::tuner {

juce::Colour colourOf(const TunerFeed::State& reading) {
  return !reading.hasSignal ? theme::kGray.withAlpha(0.5f) : inTune(reading) ? theme::kInTune : theme::kAmber;
}

void drawTape(juce::Graphics& g, juce::Rectangle<float> area, const TunerFeed::State& reading) {
  const float cents = reading.hasSignal ? juce::jlimit(-50.0f, 50.0f, reading.cents) : 0.0f;
  const float numerals = juce::jlimit(9.0f, 13.0f, area.getHeight() * 0.18f);
  const auto rail = area.withTrimmedBottom(numerals * 1.7f);
  const float centre = area.getCentreX(), half = area.getWidth() / 2;
  const auto colour = colourOf(reading);
  const auto fade = [&](float x) { return juce::jmax(0.0f, 1.0f - std::pow(std::abs(x - centre) / half, 1.6f)); };
  const auto xOf = [&](float mark) { return area.getX() + tapeX(area.getWidth(), mark, cents); };

  // The error, lit from the note's mark to the index.
  if (reading.hasSignal) {
    const float note = xOf(0.0f);
    const auto band = juce::Rectangle<float>::leftTopRightBottom(juce::jmin(note, centre), rail.getY() + rail.getHeight() * 0.30f,
                                                                 juce::jmax(note, centre), rail.getBottom());
    g.setColour(colour.withAlpha(0.16f));
    g.fillRect(band);
  }
  const int first = juce::roundToInt(std::ceil((cents - 45.0f) / 5.0f)), last = juce::roundToInt(std::floor((cents + 45.0f) / 5.0f));
  for (int i = first; i <= last; ++i) {
    const float x = xOf(static_cast<float>(i) * 5.0f), alpha = fade(x);
    const bool note = i == 0, ten = i % 2 == 0;
    const float tall = rail.getHeight() * (note ? 1.0f : ten ? 0.55f : 0.32f);
    g.setColour((note ? colour : theme::kWhite).withMultipliedAlpha(alpha * (note ? 1.0f : ten ? 0.55f : 0.28f)));
    g.fillRect(juce::Rectangle<float>(note ? 3.0f : 1.5f, tall).withCentre({x, 0}).withY(rail.getBottom() - tall));
    if (!ten || note || i % 4 != 0) continue;
    g.setFont(Fonts::mono(numerals));
    g.setColour(theme::kGray.withMultipliedAlpha(alpha));
    g.drawText((i > 0 ? "+" : "") + juce::String(i * 5), juce::Rectangle<float>(48.0f, numerals * 1.4f).withCentre({x, area.getBottom() - numerals * 0.7f}),
               juce::Justification::centred, false);
  }
  // The index: a fixed line with a pointed cap.
  const auto index = reading.hasSignal ? (inTune(reading) ? theme::kInTune : theme::kWhite) : theme::kGray.withAlpha(0.7f);
  if (inTune(reading)) {
    // Wider than tall, and gone before the edge of what a new reading repaints.
    const juce::ColourGradient glow(theme::kInTune.withAlpha(0.32f), centre, rail.getCentreY(), theme::kInTune.withAlpha(0.0f), centre,
                                    rail.getY(), true);
    g.setFillType(juce::FillType(glow).transformed(juce::AffineTransform::scale(3.2f, 1.0f, centre, rail.getCentreY())));
    g.fillRect(area);
  }
  g.setColour(index);
  g.fillRect(juce::Rectangle<float>(2.0f, rail.getHeight() + 5.0f).withCentre({centre, 0}).withY(rail.getY()));
  juce::Path cap;
  const float s = juce::jmax(5.0f, rail.getHeight() * 0.11f);
  cap.addTriangle(centre - s, rail.getY(), centre + s, rail.getY(), centre, rail.getY() + s * 1.5f);
  g.fillPath(cap);
}

}  // namespace t3k::ui::tuner
