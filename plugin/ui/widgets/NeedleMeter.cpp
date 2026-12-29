#include "NeedleMeter.h"

#include <cmath>

#include "core/Equipment.h"
#include "core/Fonts.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace {
constexpr float kRise = 0.55f, kFall = 0.16f;  // of the way, per clock tick
constexpr float kRestBelow = -0.045f;          // the pin left of the scale
// The paper inside the bezel, as fractions of the render.
constexpr float kPaperX = 0.075f, kPaperTop = 0.10f, kPaperBottom = 0.115f;
}  // namespace

NeedleMeter::NeedleMeter(MeterStore& meters, UiClock& clock, juce::String meterId, const juce::String& name)
    : meters_(meters), clock_(clock), id_(std::move(meterId)), name_(name), travel_(travel(meters.level(id_))) {
  setInterceptsMouseClicks(false, false);
  setTitle(name + " level");
  clock_.addListener(this);
}

NeedleMeter::~NeedleMeter() { clock_.removeListener(this); }

float NeedleMeter::travel(float db) {
  const auto* shot = equipment::shot("meter");
  const auto* scale = shot != nullptr ? shot->raw["scale"].getArray() : nullptr;
  if (scale == nullptr || scale->isEmpty()) return 0.0f;
  const auto mark = [&](int i) { return std::pair<float, float>{scale->getReference(i)[0], scale->getReference(i)[1]}; };
  if (db <= mark(0).first) return kRestBelow;
  for (int i = 1; i < scale->size(); ++i) {
    const auto [db0, t0] = mark(i - 1);
    const auto [db1, t1] = mark(i);
    if (db <= db1) return t0 + (t1 - t0) * (db - db0) / (db1 - db0);
  }
  return 1.0f;
}

void NeedleMeter::tick() {
  const float target = travel(meters_.level(id_));
  const float next = travel_ + (target - travel_) * (target > travel_ ? kRise : kFall);
  if (std::abs(next - travel_) < 0.0008f) return;
  travel_ = next;
  repaint();
}

void NeedleMeter::paint(juce::Graphics& g) {
  const auto* shot = equipment::shot("meter");
  if (shot == nullptr || !shot->pivot) return;
  const auto box = equipment::fit("meter", getLocalBounds().toFloat());
  equipment::draw(g, "meter", box);

  juce::Graphics::ScopedSaveState state(g);
  g.reduceClipRegion(box.reduced(box.getWidth() * kPaperX, 0)
                         .withTrimmedTop(box.getHeight() * kPaperTop)
                         .withTrimmedBottom(box.getHeight() * kPaperBottom)
                         .getSmallestIntegerContainer());
  const juce::Colour ink(0xff1a1410);
  g.setColour(ink.withAlpha(0.8f));
  g.setFont(Fonts::sans(box.getHeight() * 0.075f, /*bold=*/true));
  g.drawText(name_.toUpperCase(), box.withTrimmedTop(box.getHeight() * 0.62f).withHeight(box.getHeight() * 0.1f),
             juce::Justification::centred, false);

  const float a = juce::degreesToRadians(static_cast<float>(shot->raw["sweep"]) * (2.0f * travel_ - 1.0f));
  const float reach = static_cast<float>(shot->raw["radius"]) * box.getWidth() * 1.02f;
  const juce::Point<float> pivot(box.getX() + shot->pivot->x * box.getWidth(), box.getY() + shot->pivot->y * box.getHeight());
  const juce::Line<float> needle(pivot, pivot + juce::Point<float>(std::sin(a), -std::cos(a)) * reach);
  const float w = box.getWidth() * 0.0075f;
  auto shadow = needle;
  shadow.applyTransform(juce::AffineTransform::translation(w * 1.6f, w * 2.2f));
  g.setColour(ink.withAlpha(0.22f));
  g.drawLine(shadow, w * 1.8f);
  g.setColour(ink);
  g.drawLine(needle, w);
}

}  // namespace t3k::ui
