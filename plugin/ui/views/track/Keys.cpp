#include "Keys.h"

#include <cmath>

#include "Tape.h"
#include "core/Paint.h"
#include "widgets/Accessible.h"

namespace t3k::ui::track {

namespace {
constexpr float kWordSize = 8.5f;
constexpr float kCap = 9.0f;
}  // namespace

TinyKey::TinyKey(const juce::String& word, const juce::String& name, help::Key help) : word_(word) {
  setTitle(name);
  setHelpText(help::text(help));
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

TinyKey::TinyKey(Icon icon, const juce::String& name, help::Key help) : TinyKey(juce::String(), name, help) { icon_ = icon; }

void TinyKey::setWord(const juce::String& word) {
  if (word == word_) return;
  word_ = word;
  repaint();
}

void TinyKey::setLit(bool lit, juce::Colour light) {
  if (lit == getToggleState() && light == light_) return;
  light_ = light;
  setToggleable(true);
  setToggleState(lit, juce::dontSendNotification);
  repaint();
}

int TinyKey::bestWidth() const { return juce::roundToInt(Fonts::width(Fonts::panel(kWordSize), word_.toUpperCase())) + 14; }

void TinyKey::paintButton(juce::Graphics& g, bool over, bool down) {
  const auto box = getLocalBounds().toFloat();
  const bool lit = getToggleState();
  paint::key(g, box, {over, down, lit && light_ == theme::kAmber}, 4.0f);
  const float push = down ? 0.5f : -0.5f;
  // Chosen, but nothing that sounds.
  if (lit && light_ == theme::kWhite) paint::border(g, box.reduced(0.5f).translated(0.0f, push), 4.0f, theme::kWhite.withAlpha(0.6f));
  if (lamp_) {
    const auto lamp = box.withSizeKeepingCentre(9.0f, 9.0f).translated(0.0f, push);
    if (lit) {
      g.setColour(light_.withAlpha(0.25f));
      g.fillEllipse(lamp.expanded(3.0f));
      g.setColour(light_);
      g.fillEllipse(lamp);
    } else {
      g.setColour(light_.withAlpha(over ? 0.9f : 0.55f));
      g.drawEllipse(lamp.reduced(0.75f), 1.5f);
    }
    return;
  }
  const auto ink = !isEnabled() ? theme::kSubtle : lit ? light_ : over ? theme::kWhite : theme::kTitanium;
  if (icon_) Icons::draw(g, *icon_, box.withSizeKeepingCentre(12.0f, 12.0f).translated(0.0f, push), ink);
  else paint::capText(g, word_.toUpperCase(), box.translated(0.0f, push), Fonts::panel(kWordSize), kWordSize, ink);
}

Slide::Slide(Kind kind, const juce::String& name, help::Key help) : kind_(kind) {
  setTitle(name);
  setHelpText(help::text(help));
  setWantsKeyboardFocus(true);
  setMouseClickGrabsKeyboardFocus(false);
  setViewportIgnoreDragFlag(true);
  setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
}

// The slot is a fader's: fine near 0 dB, coarse where it is all but silent.
double Slide::toTravel(double v) const {
  if (kind_ == Kind::pan) return (v + 1.0) / 2.0;
  const double t = (juce::jlimit(kLeast, kMost, v) - kLeast) / (kMost - kLeast);
  return t * t;
}

double Slide::fromTravel(double t) const {
  t = juce::jlimit(0.0, 1.0, t);
  return kind_ == Kind::pan ? t * 2.0 - 1.0 : kLeast + std::sqrt(t) * (kMost - kLeast);
}

juce::Rectangle<float> Slide::slot() const { return getLocalBounds().toFloat().reduced(kCap / 2.0f, 0.0f); }

void Slide::setValue(double v) {
  if (std::abs(v - value_) < 1.0e-6) return;
  value_ = v;
  a11y::valueChanged(*this);
  repaint();
}

void Slide::setMeter(float db) {
  // In half points, or every flicker of a decibel would be a repaint.
  const auto place = [&](float level) { return juce::roundToInt(toTravel(level) * getWidth() * 2.0); };
  if (place(db) == place(meter_)) return;
  meter_ = db;
  repaint();
}

juce::String Slide::text() const {
  if (kind_ == Kind::level) return value_ <= kLeast ? "off" : tape::gainText(value_);
  const int side = juce::roundToInt(value_ * 100.0);
  return side == 0 ? "C" : (side < 0 ? "L" : "R") + juce::String(std::abs(side));
}

void Slide::paint(juce::Graphics& g) {
  const auto s = slot();
  const float h = kind_ == Kind::level ? 7.0f : 5.0f;
  const auto groove = getLocalBounds().toFloat().withSizeKeepingCentre(static_cast<float>(getWidth()), h);
  paint::fill(g, groove, h / 2.0f, juce::Colour(0xff0a0908));
  paint::border(g, groove, h / 2.0f, theme::kWhite.withAlpha(0.10f));
  const float x = s.getX() + static_cast<float>(toTravel(value_)) * s.getWidth();
  if (kind_ == Kind::level) {
    if (toTravel(meter_) * s.getWidth() > 3.0) {
      const float to = s.getX() + static_cast<float>(toTravel(meter_)) * s.getWidth();
      const auto lit = groove.reduced(2.0f).withRight(to);
      g.setColour(meter_ > 0.0f ? theme::kAlert : theme::kAmber);
      g.fillRoundedRectangle(lit, 1.5f);
    }
    // 0 dB, cut into the panel.
    const float zero = s.getX() + static_cast<float>(toTravel(0.0)) * s.getWidth();
    g.setColour(theme::kWhite.withAlpha(0.28f));
    g.fillRect(juce::Rectangle<float>(1.0f, 2.0f).withCentre({zero, groove.getBottom() + 2.5f}));
    g.fillRect(juce::Rectangle<float>(1.0f, 2.0f).withCentre({zero, groove.getY() - 2.5f}));
  } else {
    const float middle = s.getCentreX();
    g.setColour(theme::kWhite.withAlpha(0.45f));
    g.fillRect(juce::Rectangle<float>::leftTopRightBottom(std::min(middle, x), groove.getCentreY() - 0.5f, std::max(middle, x), groove.getCentreY() + 0.5f));
    g.fillRect(juce::Rectangle<float>(1.0f, 2.0f).withCentre({middle, groove.getY() - 2.5f}));
  }
  const auto cap = juce::Rectangle<float>(kCap, std::min(16.0f, static_cast<float>(getHeight()))).withCentre({x, groove.getCentreY()});
  const bool hot = isMouseOverOrDragging() || hasKeyboardFocus(false);
  g.setColour(theme::kBlack.withAlpha(0.6f));
  g.fillRoundedRectangle(cap.expanded(1.0f), 3.0f);
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(hot ? 0xff8a8276 : 0xff6f685e), cap.getY(), juce::Colour(0xff39342d), cap.getBottom()));
  g.fillRoundedRectangle(cap.reduced(0.5f), 2.0f);
  g.setColour(hasKeyboardFocus(false) ? theme::kAmber : theme::kWhite);
  g.fillRect(juce::Rectangle<float>(1.0f, cap.getHeight() - 5.0f).withCentre(cap.getCentre()));
}

