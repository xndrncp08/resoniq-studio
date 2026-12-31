#include "MacroStrip.h"

#include "MacroDeck.h"
#include "MacroTargets.h"
#include "WordKey.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/ParamControls.h"
#include "widgets/SecondaryPress.h"

namespace t3k::ui {

namespace {
constexpr int kCell = 56, kKnob = 40, kKeyWidth = 24, kKeyHeight = 17, kMost = 96;

Knob::Options macroKnob() {
  Knob::Options o;
  o.size = kKnob;
  o.thumb = Knob::Thumb::secondary;
  o.defaultValue = 0.0f;
  o.help = help::Key::macroKnob;
  return o;
}
}  // namespace

// A macro: its key, its knob and its name.
class MacroStrip::Cell : public juce::Component, public SecondaryPressTarget {
public:
  Cell(Services& services, int index)
      : services_(services),
        index_(index),
        key_(juce::String(index + 1), help::Key::macroLearn, Fonts::mono(11.0f)),
        knob_(services.backend, "macro" + juce::String(index + 1), macroKnob()) {
    key_.onClick = [this] { services_.macroLearn.arm(index_); };
    name_.setHelpText(help::text(help::Key::macroName));
    name_.onClick = [this] { toggleDeck(); };
    for (juce::Component* c : std::initializer_list<juce::Component*>{&key_, &knob_, &name_}) addAndMakeVisible(c);
    knob_.setExplicitFocusOrder(1);
    key_.setExplicitFocusOrder(2);
    name_.setExplicitFocusOrder(3);
  }

  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::groupHandler(*this); }

  void show(const ChainState& state) {
    const auto label = macro::label(state, index_);
    const auto number = "Macro " + juce::String(index_ + 1);
    const auto spoken = label == number ? number : number + ", " + label;
    a11y::makeGroup(*this, number);
    knob_.setTitle(spoken);
    key_.setTitle("Learn " + number.toLowerCase());
    name_.setTitle(spoken + " settings");
    name_.text = label;
    name_.used = !state.macros[static_cast<size_t>(index_)].assignments.empty();
    knob_.setAlpha(name_.used ? 1.0f : theme::kDisabledOpacity);
    name_.repaint();
  }
  void setArmed(bool armed) { key_.setLit(armed); }

  void toggleDeck() {
    if (deck_ != nullptr && deck_->isOpen()) return deck_->dismiss();
    auto* host = findParentComponentOfClass<OverlayHost>();
    if (host == nullptr) return;
    const auto at = host->overlayLayer().getLocalArea(this, getLocalBounds());
    deck_ = std::make_unique<MacroDeck>(services_, index_, juce::jmax(150, at.getY() - 16));
    // Over its knob, but never off the window.
    const int x = juce::jlimit(8, juce::jmax(8, host->overlayLayer().getWidth() - MacroDeck::kWidth - 8), at.getCentreX() - MacroDeck::kWidth / 2);
    deck_->open(*this, Popover::Align::left, 6, x - at.getX(), Popover::Placement::above);
  }
  void secondaryPress(const juce::MouseEvent&) override { toggleDeck(); }
  void keyboardContextMenu() override { toggleDeck(); }
  void mouseDown(const juce::MouseEvent& e) override {
    if (isSecondaryPress(e)) toggleDeck();
  }

  void resized() override {
    auto area = getLocalBounds().withTrimmedTop(8);
    key_.setBounds(area.removeFromTop(kKeyHeight).withSizeKeepingCentre(kKeyWidth, kKeyHeight));
    area.removeFromTop(3);
    knob_.setBounds(area.removeFromTop(kKnob).withSizeKeepingCentre(getWidth(), kKnob));
    name_.setBounds(area.removeFromTop(20));
  }

private:
  struct Name : Clickable {
    Name() { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    void paintButton(juce::Graphics& g, bool over, bool) override {
      paint::text(g, text, getLocalBounds().reduced(2, 0), Fonts::sans(12.0f), over ? theme::kWhite : used ? theme::kTitanium : theme::kSubtle,
                  juce::Justification::centred);
      if (hasKeyboardFocus(false)) paint::border(g, getLocalBounds().toFloat(), 3.0f, theme::kWhite);
    }
    juce::String text;
    bool used = false;
  };

