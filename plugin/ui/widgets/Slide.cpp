#include "Slide.h"

#include "Accessible.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace {
constexpr float kStep = 0.01f, kFine = 8.0f;
}  // namespace

Slide::Slide(Options options) : options_(std::move(options)) {
  setTitle(options_.name);
  if (options_.help) setHelpText(help::text(*options_.help));
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
  setViewportIgnoreDragFlag(true);
  setWantsKeyboardFocus(true);
  setMouseClickGrabsKeyboardFocus(false);
}

juce::Rectangle<float> Slide::track() const {
  return getLocalBounds().toFloat().reduced(static_cast<float>(options_.cap) / 2.0f + 1.0f, 0);
}

void Slide::setValue(float normalised) {
  const float v = juce::jlimit(0.0f, 1.0f, normalised);
  if (dragging_ || juce::exactlyEqual(v, value_)) return;
  value_ = v;
  repaint();
  a11y::valueChanged(*this);
}

void Slide::setDim(bool dim) {
  if (dim_ == dim) return;
  dim_ = dim;
  repaint();
}

void Slide::emit(float normalised) {
  const float v = juce::jlimit(0.0f, 1.0f, normalised);
  if (juce::exactlyEqual(v, value_)) return;
  value_ = v;
  repaint();
  a11y::valueChanged(*this);
  if (onChange) onChange(v);
}

void Slide::nudgeTo(float normalised) {
  if (dragging_) return;
  if (onDragStateChange) onDragStateChange(true);
  emit(normalised);
  if (onDragStateChange) onDragStateChange(false);
}

bool Slide::reset() {
  if (!options_.defaultValue) return false;
  nudgeTo(*options_.defaultValue);
  return true;
}

void Slide::mouseDown(const juce::MouseEvent& e) {
  if (e.mods.isPopupMenu()) return;
  if (e.mods.isAltDown() && reset()) return;
  dragging_ = true;
  if (onDragStateChange) onDragStateChange(true);
  const auto area = track();
  const float at = area.getX() + value_ * area.getWidth();
  live_ = value_;
  lastX_ = e.position.x;
  // Off the cap: it comes to the pointer.
  if (std::abs(e.position.x - at) > static_cast<float>(options_.cap)) {
    live_ = (e.position.x - area.getX()) / juce::jmax(1.0f, area.getWidth());
    emit(live_);
  }
  repaint();
}

void Slide::mouseDrag(const juce::MouseEvent& e) {
  if (!dragging_) return;
  live_ += (e.position.x - lastX_) / juce::jmax(1.0f, track().getWidth()) / (e.mods.isShiftDown() ? kFine : 1.0f);
  lastX_ = e.position.x;
  emit(live_);
}

void Slide::mouseUp(const juce::MouseEvent&) {
  if (!dragging_) return;
  dragging_ = false;
  repaint();
  if (onDragStateChange) onDragStateChange(false);
}

void Slide::mouseDoubleClick(const juce::MouseEvent&) { reset(); }

bool Slide::keyPressed(const juce::KeyPress& key) {
  using KP = juce::KeyPress;
  const float step = key.getModifiers().isShiftDown() ? kStep / kFine : kStep;
  if (key.isKeyCode(KP::rightKey) || key.isKeyCode(KP::upKey)) nudgeTo(value_ + step);
  else if (key.isKeyCode(KP::leftKey) || key.isKeyCode(KP::downKey)) nudgeTo(value_ - step);
  else if (key.isKeyCode(KP::homeKey)) nudgeTo(0.0f);
  else if (key.isKeyCode(KP::endKey)) nudgeTo(1.0f);
  else if (key.isKeyCode(KP::deleteKey) || key.isKeyCode(KP::backspaceKey)) return reset();
  else return false;
  return true;
}

void Slide::paint(juce::Graphics& g) {
  const auto area = track();
  const float alpha = dim_ ? theme::kDisabledOpacity : 1.0f, y = area.getCentreY();
  const auto x = [&](float v) { return area.getX() + v * area.getWidth(); };
  const auto groove = juce::Rectangle<float>(area.getX(), y - 1.5f, area.getWidth(), 3.0f);
  paint::fill(g, groove, 1.5f, juce::Colour(0xff0a0908));
  paint::hairlineH(g, groove.getX() + 1, groove.getRight() - 1, groove.getBottom(), theme::kWhite.withAlpha(0.10f));
  const float a = x(std::min(options_.from, value_)), b = x(std::max(options_.from, value_));
  g.setColour(theme::kTitanium.withAlpha(0.75f * alpha));
  g.fillRoundedRectangle(a, y - 1.0f, b - a, 2.0f, 1.0f);
  if (options_.from > 0.0f) {  // the mark it is about
    g.setColour(theme::kWhite.withAlpha(0.30f * alpha));
    g.fillRect(x(options_.from) - 0.5f, y - 5.0f, 1.0f, 10.0f);
  }
  const float tall = std::min(static_cast<float>(options_.cap * 2), static_cast<float>(getHeight()));
  const auto cap = juce::Rectangle<float>(static_cast<float>(options_.cap), tall).withCentre({x(value_), y});
  paint::key(g, cap, {isMouseOver() || dragging_, false, false}, 2.0f);
  g.setColour(theme::kWhite.withAlpha((dragging_ ? 1.0f : 0.85f) * alpha));
  g.fillRect(cap.getCentreX() - 0.5f, cap.getY() + 3.0f, 1.0f, cap.getHeight() - 7.0f);
  if (hasKeyboardFocus(false)) paint::border(g, cap.expanded(2.5f), 3.5f, theme::kWhite);
}

namespace {
class SlideValue : public juce::AccessibilityValueInterface {
public:
  SlideValue(Slide& slide, const KnobScale& scale, std::function<void(float)> set) : slide_(slide), scale_(scale), set_(std::move(set)) {}
  bool isReadOnly() const override { return false; }
  double getCurrentValue() const override { return scale_.toDisplay(static_cast<double>(slide_.value())); }
  juce::String getCurrentValueAsString() const override { return scale_.format(static_cast<double>(slide_.value())); }
  void setValue(double display) override { set_(static_cast<float>(scale_.fromDisplay(display))); }
  void setValueAsString(const juce::String& text) override { setValue(text.getDoubleValue()); }
  AccessibleValueRange getRange() const override {
    const double lo = scale_.toDisplay(0), hi = scale_.toDisplay(1);
    return {{std::min(lo, hi), std::max(lo, hi)}, std::abs(hi - lo) * static_cast<double>(kStep)};
  }

private:
  Slide& slide_;
  const KnobScale& scale_;
  std::function<void(float)> set_;
};
}  // namespace

std::unique_ptr<juce::AccessibilityHandler> Slide::createAccessibilityHandler() {
  a11y::Spec spec;
  spec.role = juce::AccessibilityRole::slider;
  spec.interfaces.value = std::make_unique<SlideValue>(*this, *options_.scale, [this](float v) { nudgeTo(v); });
  spec.help = [this] {
    return help::spokenHelp(getTitle(), getHelpText()) + " Arrows adjust, Shift for fine steps." +
           (options_.defaultValue ? " Delete resets." : "");
  };
  return a11y::handler(*this, std::move(spec));
}

}  // namespace t3k::ui
