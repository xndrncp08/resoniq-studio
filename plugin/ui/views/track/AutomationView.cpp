#include "AutomationView.h"

#include <cmath>

#include "Edits.h"
#include "Tape.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "widgets/Accessible.h"
#include "widgets/SecondaryPress.h"

namespace t3k::ui::track {

namespace {
constexpr float kReach = 8.0f;  // from a point's middle, to take hold of it
using Lane = resoniq::AutomationLane;
}  // namespace

AutomationView::AutomationView(Desk& desk, const juce::String& trackId)
    : desk_(desk),
      trackId_(trackId),
      level_("Level", "Level lane", help::Key::trackLaneLevel),
      pan_("Pan", "Pan lane", help::Key::trackLanePan),
      close_(Icon::X, "Close lane", help::Key::trackLaneClose) {
  setHelpText(help::text(help::Key::trackLanePoints));
  setWantsKeyboardFocus(true);
  setMouseClickGrabsKeyboardFocus(false);
  setViewportIgnoreDragFlag(true);
  for (auto* c : {&level_, &pan_, &close_}) addAndMakeVisible(c);
  level_.onClick = [this] { desk_.showLane(trackId_, Lane::kLevel); };
  pan_.onClick = [this] { desk_.showLane(trackId_, Lane::kPan); };
  // Posted: this lane goes with it.
  close_.onClick = [this] {
    juce::MessageManager::callAsync([self = juce::Component::SafePointer<AutomationView>(this)] {
      if (self != nullptr) self->desk_.showLane(self->trackId_, {});
    });
  };
}

const resoniq::Track* AutomationView::track() const {
  const auto* d = desk_.data();
  return d != nullptr ? resoniq::findTrack(*d, trackId_) : nullptr;
}

std::vector<resoniq::AutomationPoint> AutomationView::points() const {
  const auto* t = track();
  const auto* lane = t != nullptr ? t->lane(target()) : nullptr;
  return lane != nullptr ? lane->points : std::vector<resoniq::AutomationPoint>();
}

void AutomationView::sync(int lanesX) {
  lanesX_ = lanesX;
  level_.setLit(!isPan());
  pan_.setLit(isPan());
  if (chosen_ >= static_cast<int>(points().size())) chosen_ = -1;
  setTitle((isPan() ? juce::String("Pan") : juce::String("Level")) + " lane");
  resized();
  repaint();
}

void AutomationView::resized() {
  const int pad = lanesX_ < 160 ? 7 : 12;
  level_.setBounds(pad, 9, level_.bestWidth(), 20);
  pan_.setBounds(level_.getRight() + 4, 9, pan_.bestWidth(), 20);
  close_.setBounds(lanesX_ - pad - 22, 9, 22, 20);
}

juce::Rectangle<float> AutomationView::graph() const { return getLocalBounds().toFloat().withTrimmedLeft(static_cast<float>(lanesX_)).reduced(0.0f, 9.0f); }

// The same scales as the slides on the track.
float AutomationView::y(float v) const {
  const auto b = graph();
  if (isPan()) return b.getCentreY() + v * b.getHeight() / 2.0f;
  const float t = (juce::jlimit(-60.0f, 12.0f, v) + 60.0f) / 72.0f;
  return b.getBottom() - t * t * b.getHeight();
}

float AutomationView::valueAt(float at) const {
  const auto b = graph();
  if (isPan()) {
    const float v = juce::jlimit(-1.0f, 1.0f, (at - b.getCentreY()) / (b.getHeight() / 2.0f));
    return std::abs(v) < 0.05f ? 0.0f : std::round(v * 100.0f) / 100.0f;
  }
  const float t = juce::jlimit(0.0f, 1.0f, (b.getBottom() - at) / b.getHeight());
  const float db = -60.0f + 72.0f * std::sqrt(t);
  return std::abs(db) < 0.4f ? 0.0f : std::round(db * 10.0f) / 10.0f;
}

juce::String AutomationView::text(float v) const {
  if (!isPan()) return tape::gainText(v) + " dB";
  const int side = juce::roundToInt(v * 100.0f);
  return side == 0 ? "C" : (side < 0 ? "L" : "R") + juce::String(std::abs(side));
}

int AutomationView::pointAt(juce::Point<float> p) const {
  const auto all = points();
  int best = -1;
  float least = kReach;
  for (std::size_t i = 0; i < all.size(); ++i) {
    const juce::Point<float> at(static_cast<float>(lanesX_ + desk_.timeline.x(static_cast<double>(all[i].position))), y(all[i].value));
    if (const float away = at.getDistanceFrom(p); away < least) {
      least = away;
      best = static_cast<int>(i);
    }
  }
  return best;
}

void AutomationView::paint(juce::Graphics& g) {
  const auto b = getLocalBounds().toFloat();
  g.fillAll(juce::Colour(0xff0c0b0a));
  const auto head = b.withWidth(static_cast<float>(lanesX_));
  g.setGradientFill(juce::ColourGradient::horizontal(juce::Colour(0xff11100e), 0.0f, juce::Colour(0xff1b1916), head.getRight()));
  g.fillRect(head);
  g.setColour(theme::kBlack);
  g.fillRect(head.withLeft(head.getRight() - 1.0f));
  paint::hairlineH(g, 0, b.getRight(), b.getBottom() - 1.0f, theme::kWhite.withAlpha(0.06f));

  const auto* t = track();
  if (t == nullptr) return;
  const auto area = graph();
  juce::Graphics::ScopedSaveState state(g);
  g.reduceClipRegion(getLocalBounds().withTrimmedLeft(lanesX_));
  // 0 dB, or the middle.
  g.setColour(theme::kWhite.withAlpha(0.10f));
  g.fillRect(juce::Rectangle<float>(area.getX(), std::round(y(0.0f)), area.getWidth(), 1.0f));
  const auto all = points();
  if (all.empty()) {
    // The fader still has it: a click hands it over.
    const float at = y(static_cast<float>(isPan() ? t->pan : t->levelDb));
    const float dashes[]{4.0f, 4.0f};
    g.setColour(theme::kWhite.withAlpha(0.35f));
    g.drawDashedLine({area.getX(), at, area.getRight(), at}, dashes, 2, 1.0f);
    return;
  }
  const auto* lane = t->lane(target());
  juce::Path line;
  const auto clip = g.getClipBounds();
  const auto at = [&](int x) { return juce::Point<float>(static_cast<float>(x), y(lane->valueAt(std::max<std::int64_t>(0, desk_.timeline.at(x - lanesX_))))); };
  line.startNewSubPath(at(clip.getX() - 2));
  for (int x = clip.getX() - 1; x <= clip.getRight() + 2; ++x) line.lineTo(at(x));
  auto under = line;
  const float base = isPan() ? area.getCentreY() : area.getBottom();
  under.lineTo(static_cast<float>(clip.getRight() + 2), base);
  under.lineTo(static_cast<float>(clip.getX() - 2), base);
  under.closeSubPath();
  g.setColour(tape::kWet.withAlpha(0.14f));
  g.fillPath(under);
  g.setColour(tape::kWet.brighter(0.15f));
  g.strokePath(line, juce::PathStrokeType(1.5f));
  for (std::size_t i = 0; i < all.size(); ++i) {
    const bool live = static_cast<int>(i) == over_ || static_cast<int>(i) == held_ || (static_cast<int>(i) == chosen_ && hasKeyboardFocus(false));
    const juce::Point<float> at(static_cast<float>(lanesX_ + desk_.timeline.x(static_cast<double>(all[i].position))), y(all[i].value));
    const auto dot = juce::Rectangle<float>(live ? 9.0f : 7.0f, live ? 9.0f : 7.0f).withCentre(at);
    g.setColour(theme::kBlack);
    g.fillEllipse(dot.expanded(1.5f));
    g.setColour(live ? theme::kWhite : theme::kTitanium);
    g.fillEllipse(dot);
    if (live) {
      const bool left = at.x > area.getRight() - 60.0f;
      paint::text(g, text(all[i].value), juce::Rectangle<float>(left ? at.x - 66.0f : at.x + 9.0f, juce::jlimit(0.0f, b.getBottom() - 14.0f, at.y - 7.0f), 58.0f, 14.0f).toNearestInt(),
                  Fonts::mono(9.0f), theme::kWhite, left ? juce::Justification::centredRight : juce::Justification::centredLeft);
    }
  }
  if (hasKeyboardFocus(false)) paint::border(g, b.withTrimmedLeft(static_cast<float>(lanesX_)), 0.0f, theme::kAmber.withAlpha(0.65f));
}

void AutomationView::mouseMove(const juce::MouseEvent& e) {
  const int now = pointAt(e.position);
  setMouseCursor(now >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
  if (now == over_) return;
  over_ = now;
  repaint();
}

void AutomationView::mouseExit(const juce::MouseEvent&) {
  over_ = -1;
  repaint();
}

void AutomationView::mouseDown(const juce::MouseEvent& e) {
  if (e.x < lanesX_) return;
  const int hit = pointAt(e.position);
  if (isSecondaryPress(e)) {
    if (hit >= 0) desk_.edit("Delete point", [&](resoniq::SessionData& d) { return removePoint(d, trackId_, target(), hit); });
    return;
  }
  cancels_ = desk_.cancels();
  held_ = hit;
  if (hit >= 0) {
    from_ = points()[static_cast<std::size_t>(hit)];
  } else {
    from_ = {desk_.snap(desk_.timeline.at(e.x - lanesX_), e.mods.isCommandDown()), valueAt(e.position.y), false};
    // One that is only being put down: -2 until it is there.
    held_ = -2;
  }
  now_ = from_;
  if (held_ == -2) mouseDrag(e);
}

void AutomationView::mouseDrag(const juce::MouseEvent& e) {
  if (held_ == -1 || cancels_ != desk_.cancels() || (held_ >= 0 && !e.mouseWasDraggedSinceMouseDown())) return;
  auto p = from_;
  const auto by = desk_.timeline.at(e.x - lanesX_) - desk_.timeline.at(e.getMouseDownX() - lanesX_);
  // Up and down only, with Shift.
  if (std::abs(e.getDistanceFromDragStartX()) >= 3 && !e.mods.isShiftDown()) p.position = desk_.snap(from_.position + by, e.mods.isCommandDown());
  p.value = valueAt(y(from_.value) + static_cast<float>(e.getDistanceFromDragStartY()));
  now_ = p;
  desk_.preview([id = trackId_, lane = target(), index = held_, p](resoniq::SessionData& d) { return putPoint(d, id, lane, index, p); });
}

void AutomationView::mouseUp(const juce::MouseEvent&) {
  if (held_ == -1) return;
  const bool added = held_ == -2;
  held_ = -1;
  desk_.commit(added ? "Add point" : "Move point");
  repaint();
}

void AutomationView::mouseDoubleClick(const juce::MouseEvent& e) {
  // The first click of the two put a point down if there was none.
  if (const int hit = pointAt(e.position); hit >= 0 && e.x >= lanesX_)
    desk_.edit("Delete point", [&](resoniq::SessionData& d) { return removePoint(d, trackId_, target(), hit); });
}

bool AutomationView::keyPressed(const juce::KeyPress& key) {
  using K = juce::KeyPress;
  const auto all = points();
  const int count = static_cast<int>(all.size());
  const bool shift = key.getModifiers().isShiftDown();
  const auto put = [&](resoniq::AutomationPoint p, int index) {
    desk_.edit(index < 0 ? "Add point" : "Move point", [&](resoniq::SessionData& d) { return putPoint(d, trackId_, target(), index, p); });
    const auto after = points();
    for (std::size_t i = 0; i < after.size(); ++i)
      if (after[i].position == p.position) chosen_ = static_cast<int>(i);
  };
  if (key.isKeyCode(K::returnKey)) {
    const auto* t = track();
    if (t == nullptr) return true;
    const auto at = desk_.studio.position();
    const auto* lane = t->lane(target());
    put({at, lane != nullptr && count > 0 ? lane->valueAt(at) : static_cast<float>(isPan() ? t->pan : t->levelDb), false}, -1);
  } else if (!shift && (key.isKeyCode(K::leftKey) || key.isKeyCode(K::rightKey)) && count > 0) {
    chosen_ = juce::jlimit(0, count - 1, chosen_ < 0 ? 0 : chosen_ + (key.isKeyCode(K::rightKey) ? 1 : -1));
  } else if (chosen_ >= 0 && chosen_ < count) {
    auto p = all[static_cast<std::size_t>(chosen_)];
    if (key.isKeyCode(K::upKey) || key.isKeyCode(K::downKey)) {
      // Up is louder, and to the left.
      const float by = (key.isKeyCode(K::upKey) ? 1.0f : -1.0f) * (isPan() ? -0.05f : 1.0f);
      p.value = isPan() ? juce::jlimit(-1.0f, 1.0f, p.value + by) : juce::jlimit(-60.0f, 12.0f, p.value + by);
      put(p, chosen_);
    } else if (shift && (key.isKeyCode(K::leftKey) || key.isKeyCode(K::rightKey))) {
      p.position = std::max<std::int64_t>(0, p.position + static_cast<std::int64_t>((key.isKeyCode(K::rightKey) ? 1 : -1) * desk_.timeline.snapStep()));
      put(p, chosen_);
    } else if (key.isKeyCode(K::deleteKey) || key.isKeyCode(K::backspaceKey)) {
      desk_.edit("Delete point", [&](resoniq::SessionData& d) { return removePoint(d, trackId_, target(), chosen_); });
    } else {
      return false;
    }
  } else {
    return false;
  }
  a11y::valueChanged(*this);
  repaint();
  return true;
}

std::unique_ptr<juce::AccessibilityHandler> AutomationView::createAccessibilityHandler() {
  a11y::Spec spec;
  spec.role = juce::AccessibilityRole::group;
  spec.title = [this] { return getTitle(); };
  spec.value = [this] {
    const auto all = points();
    if (chosen_ < 0 || chosen_ >= static_cast<int>(all.size())) return juce::String(static_cast<int>(all.size())) + " points";
    const auto& p = all[static_cast<std::size_t>(chosen_)];
    return "Point " + juce::String(chosen_ + 1) + ", bar " + desk_.timeline.label(static_cast<double>(p.position)) + ", " + text(p.value);
  };
  spec.help = a11y::fixed("Left and right choose a point, up and down change it, Shift with left and right moves it. Return adds one at the play head, Delete removes one.");
  return a11y::handler(*this, std::move(spec));
}

}  // namespace t3k::ui::track
