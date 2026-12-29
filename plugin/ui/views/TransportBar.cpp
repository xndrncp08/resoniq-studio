#include "TransportBar.h"

#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "widgets/Accessible.h"
#include "widgets/Clickable.h"
#include "widgets/TextField.h"

namespace t3k::ui {

namespace {
constexpr int kGap = 4, kGroupGap = 10, kKeyWidth = 30;
constexpr int kPositionWidth = 78, kTempoWidth = 58, kPracticeWidth = 104;
constexpr float kPixelsPerBpm = 3.0f;

juce::Path triangle(juce::Rectangle<float> b) {
  juce::Path p;
  p.addTriangle(b.getTopLeft(), b.getBottomLeft(), {b.getRight(), b.getCentreY()});
  return p;
}
}  // namespace

// One key, with a glyph of its own: they are drawn, so that they stay in the
// middle and sharp at every zoom.
class TransportBar::Key : public Clickable {
public:
  enum class Glyph { start, play, record, loop, click, practice };

  Key(Glyph glyph, const juce::String& name, help::Key hint, int width = kKeyWidth) : glyph_(glyph) {
    setTitle(name);
    setHelpText(help::text(hint));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setToggleable(glyph != Glyph::start);
    setSize(width, kHeight);
  }

  void setLit(bool lit, bool warm = false) {
    if (lit == getToggleState() && warm == waiting_) return;
    waiting_ = warm;
    setToggleState(lit, juce::dontSendNotification);
    repaint();
  }

  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const bool on = getToggleState(), hot = glyph_ == Glyph::record && (on || waiting_);
    paint::key(g, getLocalBounds().toFloat(), {over, down, on && glyph_ != Glyph::record});
    const auto box = getLocalBounds().toFloat().withSizeKeepingCentre(11.0f, 11.0f).translated(0.0f, down ? 0.5f : -0.5f);
    const auto ink = on ? theme::kAmber : over ? theme::kWhite : theme::kTitanium;
    g.setColour(ink);
    switch (glyph_) {
      case Glyph::start: {
        g.fillRect(box.withWidth(2.0f));
        auto arrow = triangle(box.withTrimmedLeft(2.5f));
        arrow.applyTransform(juce::AffineTransform::scale(-1.0f, 1.0f, box.withTrimmedLeft(2.5f).getCentreX(), box.getCentreY()));
        g.fillPath(arrow);
        break;
      }
      case Glyph::play:
        if (on) g.fillRoundedRectangle(box.reduced(1.0f), 1.0f);
        else g.fillPath(triangle(box.withTrimmedLeft(1.0f)));
        break;
      case Glyph::record:
        if (hot) {
          g.setColour(theme::kAlert.withAlpha(0.25f));
          g.fillEllipse(box.expanded(3.0f));
        }
        g.setColour(hot ? theme::kAlert : theme::kAlert.withAlpha(over ? 0.95f : 0.7f));
        g.fillEllipse(box);
        break;
      case Glyph::loop: {
        juce::Path p;
        const auto r = box.reduced(0.0f, 1.5f);
        p.addRoundedRectangle(r, r.getHeight() / 2);
        g.strokePath(p, juce::PathStrokeType(1.5f));
        juce::Path tip;
        tip.addTriangle(r.getCentreX() - 1.5f, r.getY() - 2.8f, r.getCentreX() - 1.5f, r.getY() + 2.8f, r.getCentreX() + 2.8f, r.getY());
        g.fillPath(tip);
        break;
      }
      case Glyph::click: {
        juce::Path body;
        body.startNewSubPath(box.getX() + 1.0f, box.getBottom());
        body.lineTo(box.getX() + 3.6f, box.getY());
        body.lineTo(box.getRight() - 3.6f, box.getY());
        body.lineTo(box.getRight() - 1.0f, box.getBottom());
        body.closeSubPath();
        g.strokePath(body, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved));
        g.drawLine(box.getCentreX(), box.getBottom() - 2.5f, box.getRight() - 0.5f, box.getY() + 1.0f, 1.4f);
        break;
      }
      case Glyph::practice: {
        const auto words = getLocalBounds().withTrimmedLeft(10).withTrimmedRight(20).translated(0, down ? 1 : 0);
        paint::text(g, "PRACTICE", words, Fonts::panel(9.0f), ink);
        juce::Path arrow;
        const float x = static_cast<float>(getWidth()) - 14.0f, y = box.getCentreY(), rise = on ? -2.0f : 2.0f;
        arrow.startNewSubPath(x - 3.5f, y + rise);
        arrow.lineTo(x, y - rise);
        arrow.lineTo(x + 3.5f, y + rise);
        g.strokePath(arrow, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        break;
      }
    }
  }

private:
  const Glyph glyph_;
  bool waiting_ = false;
};

