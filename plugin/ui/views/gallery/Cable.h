// The patch cable between pieces of equipment, with the signal in it: its
// core is lit by the level measured at the output it runs from.
#pragma once

#include <juce_graphics/juce_graphics.h>

#include "core/Theme.h"
#include "widgets/EnergyGlow.h"

namespace t3k::ui::gallery {

inline constexpr float kCableWidth = 5.0f;

// A cable between two ports that hangs through `y` halfway along, or a little
// under them if they are lower. An end on a lane's edge meets a level run
// instead of hanging.
inline juce::Path cablePath(juce::Point<float> from, juce::Point<float> to, float y, bool level) {
  const float reach = (to.x - from.x) * 0.42f;
  y = juce::jmax(y, (from.y + to.y) / 2 + (from.y == to.y && from.y == y ? 0.0f : 6.0f));
  const float low = (8.0f * y - from.y - to.y) / 6.0f;
  juce::Path path;
  path.startNewSubPath(from);
  path.cubicTo(from.x + reach, level ? from.y : low, to.x - reach, level ? to.y : low, to.x, to.y);
  return path;
}

// The plug in a pedal's jack; `side` is -1 on the left of the pedal, 1 on the
// right.
inline constexpr float kPlugLength = 12.0f;
inline void drawPlug(juce::Graphics& g, juce::Point<float> jack, float side) {
  const auto body = juce::Rectangle<float>(kPlugLength, 7.5f).withCentre({jack.x + side * kPlugLength / 2, jack.y});
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff4a453f), body.getY(), juce::Colour(0xff14110f), body.getBottom()));
  g.fillRoundedRectangle(body, 2.0f);
  g.setColour(theme::kTitanium);
  g.fillRect(juce::Rectangle<float>(1.5f, 7.5f).withCentre({jack.x + side * 0.8f, jack.y}));
}

inline void drawCable(juce::Graphics& g, const juce::Path& path, const Glow& signal) {
  const auto stroke = [](float w) {
    return juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::butt);
  };
  g.setColour(juce::Colour(0xff2d2925));
  g.strokePath(path, stroke(kCableWidth));
  g.setColour(theme::kWhite.withAlpha(0.20f));
  g.strokePath(path, stroke(1.0f), juce::AffineTransform::translation(0, -1.4f));
  if (signal.alpha <= 0.0f) return;
  g.setColour(signal.colour.withAlpha(signal.alpha * 0.35f));
  g.strokePath(path, stroke(kCableWidth + 4.0f));
  g.setColour(signal.colour.withAlpha(juce::jmin(1.0f, signal.alpha * 1.3f)));
  g.strokePath(path, stroke(1.8f));
}

// A free spot's socket: a machined ring with a plus in its well.
inline void drawSocket(juce::Graphics& g, juce::Rectangle<float> box, bool lit) {
  g.setColour(theme::kBlack.withAlpha(0.55f));
  g.fillEllipse(box.expanded(3.0f).translated(0, 2.0f));
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff8d877c), box.getY(), juce::Colour(0xff2c2925), box.getBottom()));
  g.fillEllipse(box);
  const auto well = box.reduced(box.getWidth() * 0.13f);
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff0a0908), well.getY(), juce::Colour(0xff24211d), well.getBottom()));
  g.fillEllipse(well);
  if (lit) {
    g.setColour(theme::kAmber);
    g.drawEllipse(well, 1.5f);
  }
  const float arm = box.getWidth() * 0.17f;
  const auto c = box.getCentre();
  g.setColour(lit ? theme::kAmber : theme::kWhite.withAlpha(0.88f));
  g.fillRoundedRectangle(juce::Rectangle<float>(2 * arm, 2.0f).withCentre(c), 1.0f);
  g.fillRoundedRectangle(juce::Rectangle<float>(2.0f, 2 * arm).withCentre(c), 1.0f);
}

}  // namespace t3k::ui::gallery
