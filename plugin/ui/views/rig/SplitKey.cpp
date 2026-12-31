#include "SplitKey.h"

#include <cmath>

#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/LampTabs.h"
#include "widgets/Slide.h"

namespace t3k::ui {

const KnobScale& crossoverHz() {
  static const auto to = [](double n) { return kMinCrossoverHz * std::pow(static_cast<double>(kMaxCrossoverHz) / kMinCrossoverHz, juce::jlimit(0.0, 1.0, n)); };
  static const KnobScale s{
      to,
      [](double hz) {
        return std::log(juce::jlimit<double>(kMinCrossoverHz, kMaxCrossoverHz, hz) / kMinCrossoverHz) / std::log(static_cast<double>(kMaxCrossoverHz) / kMinCrossoverHz);
      },
      [](double n) {
        const double hz = to(n);
        return hz < 1000.0 ? juce::String(juce::roundToInt(hz)) + " Hz" : labels::toFixed(hz / 1000.0, hz < 10000.0 ? 2 : 1) + " kHz";
      },
      [](double n) { return juce::String(juce::roundToInt(to(n))); }};
  return s;
}

// The choice, and the two bands with the seam between them.
class SplitKey::Deck : public Popover {
public:
  explicit Deck(SplitKey& key)
      : key_(key),
        tabs_("Branch", {{false, "Full", help::Key::branchFull}, {true, "Split", help::Key::branchSplit}}),
        slide_({"Crossover", &crossoverHz(), static_cast<float>(crossoverHz().fromDisplay(500)), help::Key::branchCrossover, 0.0f}) {
    setTitle("Branch");
    tabs_.onSelect = [this](bool split) {
      // The chain hears back at once, and the bench under this is laid out again.
      juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Deck>(this), split] {
        if (safe != nullptr) safe->key_.chain_.setBranchSplit(split);
      });
    };
    slide_.onChange = [this](float v) {
      key_.move(crossoverHz().toDisplay(static_cast<double>(v)));
      repaint();
    };
    addAndMakeVisible(tabs_);
    addAndMakeVisible(slide_);
    setSize(280, 186);
    show();
  }

  void show() {
    tabs_.show(key_.branch_.split);
    slide_.setValue(static_cast<float>(crossoverHz().fromDisplay(key_.branch_.crossoverHz)));
    slide_.setEnabled(key_.branch_.split);
    slide_.setAlpha(key_.branch_.split ? 1.0f : theme::kDisabledOpacity);
    repaint();
  }

  void resized() override {
    tabs_.setTopLeftPosition(5, 6);
    slide_.setBounds(getLocalBounds().withTrimmedTop(getHeight() - 36).reduced(14, 6));
  }

  // The picture moves the seam too.
  void mouseDown(const juce::MouseEvent& e) override { pass(e, &Slide::mouseDown); }
  void mouseDrag(const juce::MouseEvent& e) override { pass(e, &Slide::mouseDrag); }
  void mouseUp(const juce::MouseEvent& e) override { pass(e, &Slide::mouseUp); }

  void paint(juce::Graphics& g) override {
    const auto box = getLocalBounds().toFloat();
    paint::fill(g, box, theme::kPanelCorner, theme::kPanelBg);
    paint::border(g, box, theme::kPanelCorner, theme::kBorder);
    const bool split = key_.branch_.split;
    const auto reading = split ? crossoverHz().format(crossoverHz().fromDisplay(key_.branch_.crossoverHz)) : juce::String();
    paint::text(g, reading, {getWidth() - 110, 6, 94, 36}, Fonts::mono(13.0f), theme::kWhite, juce::Justification::centredRight);

    const auto graph = plot();
    paint::well(g, graph);
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(graph.reduced(1).toNearestInt());
    const auto curve = [&](bool low) {
      juce::Path path;
      for (int i = 0; i <= 60; ++i) {
        const double n = i / 60.0, hz = crossoverHz().toDisplay(n);
        // 24 dB an octave, as the engine's.
        const double r = std::pow(hz / key_.branch_.crossoverHz, low ? 4.0 : -4.0);
        const double db = split ? juce::jmax(-60.0, -20.0 * std::log10(1.0 + r)) : 0.0;
        const auto x = graph.getX() + graph.getWidth() * static_cast<float>(n);
        const auto y = juce::jmap(static_cast<float>(db), 0.0f, -36.0f, graph.getY() + 20.0f, graph.getBottom());
        if (i == 0) path.startNewSubPath(x, y);
        else path.lineTo(x, y);
      }
      return path;
    };
    for (const bool low : {true, false}) {
      if (!split && !low) break;
      auto path = curve(low);
      g.setColour(theme::kTitanium);
      g.strokePath(path, juce::PathStrokeType(1.5f));
      path.lineTo(graph.getRight(), graph.getBottom());
      path.lineTo(graph.getX(), graph.getBottom());
      path.closeSubPath();
      g.setColour(theme::kTitanium.withAlpha(low ? 0.16f : 0.08f));
      g.fillPath(path);
    }
    if (!split) {
      paint::text(g, "LEFT AND RIGHT", graph.toNearestInt().withTrimmedTop(24), Fonts::panel(9.5f), theme::kMuted, juce::Justification::centred);
      return;
    }
    const float x = graph.getX() + graph.getWidth() * static_cast<float>(crossoverHz().fromDisplay(key_.branch_.crossoverHz));
    g.setColour(theme::kAmber);
    g.fillRect(x - 0.5f, graph.getY(), 1.0f, graph.getHeight());
    // Each name in its band, while the band has the room.
    const auto name = [&](const char* text, juce::Rectangle<float> band) {
      if (band.getWidth() > 44.0f)
        paint::text(g, text, band.withTrimmedTop(24.0f).toNearestInt(), Fonts::panel(9.5f), theme::kWhite.withAlpha(0.8f), juce::Justification::centred);
    };
    name(band_[0], graph.withRight(x));
    name(band_[1], graph.withLeft(x));
  }