  Services& services_;
  const int index_;
  WordKey key_;
  ParamKnob knob_;
  Name name_;
  std::unique_ptr<MacroDeck> deck_;
};

MacroStrip::MacroStrip(Services& services) : services_(services), morph_(services) {
  a11y::makeGroup(*this, "Macros");
  setOpaque(true);
  board_.setInterceptsMouseClicks(false, true);
  for (int i = 0; i < kNumMacros; ++i) {
    auto& cell = cells_[static_cast<size_t>(i)] = std::make_unique<Cell>(services, i);
    cell->setExplicitFocusOrder(i + 1);
    board_.addAndMakeVisible(*cell);
  }
  morph_.setExplicitFocusOrder(kNumMacros + 1);
  board_.addAndMakeVisible(morph_);
  scroller_.setViewedComponent(&board_, false);
  scroller_.setFocusMargin(12);
  addAndMakeVisible(scroller_);
  services_.chain.addListener(this);
  services_.macroLearn.addListener(this);
  chainChanged(services_.chain.state());
  macroLearnChanged();
}

MacroStrip::~MacroStrip() {
  services_.chain.removeListener(this);
  services_.macroLearn.cancel();  // its key goes with it, and what the toast asks for
  services_.macroLearn.removeListener(this);
}

void MacroStrip::chainChanged(const ChainState& state) {
  for (auto& cell : cells_) cell->show(state);
}

void MacroStrip::macroLearnChanged() {
  const int armed = services_.macroLearn.armed();
  for (int i = 0; i < kNumMacros; ++i) cells_[static_cast<size_t>(i)]->setArmed(i == armed);
  if (armed >= 0) services_.toast.pin("Move a control for macro " + juce::String(armed + 1));
  else if (asking_) services_.toast.clear();
  asking_ = armed >= 0;
}

void MacroStrip::macroLearned(int index, bool held) {
  const auto& taken = services_.chain.state().macros[static_cast<size_t>(index)].assignments;
  const auto number = "Macro " + juce::String(index + 1);
  if (!held || taken.empty()) return services_.toast.show(number + " is full");
  for (const auto& target : macro::targets(services_))
    if (target.blockId == taken.back().blockId && target.id == taken.back().target)
      return services_.toast.show(target.name + " on " + number.toLowerCase() + ": " + target.reading(taken.back().min) + " to " +
                                  target.reading(taken.back().max));
}

void MacroStrip::paint(juce::Graphics& g) {
  // The console's metal, a shade lower than the console itself.
  const auto box = getLocalBounds().toFloat();
  g.setGradientFill(juce::ColourGradient::vertical(theme::kSurface.brighter(0.04f), 0, theme::kSurface.darker(0.12f), box.getBottom()));
  g.fillRect(box);
  paint::hairlineH(g, 0, box.getRight(), 0, theme::kBlack);
  paint::hairlineH(g, 0, box.getRight(), 1, theme::kWhite.withAlpha(0.10f));
}

void MacroStrip::resized() {
  scroller_.setBounds(getLocalBounds());
  // The macros spread, but not so far that they stop reading as a row.
  const int least = kNumMacros * kCell + MorphBay::kWidth + 16, width = juce::jmax(least, getWidth());
  const int bay = juce::jlimit(MorphBay::kWidth, 380, MorphBay::kWidth + (width - least) / 3);
  const int cell = juce::jmin(kMost, (width - bay - 16) / kNumMacros);
  // In a very wide window the lot keeps to the middle, as the console does.
  const int used = juce::jmin(width, cell * kNumMacros + bay + 96), left = (width - used) / 2;
  board_.setSize(width, getHeight());
  int x = left + (used - bay - 16 - cell * kNumMacros) / 2 + 8;
  for (auto& c : cells_) {
    c->setBounds(x, 0, cell, getHeight());
    x += cell;
  }
  morph_.setBounds(left + used - bay, 0, bay, getHeight());
}

}  // namespace t3k::ui