// Where the play head is, on a dark display; a click changes its unit.
class TransportBar::Position : public Clickable {
public:
  explicit Position(Studio& studio) : studio_(studio) {
    setTitle("Position");
    setHelpText(help::text(help::Key::transportPosition));
    setSize(kPositionWidth, kHeight);
    onClick = [this] {
      bars_ = !bars_;
      sync();
    };
    sync();
  }
  void sync() {
    const auto now = studio_.positionText(bars_);
    if (now == text_) return;
    text_ = now;
    setDescription(text_);
    repaint();
  }
  void paintButton(juce::Graphics& g, bool over, bool) override {
    paint::well(g, getLocalBounds().toFloat());
    paint::text(g, text_, getLocalBounds(), Fonts::mono(11.5f),
                studio_.isPlaying() ? theme::kAmber : over ? theme::kWhite : theme::kTitanium, juce::Justification::centred);
  }

private:
  Studio& studio_;
  bool bars_ = true;
  juce::String text_;
};

// Beats a minute: dragged, stepped with the arrows, or typed after a double click.
class TransportBar::TempoField : public juce::Component {
public:
  explicit TempoField(Studio& studio) : studio_(studio) {
    setTitle("Tempo");
    setHelpText(help::text(help::Key::transportTempo));
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    setSize(kTempoWidth, kHeight);
  }
  void sync() {
    const auto now = juce::String(studio_.tempo().bpm, 1).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
    if (now == text_) return;
    text_ = now;
    repaint();
  }
  void paint(juce::Graphics& g) override {
    auto area = getLocalBounds();
    paint::well(g, area.toFloat());
    if (hasKeyboardFocus(false)) paint::border(g, area.toFloat(), theme::kKeyCorner, theme::kAmber.withAlpha(0.65f));
    area.reduce(7, 0);
    paint::text(g, "BPM", area, Fonts::panel(7.0f), theme::kSubtle, juce::Justification::centredRight);
    paint::text(g, text_, area.withTrimmedRight(20), Fonts::mono(11.5f), theme::kTitanium, juce::Justification::centredLeft);
  }
  void mouseDown(const juce::MouseEvent&) override {
    from_ = studio_.tempo().bpm;
    gesture_ = juce::Uuid().toString();
  }
  void mouseDrag(const juce::MouseEvent& e) override {
    const double step = e.mods.isShiftDown() ? 0.1 : 1.0;
    set(std::round((from_ - e.getDistanceFromDragStartY() / kPixelsPerBpm * step) / step) * step, gesture_);
  }
  void mouseDoubleClick(const juce::MouseEvent&) override { type(); }
  bool keyPressed(const juce::KeyPress& key) override {
    const double step = key.getModifiers().isShiftDown() ? 0.1 : 1.0;
    if (key.isKeyCode(juce::KeyPress::upKey)) set(studio_.tempo().bpm + step, {});
    else if (key.isKeyCode(juce::KeyPress::downKey)) set(studio_.tempo().bpm - step, {});
    else if (key.isKeyCode(juce::KeyPress::returnKey)) type();
    else return false;
    return true;
  }
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
    a11y::Spec spec;
    spec.role = juce::AccessibilityRole::slider;
    spec.title = a11y::fixed("Tempo");
    spec.value = [this] { return text_ + " beats per minute"; };
    spec.help = [this] { return getHelpText(); };
    return a11y::handler(*this, std::move(spec));
  }

