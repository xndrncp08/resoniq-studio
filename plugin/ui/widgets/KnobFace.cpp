#include "KnobFace.h"

#include <cmath>

#include "core/Equipment.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace {

// Where the cap sits in each render (design/equipment/build.py, cropped by
// finish.py), as fractions of the control box. The camera leans back, so the
// cap is raised off centre and its circles are flattened by `squash`.
struct Hardware {
  const char* image;
  float capY, capRadius, squash;
  juce::uint32 pointer;
};
constexpr Hardware kPrimary{"knob-primary", 0.5f - 0.0939f / 0.811f, 0.2154f / 0.811f, 0.951f, 0xfff2eadb};
constexpr Hardware kSecondary{"knob-secondary", 0.5f - 0.148f / 0.756f, 0.183f / 0.756f, 0.914f, 0xff100e0c};

constexpr Hardware kPedal{"knob-pedal", 0.5f - 0.148f, 0.183f, 0.914f, 0xff100e0c};

constexpr float kRingRadius = 0.476f, kRingWidth = 0.026f;

// The pointer lies on the cap, so it turns on the cap's flattened circle.
void drawPointer(juce::Graphics& g, const Hardware& hw, juce::Rectangle<float> box, float angleDeg) {
  const float side = box.getWidth(), a = juce::degreesToRadians(angleDeg);
  const juce::Point<float> cap(box.getCentreX(), box.getY() + hw.capY * side);
  const auto at = [&](float r) {
    return juce::Point<float>(cap.x + r * side * std::sin(a), cap.y - r * side * std::cos(a) * hw.squash);
  };
  g.setColour(juce::Colour(hw.pointer));
  g.drawLine({at(hw.capRadius * 0.42f), at(hw.capRadius * 0.90f)}, juce::jmax(1.2f, hw.capRadius * side * 0.16f));
}

}  // namespace

void drawPedalKnob(juce::Graphics& g, juce::Rectangle<float> box, float angleDeg) {
  equipment::draw(g, kPedal.image, box);
  drawPointer(g, kPedal, box, angleDeg);
}

void drawKnobFace(juce::Graphics& g, juce::Rectangle<float> box, float angleDeg, float arcFromDeg,
                  KnobTone tone) {
  const auto& hw = tone == KnobTone::primary ? kPrimary : kSecondary;
  const float side = box.getWidth();
  const auto c = box.getCentre();

  // The ring: a dark engraved track, lit from the zero reference out to the
  // pointer. Ascending endpoints serve centred and plain knobs alike.
  const auto ring = [&](float from, float to) {
    juce::Path arc;
    const float r = kRingRadius * side;
    arc.addCentredArc(c.x, c.y, r, r, 0.0f, juce::degreesToRadians(from), juce::degreesToRadians(to), true);
    return arc;
  };
  const auto stroke = [&](float width) {
    return juce::PathStrokeType(width * side, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
  };
  g.setColour(theme::kWhite.withAlpha(0.13f));
  g.strokePath(ring(-135.0f, 135.0f), stroke(kRingWidth));
  const float from = juce::jmin(arcFromDeg, angleDeg), to = juce::jmax(arcFromDeg, angleDeg);
  if (to - from >= 0.25f) {
    const auto lit = ring(from, to);
    g.setColour(theme::kAmber.withAlpha(0.22f));
    g.strokePath(lit, stroke(kRingWidth * 2.0f));
    g.setColour(theme::kAmber);
    g.strokePath(lit, stroke(kRingWidth));
  }

  equipment::draw(g, hw.image, box);
  drawPointer(g, hw, box, angleDeg);
}

}  // namespace t3k::ui
