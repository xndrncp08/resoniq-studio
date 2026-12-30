#include "Ruler.h"

#include <cmath>

#include "core/Help.h"
#include "core/Paint.h"
#include "core/Wheel.h"
#include "widgets/Accessible.h"

namespace t3k::ui::track {

namespace {
constexpr float kGrip = 6.0f;
}

Ruler::Ruler(Desk& desk) : desk_(desk) {
  setTitle("Ruler");
  setHelpText(help::text(help::Key::trackRuler));
  setWantsKeyboardFocus(true);
  setMouseClickGrabsKeyboardFocus(false);
  desk_.addListener(this);
}

Ruler::~Ruler() { desk_.removeListener(this); }

void Ruler::paint(juce::Graphics& g) {
  const auto b = getLocalBounds().toFloat();
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff24211d), 0, theme::kSurface, b.getBottom()));
  g.fillRect(b);
  const auto& t = desk_.timeline;
  if (t.width() <= 0) return;
  // The loop's slot.
  const auto slot = b.withHeight(static_cast<float>(kLoop));
  g.setColour(juce::Colour(0xff0d0c0b));
  g.fillRect(slot);
  paint::hairlineH(g, 0, b.getRight(), static_cast<float>(kLoop), theme::kWhite.withAlpha(0.07f));

  const double step = t.step(14.0), named = t.step(52.0), bar = t.bar();
  const auto font = Fonts::mono(9.5f);
  for (double p = std::max(0.0, std::floor(static_cast<double>(t.left()) / step) * step);; p += step) {
    const auto x = std::round(static_cast<float>(t.x(p)));
    if (x > b.getRight()) break;
    const double bars = p / bar, names = p / named;
    const bool onBar = std::abs(bars - std::round(bars)) < 1.0e-4;
    if (std::abs(names - std::round(names)) < 1.0e-4) {
      g.setColour(theme::kWhite.withAlpha(0.35f));
      g.fillRect(juce::Rectangle<float>(x, static_cast<float>(kLoop + 3), 1.0f, b.getHeight() - kLoop - 3.0f));
      paint::text(g, t.label(p), juce::Rectangle<int>(static_cast<int>(x) + 4, kLoop + 1, 48, getHeight() - kLoop - 3), font,
                  onBar ? theme::kTitanium : theme::kSubtle);
    } else {
      const float h = onBar ? 6.0f : 3.0f;
      g.setColour(theme::kWhite.withAlpha(onBar ? 0.25f : 0.14f));
      g.fillRect(juce::Rectangle<float>(x, b.getBottom() - h, 1.0f, h));
    }
  }
  paint::hairlineH(g, 0, b.getRight(), b.getBottom() - 1.0f, theme::kBlack);

  const auto loop = desk_.studio.workstation().loop();
  if (loop.end > loop.start) {
    const auto box = juce::Rectangle<float>::leftTopRightBottom(static_cast<float>(t.x(static_cast<double>(loop.start))), 2.0f,
                                                                static_cast<float>(t.x(static_cast<double>(loop.end))), kLoop - 1.0f);
    const auto ink = loop.on ? theme::kAmber : theme::kTitanium.withAlpha(0.45f);
    g.setColour(ink.withAlpha(loop.on ? 0.30f : 0.16f));
    g.fillRoundedRectangle(box, 2.0f);
    g.setColour(ink);
    g.fillRoundedRectangle(box.withWidth(3.0f), 1.0f);
    g.fillRoundedRectangle(box.withLeft(box.getRight() - 3.0f), 1.0f);
    g.fillRect(box.withTrimmedTop(box.getHeight() - 1.5f));
  }
  if (hasKeyboardFocus(false)) paint::border(g, b, 0.0f, theme::kAmber.withAlpha(0.65f));
}

Ruler::Zone Ruler::zoneAt(juce::Point<float> p) const {
  if (p.y > kLoop) return Zone::head;
  const auto loop = desk_.studio.workstation().loop();
  if (loop.end <= loop.start) return Zone::draw;
  const auto a = static_cast<float>(desk_.timeline.x(static_cast<double>(loop.start))), b = static_cast<float>(desk_.timeline.x(static_cast<double>(loop.end)));
  const float grip = std::min(kGrip, (b - a) / 3.0f);
  if (std::abs(p.x - a) <= grip) return Zone::start;
  if (std::abs(p.x - b) <= grip) return Zone::end;
  return p.x > a && p.x < b ? Zone::body : Zone::draw;
}