private:
  void set(double bpm, const juce::String& gesture) {
    auto tempo = studio_.tempo();
    if (bpm == tempo.bpm) return;
    tempo.bpm = bpm;
    studio_.setTempo(tempo, gesture);
  }
  void type() {
    editor_ = std::make_unique<juce::TextEditor>();
    editor_->setBounds(getLocalBounds());
    editor_->setFont(Fonts::mono(11.5f));
    editor_->setInputRestrictions(6, "0123456789.");
    editor_->setText(text_, juce::dontSendNotification);
    editor_->setTitle("Tempo");
    editor_->setColour(juce::TextEditor::backgroundColourId, theme::kBlack);
    editor_->setColour(juce::TextEditor::outlineColourId, theme::kAmber.withAlpha(0.65f));
    editor_->setColour(juce::TextEditor::focusedOutlineColourId, theme::kAmber.withAlpha(0.65f));
    addAndMakeVisible(*editor_);
    editor_->grabKeyboardFocus();
    editor_->selectAll();
    const auto done = [this](bool keep) {
      const auto typed = editor_->getText().getDoubleValue();
      // Posted: this comes from the editor itself.
      juce::MessageManager::callAsync([self = juce::Component::SafePointer<TempoField>(this), keep, typed] {
        if (self == nullptr || self->editor_ == nullptr) return;
        self->editor_.reset();
        if (keep && typed > 0.0) self->set(typed, {});
      });
    };
    editor_->onReturnKey = [done] { done(true); };
    editor_->onFocusLost = [done] { done(true); };
    editor_->onEscapeKey = [done] { done(false); };
  }

  Studio& studio_;
  juce::String text_, gesture_;
  double from_ = 0.0;
  std::unique_ptr<juce::TextEditor> editor_;
};

TransportBar::TransportBar(Services& services) : AccessibleGroup("Transport"), services_(services) {
  auto& studio = services_.studio;
  using Glyph = Key::Glyph;
  start_ = std::make_unique<Key>(Glyph::start, "Return to start", help::Key::transportStart);
  start_->onClick = [&studio] { studio.toStart(); };
  play_ = std::make_unique<Key>(Glyph::play, "Play", help::Key::transportPlay);
  play_->onClick = [&studio] { studio.togglePlay(); };
  record_ = std::make_unique<Key>(Glyph::record, "Record", help::Key::transportRecord);
  record_->onClick = [&studio] { studio.toggleRecord(); };
  loop_ = std::make_unique<Key>(Glyph::loop, "Loop", help::Key::transportLoop);
  loop_->onClick = [&studio] { studio.toggleLoop(); };
  click_ = std::make_unique<Key>(Glyph::click, "Metronome", help::Key::transportClick);
  click_->onClick = [&studio] { studio.workstation().metronome.setOn(!studio.workstation().metronome.isOn()); };
  practice_ = std::make_unique<Key>(Glyph::practice, "Practice", help::Key::practiceTray, kPracticeWidth);
  practice_->onClick = [this] { services_.panels.toggle(Panels::Id::tray); };
  position_ = std::make_unique<Position>(studio);
  tempo_ = std::make_unique<TempoField>(studio);
  for (auto* c : std::initializer_list<juce::Component*>{start_.get(), play_.get(), record_.get(), loop_.get(), position_.get(),
                                                         tempo_.get(), click_.get(), practice_.get()})
    addAndMakeVisible(c);
  studio.addListener(this);
  services_.panels.addListener(this);
  studioChanged();
}

TransportBar::~TransportBar() {
  services_.panels.removeListener(this);
  services_.studio.removeListener(this);
}

void TransportBar::studioChanged() {
  auto& studio = services_.studio;
  play_->setLit(studio.isPlaying() || studio.isStarting());
  record_->setLit(studio.isRecording());
  loop_->setLit(studio.workstation().loop().on);
  click_->setLit(studio.workstation().metronome.isOn());
  practice_->setLit(services_.panels.isOpen(Panels::Id::tray));
  position_->sync();
  position_->repaint();
  tempo_->sync();
}

void TransportBar::playHeadMoved() { position_->sync(); }

void TransportBar::fit(int width) {
  const int whole = 4 * kKeyWidth + 5 * kGap + kPositionWidth + kTempoWidth + kKeyWidth + 2 * kGroupGap + kPracticeWidth;
  const bool all = whole <= width;
  start_->setVisible(all);
  loop_->setVisible(all);
  setSize(all ? whole : whole - 2 * (kKeyWidth + kGap), kHeight);
}

void TransportBar::resized() {
  int x = 0;
  const auto place = [&](juce::Component& c, int gap) {
    if (!c.isVisible()) return;
    c.setTopLeftPosition(x, 0);
    x = c.getRight() + gap;
  };
  place(*start_, kGap);
  place(*play_, kGap);
  place(*record_, kGap);
  place(*loop_, kGap);
  x += kGroupGap - kGap;
  place(*position_, kGap);
  place(*tempo_, kGap);
  place(*click_, kGroupGap);
  place(*practice_, 0);
}

}  // namespace t3k::ui
