#include "TrackHead.h"

#include "Tape.h"
#include "core/Paint.h"
#include "widgets/AccessibleGroup.h"

namespace t3k::ui::track {

namespace {
constexpr int kPad = 12, kSide = 34;  // the column with the lamp and the two names of the tape
constexpr int kKeyWidth = 24, kKeyHeight = 20;
constexpr int kLeastForNames = 96;
}  // namespace

TrackHead::TrackHead(Desk& desk, const juce::String& trackId)
    : desk_(desk),
      id_(trackId),
      arm_("", "Arm", help::Key::trackArm),
      mute_("M", "Mute", help::Key::trackMute),
      solo_("S", "Solo", help::Key::trackSolo),
      level_(Slide::Kind::level, "Level", help::Key::trackLevel),
      pan_(Slide::Kind::pan, "Pan", help::Key::trackPan) {
  arm_.setLamp(true);
  for (auto* c : std::initializer_list<juce::Component*>{&arm_, &mute_, &solo_, &pan_, &level_}) addAndMakeVisible(c);
  arm_.onClick = [this] { set("Arm", [](resoniq::Track& t) { t.arm = !t.arm; }); };
  mute_.onClick = [this] { set("Mute", [](resoniq::Track& t) { t.mute = !t.mute; }); };
  solo_.onClick = [this] { set("Solo", [](resoniq::Track& t) { t.solo = !t.solo; }); };
  level_.onChange = [this](double v, const juce::String& gesture) { set("Level", [v](resoniq::Track& t) { t.levelDb = v; }, gesture); };
  pan_.onChange = [this](double v, const juce::String& gesture) { set("Pan", [v](resoniq::Track& t) { t.pan = v; }, gesture); };
}

void TrackHead::set(const char* name, const std::function<void(resoniq::Track&)>& change, const juce::String& gesture) {
  desk_.edit(name, [&](resoniq::SessionData& d) {
    auto* track = resoniq::findTrack(d, id_);
    if (track == nullptr) return false;
    change(*track);
    return true;
  }, gesture);
}

void TrackHead::sync(const resoniq::Track& t) {
  a11y::makeGroup(*this, t.name);
  kind_ = t.kind;
  arm_.setVisible(t.kind != resoniq::TrackKind::bus);
  if (arm_.getToggleState() != t.arm) repaint();
  arm_.setLit(t.arm, theme::kAlert);
  mute_.setLit(t.mute);
  solo_.setLit(t.solo);
  level_.setValue(t.levelDb);
  pan_.setValue(t.pan);
  // A lane in the timeline has taken the control over.
  const auto* level = t.lane(resoniq::AutomationLane::kLevel);
  const auto* pan = t.lane(resoniq::AutomationLane::kPan);
  levelLane_ = level != nullptr && !level->points.empty();
  panLane_ = pan != nullptr && !pan->points.empty();
  level_.setEnabled(!levelLane_);
  pan_.setEnabled(!panLane_);
  level_.setAlpha(levelLane_ ? theme::kDisabledOpacity : 1.0f);
  pan_.setAlpha(panLane_ ? theme::kDisabledOpacity : 1.0f);
  const auto value = levelLane_ ? juce::String("lane") : level_.text();
  if (t.name == name_ && value == value_) return;
  name_ = t.name;
  value_ = value;
  repaint();
}

juce::Rectangle<int> TrackHead::nameBox() const { return {kPad, 8, getWidth() - kPad - kSide - 10, 18}; }

void TrackHead::paint(juce::Graphics& g) {
  const auto b = getLocalBounds().toFloat();
  juce::Path panel;
  panel.startNewSubPath(0, 0);
  panel.lineTo(b.getRight(), 0);
  panel.lineTo(b.getRight() - tape::kSlant, b.getBottom());
  panel.lineTo(0, b.getBottom());
  panel.closeSubPath();
  g.setGradientFill(juce::ColourGradient::vertical(theme::kSurfaceRaised.brighter(0.04f), 0, theme::kSurface, b.getBottom()));
  g.fillPath(panel);
  if (arm_.isVisible() && arm_.getToggleState()) {
    g.setColour(theme::kAlert);
    g.fillRect(0, 1, 3, getHeight() - 2);
  }
  g.setColour(theme::kWhite.withAlpha(0.08f));
  g.fillRect(b.withHeight(1.0f));
  g.setColour(theme::kBlack);
  g.fillRect(b.withTop(b.getBottom() - 1.0f).withTrimmedRight(tape::kSlant));
  g.drawLine({b.getRight() - 0.5f, 0, b.getRight() - tape::kSlant - 0.5f, b.getBottom()}, 1.5f);
  g.setColour(theme::kWhite.withAlpha(0.14f));
  g.drawLine({b.getRight() - 1.75f, 0, b.getRight() - tape::kSlant - 1.75f, b.getBottom()}, 1.0f);

  auto row = nameBox();
  const auto figure = Fonts::mono(9.5f);
  const int w = juce::roundToInt(Fonts::width(figure, value_)) + 2;
  if (editor_ == nullptr) {
    paint::text(g, value_, row.removeFromRight(w), figure, theme::kMuted, juce::Justification::centredRight);
    paint::text(g, name_, row.withTrimmedRight(4), Fonts::sans(12.5f, true), theme::kWhite);
  }
  // Which half of the tape is which.
  if (kind_ == resoniq::TrackKind::guitar && getHeight() >= kLeastForNames) {
    const float top = tape::kTitle, half = (b.getHeight() - top - 2.0f) / 2.0f;
    const auto name = [&](const char* word, float middle, juce::Colour colour) {
      const float right = b.getRight() - 6.0f - tape::kSlant * middle / b.getHeight();
      paint::capText(g, word, {right - 40.0f, middle - 6.0f, 40.0f, 12.0f}, Fonts::panel(7.0f), 7.0f, colour, juce::Justification::centredRight);
    };
    name("DRY", std::max(40.0f, top + half * 0.5f), tape::kDry.withAlpha(0.80f));
    name("RIG", top + half * 1.5f, tape::kWet);
  }
}

void TrackHead::resized() {
  const int right = getWidth() - kSide - 10;
  // A tall one has room between its rows.
  const int air = juce::jlimit(0, 14, (getHeight() - kLeast) / 6);
  arm_.setBounds(getWidth() - kSide - 2, 7, kKeyWidth, kKeyHeight);
  const bool narrow = getWidth() < kWide;
  const int key = narrow ? 21 : kKeyWidth, gap = narrow ? 6 : 10;
  mute_.setBounds(kPad, 32 + air, key, kKeyHeight);
  solo_.setBounds(mute_.getRight() + 3, 32 + air, key, kKeyHeight);
  pan_.setBounds(solo_.getRight() + gap, 34 + air, std::max(20, right - solo_.getRight() - gap), 16);
  level_.setBounds(kPad, 59 + 2 * air, right - kPad, 16);
  if (editor_ != nullptr) editor_->setBounds(nameBox());
}

bool TrackHead::hitTest(int x, int y) { return x < getWidth() - tape::kSlant * static_cast<float>(y) / static_cast<float>(std::max(1, getHeight())); }

void TrackHead::mouseDown(const juce::MouseEvent& e) {
  if (isSecondaryPress(e)) secondaryPress(e);
}

void TrackHead::mouseDoubleClick(const juce::MouseEvent& e) {
  if (nameBox().contains(e.getPosition())) rename();
}

void TrackHead::secondaryPress(const juce::MouseEvent& e) {
  if (onMenu) onMenu(*this, e.getEventRelativeTo(this).getPosition());
}

void TrackHead::keyboardContextMenu() {
  if (onMenu) onMenu(*this, {kPad, 26});
}

std::unique_ptr<juce::AccessibilityHandler> TrackHead::createAccessibilityHandler() { return a11y::groupHandler(*this); }

void TrackHead::rename() {
  editor_ = std::make_unique<juce::TextEditor>();
  editor_->setFont(Fonts::sans(12.5f, true));
  editor_->setText(name_, juce::dontSendNotification);
  editor_->setTitle("Track name");
  editor_->setInputRestrictions(60);
  editor_->setColour(juce::TextEditor::backgroundColourId, theme::kBlack);
  editor_->setColour(juce::TextEditor::outlineColourId, theme::kAmber.withAlpha(0.65f));
  editor_->setColour(juce::TextEditor::focusedOutlineColourId, theme::kAmber.withAlpha(0.65f));
  editor_->setBounds(nameBox());
  addAndMakeVisible(*editor_);
  editor_->grabKeyboardFocus();
  editor_->selectAll();
  repaint();
  const auto done = [this](bool keep) {
    const auto typed = editor_->getText().trim();
    // Posted: this comes from the editor itself.
    juce::MessageManager::callAsync([self = juce::Component::SafePointer<TrackHead>(this), keep, typed] {
      if (self == nullptr || self->editor_ == nullptr) return;
      self->editor_.reset();
      self->repaint();
      if (keep && typed.isNotEmpty() && typed != self->name_) self->set("Rename track", [&](resoniq::Track& t) { t.name = typed; });
    });
  };
  editor_->onReturnKey = [done] { done(true); };
  editor_->onFocusLost = [done] { done(true); };
  editor_->onEscapeKey = [done] { done(false); };
}

}  // namespace t3k::ui::track