private:
  juce::Rectangle<float> plot() const { return {20.0f, 46.0f, static_cast<float>(getWidth()) - 40.0f, static_cast<float>(getHeight()) - 46.0f - 40.0f}; }
  void pass(const juce::MouseEvent& e, void (Slide::*to)(const juce::MouseEvent&)) {
    if (slide_.isEnabled() && plot().contains(e.mouseDownPosition)) (slide_.*to)(e.getEventRelativeTo(&slide_));
  }

  static constexpr const char* band_[2] = {"LEFT", "RIGHT"};
  SplitKey& key_;
  LampTabs<bool> tabs_;
  Slide slide_;
};

SplitKey::SplitKey(ChainStore& chain) : chain_(chain) {
  setSize(kWidth, kHeight);
  setTitle("Branch");
  setHelpText(help::text(help::Key::branchKey));
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
  setWantsKeyboardFocus(true);
  setMouseClickGrabsKeyboardFocus(false);
  onClick = [this] { openDeck(); };
  describe();
}

SplitKey::~SplitKey() = default;

void SplitKey::setBranch(const std::optional<ChainBranch>& branch) {
  if (!branch) {
    if (deck_ != nullptr && deck_->isOpen()) deck_->close();
    return;
  }
  if (dragged_) return;  // ahead of the engine until it is let go
  branch_ = *branch;
  describe();
  if (deck_ != nullptr) deck_->show();
  repaint();
}

void SplitKey::describe() {
  setDescription(branch_.split ? "Split at " + crossoverHz().format(crossoverHz().fromDisplay(branch_.crossoverHz)) + ": lows left, highs right"
                               : juce::String("Full: both chains hear everything"));
}

void SplitKey::openDeck() {
  if (deck_ == nullptr) deck_ = std::make_unique<Deck>(*this);
  if (deck_->isOpen()) return deck_->dismiss();
  deck_->show();
  deck_->open(*this, Popover::Align::left, 8, -(deck_->getWidth() - getWidth()) / 2);
}

void SplitKey::move(double hz) {
  branch_.crossoverHz = juce::jlimit<double>(kMinCrossoverHz, kMaxCrossoverHz, hz);
  chain_.setBranchCrossover(branch_.crossoverHz);
  describe();
  repaint();
}

bool SplitKey::keyPressed(const juce::KeyPress& key) {
  using KP = juce::KeyPress;
  const bool up = key.isKeyCode(KP::rightKey) || key.isKeyCode(KP::upKey), down = key.isKeyCode(KP::leftKey) || key.isKeyCode(KP::downKey);
  if (branch_.split && (up || down)) {
    const double step = key.getModifiers().isShiftDown() ? 0.0025 : 0.02;
    move(crossoverHz().toDisplay(crossoverHz().fromDisplay(branch_.crossoverHz) + (up ? step : -step)));
    help::announce(crossoverHz().format(crossoverHz().fromDisplay(branch_.crossoverHz)));
    return true;
  }
  return Clickable::keyPressed(key);
}

void SplitKey::mouseDown(const juce::MouseEvent& e) {
  dragged_ = false;
  from_ = static_cast<float>(crossoverHz().fromDisplay(branch_.crossoverHz));
  Clickable::mouseDown(e);
}

void SplitKey::mouseDrag(const juce::MouseEvent& e) {
  if (!branch_.split) return Clickable::mouseDrag(e);
  if (!dragged_ && std::abs(e.getDistanceFromDragStartX()) < 4) return;
  dragged_ = true;
  // Its whole range over a comfortable reach, finer with Shift.
  move(crossoverHz().toDisplay(static_cast<double>(from_ + static_cast<float>(e.getDistanceFromDragStartX()) / (e.mods.isShiftDown() ? 1600.0f : 260.0f))));
}

void SplitKey::mouseUp(const juce::MouseEvent& e) {
  if (!dragged_) return Clickable::mouseUp(e);
  dragged_ = false;
  setState(buttonNormal);  // a drag is no click
}

void SplitKey::paintButton(juce::Graphics& g, bool over, bool down) {
  const auto box = getLocalBounds().toFloat();
  g.setColour(theme::kBlack.withAlpha(0.55f));  // it stands proud of the cable
  g.fillRoundedRectangle(box.translated(0, 2.0f), 5.0f);
  paint::key(g, box, {over || dragged_, down && !dragged_, branch_.split});
  if (branch_.split)
    paint::text(g, crossoverHz().format(crossoverHz().fromDisplay(branch_.crossoverHz)), getLocalBounds(), Fonts::mono(11.0f), theme::kAmber, juce::Justification::centred);
  else
    paint::text(g, "FULL", getLocalBounds(), Fonts::panel(9.5f), theme::kWhite, juce::Justification::centred);
  if (hasKeyboardFocus(false)) paint::border(g, box, theme::kKeyCorner, theme::kWhite);
}

}  // namespace t3k::ui
