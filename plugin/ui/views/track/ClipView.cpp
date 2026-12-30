#include "ClipView.h"

#include <cmath>

#include "Edits.h"
#include "Rigs.h"
#include "Tape.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "widgets/SecondaryPress.h"

namespace t3k::ui::track {

namespace {
constexpr float kEdge = 6.0f, kCorner = 9.0f;
constexpr int kLeastForCorners = 44, kLeastForGain = 210;
constexpr double kDbPerPoint = 0.1, kShortest = 0.01;  // seconds
constexpr int kGainWidth = 38;

help::Key hintFor(int zone) {
  constexpr help::Key kHints[]{help::Key::trackClip,     help::Key::trackClipEdge, help::Key::trackClipEdge,
                               help::Key::trackClipFade, help::Key::trackClipFade, help::Key::trackClipGain};
  return kHints[zone];
}
}  // namespace

ClipView::ClipView(Desk& desk, ClipHost& host, const juce::String& clipId)
    : desk_(desk),
      host_(host),
      id_(clipId),
      takes_("Takes", "Takes", help::Key::trackTakes),
      reamp_("Reamp", "Reamp", help::Key::trackReamp) {
  setWantsKeyboardFocus(true);
  setMouseClickGrabsKeyboardFocus(false);
  setViewportIgnoreDragFlag(true);
  setHelpText(help::text(help::Key::trackClip));
  takes_.onClick = [this] { desk_.unfold(desk_.unfolded() == id_ ? juce::String() : id_); };
  reamp_.onClick = [this] { host_.openRoom(id_); };
  addChildComponent(takes_);
  addChildComponent(reamp_);
}

const resoniq::Clip* ClipView::clip() const {
  const auto* d = desk_.data();
  return d != nullptr ? resoniq::findClip(*d, id_).second : nullptr;
}

bool ClipView::hot() const { return over_ || pressed_ || desk_.isSelected(id_) || hasKeyboardFocus(true); }

void ClipView::sync(bool muted) {
  const auto* c = clip();
  if (c == nullptr) return;
  muted_ = muted;
  const auto* take = c->take();
  setTitle((take != nullptr ? take->name : juce::String("Clip")) + ", bar " +
           desk_.timeline.label(static_cast<double>(c->position)) + " to " + desk_.timeline.label(static_cast<double>(c->end())));
  const bool several = c->takes.size() > 1;
  const auto word = juce::String(static_cast<int>(c->takes.size())) + " takes";
  takes_.setWord(word);
  takes_.setTitle("Takes: " + juce::String(static_cast<int>(c->takes.size())));
  takes_.setLit(desk_.unfolded() == id_);
  takes_.setVisible(several && getWidth() > 90 && (hot() || takes_.getToggleState() || getWidth() > 150));
  reamp_.setVisible(take != nullptr && take->di.file.isNotEmpty() && getWidth() > (several ? 230 : 150) && hot());
  resized();
  repaint();
}

juce::Rectangle<float> ClipView::box() const {
  return getLocalBounds().toFloat().reduced(static_cast<float>(tape::kOver), 0.0f);
}

float ClipView::fadeX(const resoniq::Clip& c, bool in) const {
  const auto b = box();
  const auto points = static_cast<float>(static_cast<double>(in ? c.fadeIn.length : c.fadeOut.length) / desk_.timeline.samplesPerPoint());
  return in ? std::min(b.getRight(), b.getX() + points) : std::max(b.getX(), b.getRight() - points);
}

juce::Rectangle<float> ClipView::gainBox() const {
  if (getWidth() < kLeastForGain) return {};
  int right = getWidth() - tape::kOver - 8;
  for (const auto* key : {&takes_, &reamp_})
    if (key->isVisible()) right = std::min(right, key->getX() - 4);
  return juce::Rectangle<int>(right - kGainWidth, 0, kGainWidth, tape::kTitle).toFloat();
}

void ClipView::resized() {
  int right = getWidth() - tape::kOver - 8;
  if (const auto* c = clip(); c != nullptr && c->fadeOut.length > 0)
    right = std::min(right, std::max(getWidth() / 2, juce::roundToInt(fadeX(*c, false)) - 4));
  for (auto* key : {&takes_, &reamp_}) {
    if (!key->isVisible()) continue;
    const int w = key->bestWidth();
    key->setBounds(right - w, 2, w, tape::kTitle - 2);
    right -= w + 4;
  }
}

void ClipView::paint(juce::Graphics& g) {
  const auto* c = clip();
  if (c == nullptr) return;
  const auto b = box();
  const bool selected = desk_.isSelected(id_), hot = this->hot();
  tape::Look look;
  look.selected = selected;
  look.over = over_;
  look.muted = muted_;
  const double perPoint = desk_.timeline.samplesPerPoint();
  tape::drawBody(g, b, look, c, perPoint);

  const auto* take = c->take();
  if (take == nullptr) return;
  const float x0 = b.getX() - static_cast<float>(desk_.timeline.x(static_cast<double>(c->position)));
  {
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(tape::outline(b, c, perPoint));
    const auto dry = desk_.shape(take->di), wet = desk_.shape(take->wet);
    tape::drawTake(g, desk_.timeline, *c, *take, dry.get(), wet.get(), x0, b.withTrimmedTop(static_cast<float>(tape::kTitle)).withTrimmedBottom(2.0f),
                   muted_ ? 0.35f : 1.0f);
  }

  // The title: which take, and the rig it was played through.
  int right = getWidth() - tape::kOver - 8;
  for (const auto* key : {&takes_, &reamp_})
    if (key->isVisible()) right = std::min(right, key->getX() - 6);
  if (const auto gain = gainBox(); !gain.isEmpty() && (hot || std::abs(c->gainDb) > 0.05)) {
    const bool live = zone_ == Zone::gain && (over_ || pressed_);
    paint::text(g, tape::gainText(c->gainDb), gain.toNearestInt(), Fonts::mono(9.0f), live ? theme::kWhite : theme::kMuted,
                juce::Justification::centredRight);
    right = std::min(right, static_cast<int>(gain.getX()) - 4);
  }
  // Clear of the corner a fade is pulled out by.
  auto line = juce::Rectangle<int>::leftTopRightBottom(tape::kOver + (hot && getWidth() >= kLeastForCorners ? 17 : 9), 0, right, tape::kTitle);
  if (c->fadeIn.length > 0) line = line.withLeft(std::min(right, std::max(line.getX(), juce::roundToInt(fadeX(*c, true)) + 9)));
  if (line.getWidth() > 26) {
    const auto name = Fonts::sans(10.5f, true);
    const int w = std::min(line.getWidth(), juce::roundToInt(Fonts::width(name, take->name)) + 2);
    paint::text(g, take->name, line.removeFromLeft(w), name, theme::kWhite.withAlpha(muted_ ? 0.5f : 0.92f));
    line.removeFromLeft(8);
    if (const auto rig = rigName(take->rig); line.getWidth() > 40 && rig.isNotEmpty())
      paint::text(g, rig, line, Fonts::sans(10.5f), tape::kWet.brighter(0.25f).withAlpha(muted_ ? 0.4f : 0.9f));
  }

  if (!hot || getWidth() < kLeastForCorners) return;
  // The corners a fade is pulled out by.
  for (const bool in : {true, false}) {
    const auto at = juce::Rectangle<float>(7.0f, 7.0f).withCentre({fadeX(*c, in) + (in ? 7.0f : -1.0f), 4.5f});
    const bool live = zone_ == (in ? Zone::fadeIn : Zone::fadeOut) && (over_ || pressed_);
    paint::fill(g, at.expanded(1.0f), 2.5f, theme::kBlack.withAlpha(0.7f));
    paint::fill(g, at, 2.0f, theme::kWhite.withAlpha(live ? 1.0f : 0.65f));
  }
}

ClipView::Zone ClipView::zoneAt(juce::Point<float> p) const {
  const auto* c = clip();
  if (c == nullptr) return Zone::body;
  const auto b = box();
  if (getWidth() >= kLeastForCorners && p.y < kCorner + 3.0f)
    for (const bool in : {true, false})
      if (std::abs(p.x - (fadeX(*c, in) + (in ? 7.0f : -1.0f))) < kCorner) return in ? Zone::fadeIn : Zone::fadeOut;
  // Never more than a third of a short clip, so there is a middle to hold it by.
  const float edge = std::min(kEdge, b.getWidth() / 3.0f);
  if (p.x < b.getX() + edge) return Zone::start;
  if (p.x > b.getRight() - edge) return Zone::end;
  if (gainBox().contains(p)) return Zone::gain;
  return Zone::body;
}

void ClipView::setZone(Zone zone) {
  if (zone_ == zone) return;
  zone_ = zone;
  setHelpText(help::text(hintFor(static_cast<int>(zone))));
  setMouseCursor(zone == Zone::body   ? juce::MouseCursor::NormalCursor
                 : zone == Zone::gain ? juce::MouseCursor::UpDownResizeCursor
                                      : juce::MouseCursor::LeftRightResizeCursor);
  repaint();
}

void ClipView::mouseEnter(const juce::MouseEvent& e) {
  over_ = true;
  sync(muted_);
  mouseMove(e);
}

void ClipView::mouseExit(const juce::MouseEvent&) {
  over_ = isMouseOver(true);  // onto one of its own keys
  sync(muted_);
}

void ClipView::mouseMove(const juce::MouseEvent& e) {
  if (!pressed_) setZone(zoneAt(e.position));
}

void ClipView::mouseDown(const juce::MouseEvent& e) {
  const auto* c = clip();
  if (c == nullptr) return;
  if (isSecondaryPress(e)) {
    if (!desk_.isSelected(id_)) desk_.select({id_});
    host_.openClipMenu(*this, e.getPosition());
    return;
  }
  setZone(zoneAt(e.position));
  auto chosen = desk_.selection();
  onlyThis_ = false;
  if (e.mods.isShiftDown() || e.mods.isCommandDown()) {
    if (chosen.contains(id_)) chosen.removeString(id_);
    else chosen.add(id_);
  } else if (!chosen.contains(id_)) {
    chosen = juce::StringArray(id_);
  } else {
    // One of several: they are dragged together, and let go without a drag
    // only this one stays selected.
    onlyThis_ = true;
    chosen.removeString(id_);
    chosen.add(id_);
  }
  from_ = *c;
  pressed_ = true;
  dragged_ = false;
  cancels_ = desk_.cancels();
  const auto at = e.getEventRelativeTo(getParentComponent());
  pressAt_ = desk_.timeline.at(at.position.x);
  pressY_ = at.y;
  desk_.select(chosen);
  beginDragAutoRepeat(40);
}

void ClipView::mouseDrag(const juce::MouseEvent& e) {
  if (!pressed_ || !desk_.isSelected(id_) || cancels_ != desk_.cancels()) return;
  if (!dragged_ && std::abs(e.getDistanceFromDragStartX()) < 3 && std::abs(e.getDistanceFromDragStartY()) < 3) return;
  dragged_ = true;
  auto& t = desk_.timeline;
  const auto at = e.getEventRelativeTo(getParentComponent());
  // Near either end of the page it turns on.
  constexpr int kNearEnd = 24;
  if (zone_ != Zone::gain && t.width() > 6 * kNearEnd) {
    if (at.x > t.width() - kNearEnd) desk_.moveTimeline([](Timeline& l) { l.scrollBy(14); });
    else if (at.x < kNearEnd && t.left() > 0) desk_.moveTimeline([](Timeline& l) { l.scrollBy(-14); });
  }
  const auto by = t.at(at.position.x) - pressAt_;
  const bool free = e.mods.isCommandDown();
  const auto id = id_;
  const auto from = from_;
  const auto least = static_cast<std::int64_t>(kShortest * t.sampleRate());
  switch (zone_) {
    case Zone::body: {
      const auto ids = desk_.selection();
      auto start = desk_.snap(from.position + by, free, ids);
      // Whichever end is nearer to something it can stop at.
      const auto end = desk_.snap(from.end() + by, free, ids);
      if (std::abs(end - from.end() - by) < std::abs(start - from.position - by)) start = end - from.length;
      const auto track = ids.size() == 1 ? host_.trackAt(at.y) : juce::String();
      desk_.preview([ids, move = start - from.position, track](resoniq::SessionData& d) { return moveClips(d, ids, move, track); });
      break;
    }
    case Zone::start: {
      const auto start = std::min(desk_.snap(from.position + by, free, {id}), from.end() - least);
      desk_.preview([=](resoniq::SessionData& d) { return resoniq::trimClip(d, id, start, from.end()); });
      break;
    }
    case Zone::end: {
      const auto end = std::max(desk_.snap(from.end() + by, free, {id}), from.position + least);
      desk_.preview([=](resoniq::SessionData& d) { return resoniq::trimClip(d, id, from.position, end); });
      break;
    }
    case Zone::fadeIn:
    case Zone::fadeOut: {
      auto in = from.fadeIn, out = from.fadeOut;
      if (zone_ == Zone::fadeIn) in.length = std::clamp<std::int64_t>(in.length + by, 0, from.length - out.length);
      else out.length = std::clamp<std::int64_t>(out.length - by, 0, from.length - in.length);
      desk_.preview([=](resoniq::SessionData& d) { return resoniq::setFades(d, id, in, out); });
      break;
    }
    case Zone::gain: {
      const double db = from.gainDb - (at.y - pressY_) * kDbPerPoint * (e.mods.isShiftDown() ? 0.2 : 1.0);
      desk_.preview([=, gain = juce::jlimit(-40.0, 24.0, db)](resoniq::SessionData& d) {
        auto* c = resoniq::findClip(d, id).second;
        if (c == nullptr) return false;
        c->gainDb = std::round(gain * 10.0) / 10.0;
        return true;
      });
      break;
    }
  }
}

void ClipView::mouseUp(const juce::MouseEvent& e) {
  if (!pressed_) return;
  pressed_ = false;
  if (dragged_) {
    constexpr const char* kNames[]{"Move clip", "Trim clip", "Trim clip", "Fade in", "Fade out", "Clip level"};
    // This may take the clip's own component away.
    const juce::Component::SafePointer<ClipView> self(this);
    desk_.commit(kNames[static_cast<int>(zone_)]);
    if (self == nullptr) return;
  } else if (onlyThis_) {
    desk_.select({id_});
  }
  setZone(zoneAt(e.position));
  sync(muted_);
}

void ClipView::focusGained(FocusChangeType) {
  if (!desk_.isSelected(id_)) desk_.select({id_});
  repaint();
}

void ClipView::keyboardContextMenu() {
  if (!desk_.isSelected(id_)) desk_.select({id_});
  host_.openClipMenu(*this, {tape::kOver + 12, tape::kTitle});
}

std::unique_ptr<juce::AccessibilityHandler> ClipView::createAccessibilityHandler() {
  a11y::Spec spec;
  spec.role = juce::AccessibilityRole::group;
  spec.title = [this] { return getTitle(); };
  spec.help = [] { return help::text(help::Key::trackClip); };
  spec.actions.addAction(juce::AccessibilityActionType::focus, [this] { grabKeyboardFocus(); });
  spec.actions.addAction(juce::AccessibilityActionType::showMenu, [this] { keyboardContextMenu(); });
  return a11y::handler(*this, std::move(spec));
}

}  // namespace t3k::ui::track