void Slide::set(double v, const juce::String& gesture) {
  v = kind_ == Kind::pan ? juce::jlimit(-1.0, 1.0, v) : juce::jlimit(kLeast, kMost, v);
  // Holds at the middle and at 0 dB for a moment.
  if (gesture.isNotEmpty() && std::abs(toTravel(v) - toTravel(0.0)) * slot().getWidth() < 2.0) v = 0.0;
  if (std::abs(v - value_) < 1.0e-6) return;
  setValue(v);
  if (onChange) onChange(v, gesture);
}

void Slide::mouseDown(const juce::MouseEvent& e) {
  if (!e.mods.isLeftButtonDown() || e.mods.isPopupMenu()) return;
  gesture_ = juce::Uuid().toString();
  from_ = toTravel(value_);
  repaint();
}

void Slide::mouseDrag(const juce::MouseEvent& e) {
  if (gesture_.isEmpty()) return;
  const double fine = e.mods.isShiftDown() ? 0.15 : 1.0;
  set(fromTravel(from_ + e.getDistanceFromDragStartX() * fine / std::max(1.0f, slot().getWidth())), gesture_);
}

void Slide::mouseUp(const juce::MouseEvent&) {
  gesture_.clear();
  repaint();
}

bool Slide::keyPressed(const juce::KeyPress& key) {
  const bool fine = key.getModifiers().isShiftDown();
  const double step = kind_ == Kind::pan ? (fine ? 0.01 : 0.05) : (fine ? 0.1 : 1.0);
  if (key.isKeyCode(juce::KeyPress::rightKey) || key.isKeyCode(juce::KeyPress::upKey)) set(value_ + step, {});
  else if (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::downKey)) set(value_ - step, {});
  else if (key.isKeyCode(juce::KeyPress::homeKey)) set(0.0, {});
  else return false;
  return true;
}

std::unique_ptr<juce::AccessibilityHandler> Slide::createAccessibilityHandler() {
  struct Value : juce::AccessibilityRangedNumericValueInterface {
    explicit Value(Slide& s) : slide(s) {}
    bool isReadOnly() const override { return false; }
    double getCurrentValue() const override { return slide.value_; }
    void setValue(double v) override { slide.set(v, {}); }
    AccessibleValueRange getRange() const override {
      return slide.kind_ == Kind::pan ? AccessibleValueRange{{-1.0, 1.0}, 0.01} : AccessibleValueRange{{kLeast, kMost}, 0.1};
    }
    Slide& slide;
  };
  a11y::Spec spec;
  spec.role = juce::AccessibilityRole::slider;
  spec.interfaces.value = std::make_unique<Value>(*this);
  spec.help = [this] { return getHelpText(); };
  return a11y::handler(*this, std::move(spec));
}

}  // namespace t3k::ui::track
