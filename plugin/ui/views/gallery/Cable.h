// The patch cable between pieces of equipment, with the signal in it: its
// core is lit by the level measured at the output it runs from.
#pragma once

#include <juce_graphics/juce_graphics.h>

#include "core/Theme.h"
#include "widgets/EnergyGlow.h"

namespace t3k::ui::gallery {

inline constexpr float kCableWidth = 5.0f;

// A cable between two ports that hangs through `y` halfway along. An end on a
// lane's edge meets a level run instead of hanging.
inline juce::Path cablePath(juce::Point<float> from, juce::Point<float> to, float y, bool level) {
  const float reach = (to.x - from.x) * 0.42f;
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

}  // namespace t3k::ui::gallery
