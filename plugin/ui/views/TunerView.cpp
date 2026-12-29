#include "TunerView.h"

#include <utility>

#include "TunerTape.h"
#include "core/Fonts.h"
#include "core/Pitch.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "core/Help.h"
#include "widgets/Accessible.h"

namespace t3k::ui {

namespace {
constexpr float kAccidentalShare = 0.42f;  // of the letter's size
constexpr int kTapeMost = 980;

juce::String wordsFor(const TunerFeed::State& s) {
  if (!s.hasSignal) return "Play one note";
  return tuner::inTune(s) ? "In tune" : s.cents < 0 ? "Tune up" : "Tune down";
}
juce::String signedCents(const TunerFeed::State& s) {
  const int cents = juce::roundToInt(s.cents);
  return (cents > 0 ? "+" : "") + juce::String(cents) + " cents";
}
}  // namespace

TunerView::TunerView(Services& services)
    : backend_(services.backend),
      prefs_(services.prefs),
      feed_(services.backend, services.clock) {
  setOpaque(true);
  // A Tab stop for screen readers; a click never focuses it, so the host's
  // keys keep working. No help text: the hint bar shows nothing here.
  setWantsKeyboardFocus(true);
  setMouseClickGrabsKeyboardFocus(false);
  setTitle("Tuner reading");
  close_.setName("Close tuner");
  close_.onClick = [this] {
    if (onClose) onClose();
  };
  addAndMakeVisible(close_);
  mute_.onClick = [this] {
    setMuted(!muted_);
    prefs_.setBool(UiPrefs::kTunerMuted, muted_);
  };
  addAndMakeVisible(mute_);
  setMuted(prefs_.getBool(UiPrefs::kTunerMuted, false));
  feed_.onChange = [this] { feedChanged(); };
  feedChanged();
}

TunerView::~TunerView() = default;

void TunerView::setMuted(bool muted) {
  muted_ = muted;
  backend_.setTunerMuted(muted);
  mute_.setIcon(muted ? Icon::VolumeX : Icon::Volume2);
  mute_.setName(muted ? "Unmute output" : "Mute output");
}

void TunerView::feedChanged() {
  const auto& s = feed_.state();
  if (hasKeyboardFocus(false) && s.hasSignal && !announcedSignal_) {
    announcedSignal_ = true;
    a11y::valueChanged(*this);
    help::announce(accessibleReading());
  }
  repaint(tape_);
  const auto note = s.note + (!s.hasSignal ? "-" : tuner::inTune(s) ? "=" : "");
  if (std::exchange(shownNote_, note) != note) repaint(note_);
  const auto words = s.hasSignal ? wordsFor(s) + signedCents(s) + juce::String(s.frequency, 1) : juce::String();
  if (std::exchange(shownWords_, words) != words) repaint(words_);
}

void TunerView::resized() {
  auto area = getLocalBounds();
  close_.setBounds(area.getRight() - kCloseRight - kCloseBox, area.getY() + kCloseTop, kCloseBox, kCloseBox);
  mute_.setBounds(close_.getX() - kMuteGap - kCloseBox, close_.getY(), kCloseBox, kCloseBox);

  // Note, tape and words in the middle, sharing the height there is.
  const int height = juce::jmin(area.getHeight() - 24, 460);
  area = area.withSizeKeepingCentre(juce::jmin(area.getWidth() - 48, kTapeMost), height);
  words_ = area.removeFromBottom(juce::jmax(24, height / 8));
  tape_ = area.removeFromBottom(juce::jmax(44, height * 3 / 10));
  note_ = area.withTrimmedBottom(juce::jmin(18, height / 20));
}

void TunerView::paint(juce::Graphics& g) {
  const auto box = getLocalBounds().toFloat();
  g.setGradientFill(juce::ColourGradient(theme::kSurfaceRaised, box.getCentreX(), box.getHeight() * 0.42f, theme::kBlack,
                                         box.getCentreX() + box.getWidth() * 0.55f, box.getHeight() * 0.42f, true));
  g.fillRect(box);
  const auto& s = feed_.state();
  tuner::drawTape(g, tape_.toFloat(), s);

  // The letter, its accidental hung off it so that the letter stays centred.
  const float px = static_cast<float>(note_.getHeight()) * 0.92f;
  const auto colour = !s.hasSignal ? theme::kGray.withAlpha(0.35f) : tuner::inTune(s) ? theme::kInTune : theme::kWhite;
  const auto letterFont = Fonts::panel(px);
  const auto letter = s.note.isEmpty() ? juce::String::fromUTF8("\xe2\x80\x93") : s.note.substring(0, 1);
  g.setColour(colour);
  g.setFont(letterFont);
  g.drawText(letter, note_, juce::Justification::centred, false);
  if (s.note.length() > 1) {
    const float small = px * kAccidentalShare;
    g.setFont(Fonts::sans(small, true));
    g.drawText(s.note.substring(1), juce::Rectangle<float>(static_cast<float>(note_.getCentreX()) + Fonts::width(letterFont, letter) / 2 + px * 0.04f,
                                                          static_cast<float>(note_.getY()), small * 1.2f, small * 1.2f),
               juce::Justification::centredLeft, false);
  }

  paint::text(g, wordsFor(s).toUpperCase(), words_, Fonts::panel(12.0f), tuner::colourOf(s), juce::Justification::centred);
  if (!s.hasSignal) return;
  const auto figures = words_.withSizeKeepingCentre(juce::jmin(words_.getWidth(), 460), words_.getHeight());
  paint::text(g, signedCents(s), figures, Fonts::mono(13.0f), theme::kMuted, juce::Justification::centredLeft);
  paint::text(g, juce::String(s.frequency, 1) + " Hz", figures, Fonts::mono(13.0f), theme::kMuted, juce::Justification::centredRight);
}

juce::String TunerView::accessibleReading() const {
  const auto& s = feed_.state();
  if (!s.hasSignal) return "No signal. Play one note.";
  const auto note = pitch::fromFrequency(s.frequency);
  const int cents = juce::roundToInt(std::abs(s.cents));
  const auto direction = std::abs(s.cents) <= pitch::kInTuneCents ? juce::String("in tune")
      : juce::String(cents) + (s.cents < 0 ? " cents flat, tune up" : " cents sharp, tune down");
  return s.note.replace(juce::String::fromUTF8("\xe2\x99\xaf"), " sharp") + " " + juce::String(note.octave)
      + ", " + juce::String(s.frequency, 1) + " hertz, " + direction;
}
void TunerView::focusGained(FocusChangeType) {
  if (!announcedSignal_) {
    help::announce(accessibleReading());
    announcedSignal_ = feed_.state().hasSignal;
  }
}
bool TunerView::keyPressed(const juce::KeyPress& key) {
  if (key == juce::KeyPress::escapeKey) { if (onClose) onClose(); return true; }
  if (key == juce::KeyPress::returnKey || key.getTextCharacter() == 'r' || key.getTextCharacter() == 'R') {
    help::announce(accessibleReading()); return true;
  }
  return false;
}
std::unique_ptr<juce::AccessibilityHandler> TunerView::createAccessibilityHandler() {
  a11y::Spec spec;
  spec.role = juce::AccessibilityRole::staticText;
  spec.value = [this] { return accessibleReading(); };
  // Spoken only: the keys.
  spec.help = a11y::fixed("Play one note. Enter or R repeats the reading. Escape closes the tuner.");
  return a11y::handler(*this, std::move(spec));
}

}  // namespace t3k::ui