void Ruler::mouseMove(const juce::MouseEvent& e) {
  const auto zone = zoneAt(e.position);
  setHelpText(help::text(zone == Zone::head ? help::Key::trackRuler : help::Key::trackLoop));
  setMouseCursor(zone == Zone::start || zone == Zone::end ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void Ruler::mouseDown(const juce::MouseEvent& e) {
  zone_ = zoneAt(e.position);
  from_ = desk_.studio.workstation().loop();
  pressAt_ = desk_.timeline.at(e.position.x);
  gesture_ = juce::Uuid().toString();
  if (zone_ == Zone::head) mouseDrag(e);
}

void Ruler::mouseDrag(const juce::MouseEvent& e) {
  const auto now = desk_.timeline.at(e.position.x);
  const bool free = e.mods.isCommandDown();
  if (zone_ == Zone::head) {
    // The grid alone: the play head cannot stop at itself.
    desk_.studio.workstation().seek(std::max<std::int64_t>(0, free ? now : desk_.timeline.snapped(now)));
    return;
  }
  if (std::abs(e.getDistanceFromDragStartX()) < 3) return;
  auto range = from_;
  const auto least = static_cast<std::int64_t>(desk_.timeline.snapStep());
  switch (zone_) {
    case Zone::draw:
      range.start = desk_.snap(std::min(pressAt_, now), free);
      range.end = std::max(range.start + least, desk_.snap(std::max(pressAt_, now), free));
      break;
    case Zone::body:
      range.start = desk_.snap(from_.start + now - pressAt_, free);
      range.end = range.start + from_.end - from_.start;
      break;
    case Zone::start: range.start = std::min(desk_.snap(from_.start + now - pressAt_, free), from_.end - least); break;
    case Zone::end: range.end = std::max(desk_.snap(from_.end + now - pressAt_, free), from_.start + least); break;
    case Zone::head: break;
  }
  range.on = true;
  desk_.studio.workstation().setLoop(range, gesture_);
}

void Ruler::mouseUp(const juce::MouseEvent& e) {
  // A click on the loop turns it on or off.
  if (zone_ == Zone::body && !e.mouseWasDraggedSinceMouseDown()) desk_.studio.toggleLoop();
}

void Ruler::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
  const float delta = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
  desk_.moveTimeline([&](Timeline& t) {
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) t.zoomBy(std::exp(w.deltaY * 1.6), e.position.x);
    else t.scrollBy(-delta * wheel::kPixelsPerUnit * 0.5f);
  });
}

void Ruler::mouseMagnify(const juce::MouseEvent& e, float factor) {
  desk_.moveTimeline([&](Timeline& t) { t.zoomBy(factor, e.position.x); });
}

bool Ruler::keyPressed(const juce::KeyPress& key) {
  const int by = key.isKeyCode(juce::KeyPress::rightKey) ? 1 : key.isKeyCode(juce::KeyPress::leftKey) ? -1 : 0;
  if (by == 0) return false;
  const auto step = static_cast<std::int64_t>(by * desk_.timeline.snapStep());
  if (key.getModifiers().isShiftDown()) {
    // The loop's end, and with Alt its start.
    auto loop = desk_.studio.workstation().loop();
    if (loop.end <= loop.start) return true;
    auto& edge = key.getModifiers().isAltDown() ? loop.start : loop.end;
    edge = desk_.timeline.snapped(edge + step);
    if (loop.end > loop.start) desk_.studio.workstation().setLoop(loop, "loop keys");
    return true;
  }
  desk_.studio.workstation().seek(desk_.timeline.snapped(desk_.studio.position() + step));
  return true;
}

std::unique_ptr<juce::AccessibilityHandler> Ruler::createAccessibilityHandler() {
  a11y::Spec spec;
  spec.role = juce::AccessibilityRole::slider;
  spec.title = a11y::fixed("Play head");
  spec.value = [this] { return "Bar " + desk_.studio.positionText(true); };
  spec.help = a11y::fixed("Arrows move the play head, with Shift the end of the loop.");
  return a11y::handler(*this, std::move(spec));
}

// ---- the play head ----

PlayHead::PlayHead(Desk& desk) : desk_(desk) { setInterceptsMouseClicks(false, false); }

void PlayHead::place(int lanesX) {
  const int x = lanesX + juce::roundToInt(desk_.timeline.x(static_cast<double>(desk_.studio.position())));
  setVisible(desk_.data() != nullptr && x >= lanesX - 1 && x <= getParentWidth());
  setTopLeftPosition(x - kGlow, getY());
}

void PlayHead::paint(juce::Graphics& g) {
  const auto b = getLocalBounds().toFloat();
  const bool playing = desk_.studio.isPlaying(), recording = desk_.studio.isRecording();
  const auto ink = recording ? theme::kAlert : playing ? theme::kAmber : theme::kWhite;
  const float x = kGlow;
  if (playing) {
    // The light of the head on the tape that has just passed it.
    g.setGradientFill(juce::ColourGradient::horizontal(ink.withAlpha(0.0f), x - kGlow, ink.withAlpha(0.20f), x));
    g.fillRect(b.withTop(static_cast<float>(Ruler::kHeight)).withRight(x));
  }
  g.setColour(theme::kBlack.withAlpha(0.6f));
  g.fillRect(juce::Rectangle<float>(x - 1.0f, static_cast<float>(Ruler::kHeight), 3.0f, b.getHeight()));
  g.setColour(ink);
  g.fillRect(juce::Rectangle<float>(x, static_cast<float>(Ruler::kLoop + 4), 1.0f, b.getHeight()));
  juce::Path cap;
  const float top = Ruler::kLoop + 3.0f, foot = Ruler::kHeight - 1.0f, half = 5.5f;
  cap.startNewSubPath(x + 0.5f - half, top);
  cap.lineTo(x + 0.5f + half, top);
  cap.lineTo(x + 0.5f + half, foot - half);
  cap.lineTo(x + 0.5f, foot);
  cap.lineTo(x + 0.5f - half, foot - half);
  cap.closeSubPath();
  g.fillPath(cap);
}

}  // namespace t3k::ui::track
