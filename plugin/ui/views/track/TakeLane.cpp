#include "TakeLane.h"

#include "Edits.h"
#include "Rigs.h"
#include "Tape.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "widgets/SecondaryPress.h"

namespace t3k::ui::track {

TakeLane::TakeLane(Desk& desk, const juce::String& clipId, const juce::String& takeId) : desk_(desk), clipId_(clipId), takeId_(takeId) {
  setHelpText(help::text(help::Key::trackTakeLane));
  setWantsKeyboardFocus(true);
  setMouseClickGrabsKeyboardFocus(false);
  setViewportIgnoreDragFlag(true);
}

const resoniq::Take* TakeLane::take() const {
  const auto* d = desk_.data();
  const auto* c = d != nullptr ? resoniq::findClip(*d, clipId_).second : nullptr;
  if (c == nullptr) return nullptr;
  for (const auto& t : c->takes)
    if (t.id == takeId_) return &t;
  return nullptr;
}

std::pair<std::int64_t, std::int64_t> TakeLane::reach() const {
  std::int64_t start = std::numeric_limits<std::int64_t>::max(), end = 0;
  if (const auto* d = desk_.data())
    for (const auto* c : piecesOf(*d, clipId_)) {
      start = std::min(start, c->position);
      end = std::max(end, c->end());
    }
  return {start, end};
}

bool TakeLane::isHeard() const {
  if (const auto* d = desk_.data())
    for (const auto* c : piecesOf(*d, clipId_))
      if (c->takeId == takeId_) return true;
  return false;
}

void TakeLane::sync(int lanesX) {
  lanesX_ = lanesX;
  if (const auto* t = take()) setTitle(t->name + (isHeard() ? ", heard" : ""));
  repaint();
}

void TakeLane::chooseAll() {
  desk_.edit("Choose take", [&](resoniq::SessionData& d) { return choosePieces(d, clipId_, takeId_); });
}

bool TakeLane::loopIsOver() const {
  const auto loop = desk_.studio.workstation().loop();
  const auto [start, end] = reach();
  return loop.on && std::max(loop.start, start) < std::min(loop.end, end);
}

bool TakeLane::chooseInLoop() {
  const auto loop = desk_.studio.workstation().loop();
  return loopIsOver() && desk_.edit("Comp takes", [&](resoniq::SessionData& d) { return compPieces(d, clipId_, takeId_, loop.start, loop.end); });
}

void TakeLane::paint(juce::Graphics& g) {
  const auto* d = desk_.data();
  const auto* t = take();
  if (d == nullptr || t == nullptr) return;
  const auto b = getLocalBounds().toFloat();
  const bool over = isMouseOver() || hasKeyboardFocus(false), heard = isHeard();
  g.fillAll(juce::Colour(over ? 0xff151311 : 0xff0c0b0a));
  paint::hairlineH(g, 0, b.getRight(), b.getBottom() - 1.0f, theme::kWhite.withAlpha(0.05f));

  // The tape, dim but for what is heard.
  const auto& line = desk_.timeline;
  const auto pieces = piecesOf(*d, clipId_);
  const auto x0 = static_cast<float>(lanesX_);
  {
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(getLocalBounds().withTrimmedLeft(lanesX_));
    const auto dry = desk_.shape(t->di), wet = desk_.shape(t->wet);
    for (const auto* c : pieces) {
      const auto box = juce::Rectangle<float>::leftTopRightBottom(x0 + static_cast<float>(line.x(static_cast<double>(c->position))), 2.0f,
                                                                  x0 + static_cast<float>(line.x(static_cast<double>(c->end()))), b.getBottom() - 3.0f);
      const bool lit = c->takeId == takeId_;
      tape::Look look;
      look.over = lit;
      juce::Graphics::ScopedSaveState piece(g);
      g.reduceClipRegion(tape::outline(box));
      if (lit) tape::drawBody(g, box, look);
      else paint::fill(g, box.expanded(tape::kSlant, 0.0f), 0.0f, juce::Colour(0xff191512));
      auto whole = *c;
      whole.fadeIn.length = whole.fadeOut.length = 0;
      tape::drawTake(g, line, whole, *t, dry.get(), wet.get(), x0, box, lit ? 1.0f : over ? 0.42f : 0.28f);
    }
  }

  // Its name, in the column of the tracks'.
  const auto head = b.withWidth(x0);
  g.setGradientFill(juce::ColourGradient::horizontal(juce::Colour(0xff11100e), 0.0f, juce::Colour(over ? 0xff24211c : 0xff1b1916), head.getRight()));
  g.fillRect(head.withTrimmedBottom(1.0f));
  g.setColour(theme::kBlack);
  g.fillRect(head.withLeft(head.getRight() - 1.0f));
  const auto lamp = juce::Rectangle<float>(6.0f, 6.0f).withCentre({17.0f, b.getCentreY()});
  g.setColour(heard ? theme::kAmber : theme::kWhite.withAlpha(0.18f));
  if (heard) g.fillEllipse(lamp);
  else g.drawEllipse(lamp, 1.0f);
  auto words = getLocalBounds().withWidth(lanesX_).withTrimmedLeft(30).withTrimmedRight(8);
  const auto rig = rigName(t->rig);
  if (rig.isNotEmpty()) paint::text(g, rig, words.removeFromBottom(18).withTrimmedBottom(4), Fonts::sans(10.0f), tape::kWet.brighter(0.2f).withAlpha(heard ? 0.95f : 0.6f));
  paint::text(g, t->name, rig.isNotEmpty() ? words.withTrimmedTop(3) : words, Fonts::sans(11.0f, true), theme::kWhite.withAlpha(heard ? 0.95f : 0.6f));
  if (hasKeyboardFocus(false)) paint::border(g, b, 0.0f, theme::kAmber.withAlpha(0.65f));
}

void TakeLane::mouseDown(const juce::MouseEvent& e) {
  if (isSecondaryPress(e)) {
    if (onMenu) onMenu(*this, e.getPosition());
    return;
  }
  pressed_ = true;
  dragged_ = false;
  cancels_ = desk_.cancels();
  pressAt_ = desk_.timeline.at(e.position.x - static_cast<float>(lanesX_));
}

void TakeLane::mouseDrag(const juce::MouseEvent& e) {
  if (!pressed_ || cancels_ != desk_.cancels() || e.getMouseDownX() < lanesX_ || (!dragged_ && std::abs(e.getDistanceFromDragStartX()) < 4)) return;
  dragged_ = true;
  const auto at = desk_.timeline.at(e.position.x - static_cast<float>(lanesX_));
  const bool free = e.mods.isCommandDown();
  const auto start = desk_.snap(std::min(pressAt_, at), free), end = desk_.snap(std::max(pressAt_, at), free);
  desk_.preview([clip = clipId_, take = takeId_, start, end](resoniq::SessionData& d) { return compPieces(d, clip, take, start, end); });
}

void TakeLane::mouseUp(const juce::MouseEvent&) {
  if (!std::exchange(pressed_, false)) return;
  if (dragged_) desk_.commit("Comp takes");
  else chooseAll();
}

bool TakeLane::keyPressed(const juce::KeyPress& key) {
  if (key.isKeyCode(juce::KeyPress::returnKey)) chooseAll();
  else return false;
  return true;
}

void TakeLane::keyboardContextMenu() {
  if (onMenu) onMenu(*this, {30, getHeight()});
}

std::unique_ptr<juce::AccessibilityHandler> TakeLane::createAccessibilityHandler() {
  a11y::Spec spec;
  spec.role = juce::AccessibilityRole::radioButton;
  spec.title = [this] { return getTitle(); };
  spec.help = [this] { return getHelpText(); };
  spec.checked = [this] { return isHeard(); };
  spec.actions.addAction(juce::AccessibilityActionType::press, [this] { chooseAll(); });
  spec.actions.addAction(juce::AccessibilityActionType::showMenu, [this] { keyboardContextMenu(); });
  return a11y::handler(*this, std::move(spec));
}

}  // namespace t3k::ui::track
