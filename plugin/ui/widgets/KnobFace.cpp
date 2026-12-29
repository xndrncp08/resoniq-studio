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

// The scale engraved round a console knob: dashes from inner to outer radius,
// the longer ones at the ends and the middle.
constexpr float kScaleInner = 0.440f, kScaleOuter = 0.488f, kScaleLong = 0.420f;
constexpr float kSweep = 135.0f;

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

  // The scale: lit from the zero reference out to the pointer, the dash the
  // pointer is crossing in part. Ascending ends serve centred and plain knobs
  // alike.
  const float from = juce::jmin(arcFromDeg, angleDeg), to = juce::jmax(arcFromDeg, angleDeg);
  const int steps = side >= 50.0f ? 30 : 18;
  const float pitch = 2 * kSweep / static_cast<float>(steps), width = juce::jmax(1.1f, side * 0.026f);
  for (int i = 0; i <= steps; ++i) {
    const float deg = -kSweep + static_cast<float>(i) * pitch, a = juce::degreesToRadians(deg);
    const bool major = i == 0 || i == steps || 2 * i == steps;
    const juce::Point<float> out(std::sin(a), -std::cos(a));
    const juce::Line<float> dash(c + out * (major ? kScaleLong : kScaleInner) * side, c + out * kScaleOuter * side);
    const float lit = to - from < 0.25f ? 0.0f : juce::jlimit(0.0f, 1.0f, juce::jmin(deg - from, to - deg) / pitch + 1.0f);
    if (lit > 0.0f) {
      g.setColour(theme::kAmber.withAlpha(0.22f * lit));
      g.drawLine(dash, width * 2.6f);
    }
    g.setColour(theme::kWhite.withAlpha(major ? 0.34f : 0.20f).interpolatedWith(theme::kAmber, lit));
    g.drawLine(dash, width);
  }

  equipment::draw(g, hw.image, box);
  drawPointer(g, hw, box, angleDeg);
}

}  // namespace t3k::ui
