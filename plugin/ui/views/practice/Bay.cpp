#include "Bay.h"

#include "widgets/Accessible.h"
#include "widgets/DragScroller.h"
#include "widgets/SecondaryPress.h"

namespace t3k::ui::practice {

const KnobScale& loudness() {
  static const KnobScale scale = [] {
    KnobScale s;
    s.toDisplay = [](double n) { return n <= 0.0 ? -60.0 : std::max(-60.0, 20.0 * std::log10(2.0 * n * n)); };
    s.fromDisplay = [](double dB) { return dB <= -60.0 ? 0.0 : std::sqrt(std::pow(10.0, dB / 20.0) / 2.0); };
    s.format = [to = s.toDisplay](double n) { return n <= 0.0 ? juce::String("Off") : labels::toFixed(to(n), 1) + " dB"; };
    s.editText = [to = s.toDisplay](double n) { return labels::toFixed(to(n), 1); };
    return s;
  }();
  return scale;
}

std::unique_ptr<Knob> knob(const char* label, help::Key hint, const KnobScale& scale, float defaultTravel, Knob::Variant variant) {
  Knob::Options o;
  o.label = label;
  o.size = theme::kKnobSizeSecondary;
  o.thumb = Knob::Thumb::secondary;
  o.variant = variant;
  o.scale = &scale;
  o.defaultValue = defaultTravel;
  o.help = hint;
  auto made = std::make_unique<Knob>(std::move(o));
  made->setSize(56, Knob::heightFor(theme::kKnobSizeSecondary));
  return made;
}

juce::String clockTime(double seconds) {
  const int whole = static_cast<int>(std::max(0.0, seconds));
  return juce::String(whole / 60) + ":" + juce::String(whole % 60).paddedLeft('0', 2);
}

// --- Key -----------------------------------------------------------------------

Key::Key(const juce::String& name, help::Key hint, Face face) : face_(std::move(face)) {
  setTitle(name);
  setHelpText(help::text(hint));
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
  setSize(30, kKeyHeight);
}

void Key::setLit(bool lit) {
  if (isToggleable() && lit == getToggleState()) return;
  setToggleable(true);
  setToggleState(lit, juce::dontSendNotification);
  repaint();
}

void Key::setFace(Face face) {
  face_ = std::move(face);
  repaint();
}

void Key::mouseDown(const juce::MouseEvent& e) {
  if (onMenu && isSecondaryPress(e)) onMenu();
  else Clickable::mouseDown(e);
}

void Key::paintButton(juce::Graphics& g, bool over, bool down) {
  const bool lit = getToggleState();
  over = over && isEnabled();
  paint::key(g, getLocalBounds().toFloat(), {over, down, lit});
  if (hasKeyboardFocus(false)) paint::border(g, getLocalBounds().toFloat(), theme::kKeyCorner, theme::kAmber.withAlpha(0.65f));
  const auto ink = !isEnabled() ? theme::kTitanium.withAlpha(0.28f) : lit ? theme::kAmber : over ? theme::kWhite : theme::kTitanium;
  face_(g, getLocalBounds().toFloat().translated(0.0f, down ? 0.5f : -0.5f), ink);
}

Key::Face Key::icon(Icon icon, float size) {
  return [icon, size](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
    Icons::draw(g, icon, box.withSizeKeepingCentre(size, size), ink);
  };
}

Key::Face Key::words(const juce::String& text) {
  return [text](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
    paint::capText(g, text, box.reduced(6.0f, 0.0f), Fonts::sans(12.0f), 12.0f, ink);
  };
}

Key::Face Key::lettering(const juce::String& text) {
  return [text](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
    paint::capText(g, text.toUpperCase(), box, Fonts::panel(8.5f), 8.5f, ink);
  };
}

Key::Face Key::labelled(Face glyph, const juce::String& word, const juce::String& longest) {
  return [glyph = std::move(glyph), word, longest](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
    const auto font = Fonts::sans(12.0f);
    if (box.getWidth() < 30.0f + Fonts::width(font, longest)) {
      glyph(g, box, ink);
      return;
    }
    box = box.withTrimmedLeft((box.getWidth() - 26.0f - Fonts::width(font, word)) / 2.0f);
    glyph(g, box.removeFromLeft(18.0f), ink);
    paint::capText(g, word, box.withTrimmedLeft(6.0f), font, 12.0f, ink, juce::Justification::left);
  };
}

// --- KeyGrid -------------------------------------------------------------------

class KeyGrid::Cell : public Clickable {
public:
  Cell(Item item, std::function<void()> chosen) : item_(std::move(item)) {
    setTitle(item_.label + (item_.detail.isEmpty() ? juce::String() : ", " + item_.detail) + (item_.marked ? ", changed" : ""));
    setHelpText(help::text(item_.help));
    setEnabled(item_.enabled);
    if (item_.enabled) setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setToggleable(true);
    setToggleState(item_.lit, juce::dontSendNotification);
    onClick = std::move(chosen);
  }
  const Item& item() const { return item_; }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const auto box = getLocalBounds().toFloat().reduced(1.0f);
    over = (over || hasKeyboardFocus(false)) && isEnabled();
    if (over || item_.lit) paint::fill(g, box, theme::kKeyCorner, theme::kHighlight.withMultipliedAlpha(down ? 1.4f : over ? 1.0f : 0.6f));
    const auto ink = !isEnabled() ? theme::kSubtle.withMultipliedAlpha(0.6f) : item_.lit ? theme::kAmber : theme::kWhite;
    auto area = getLocalBounds().reduced(9, 0);
    if (item_.detail.isEmpty() && !item_.marked) {
      paint::text(g, item_.label, area, Fonts::sans(13.0f), ink, columnsAreNarrow() ? juce::Justification::centred : juce::Justification::centredLeft);
      return;
    }
    const auto small = Fonts::mono(9.5f);
    paint::text(g, item_.detail, area.removeFromRight(static_cast<int>(std::ceil(Fonts::width(small, item_.detail))) + 4), small, theme::kSubtle, juce::Justification::centredRight);
    if (item_.marked) {
      g.setColour(theme::kTitanium);
      g.fillEllipse(juce::Rectangle<float>(4, 4).withCentre({static_cast<float>(area.getRight()) - 5.0f, box.getCentreY()}));
    }
    paint::text(g, item_.label, area.withTrimmedRight(12), Fonts::sans(13.0f), ink);
  }

private:
  bool columnsAreNarrow() const { return getWidth() < 90; }
  Item item_;
};

KeyGrid::KeyGrid(std::vector<Item> items, int columns, int cellWidth, int rowsShown, std::vector<Item> actions)
    : content_(std::make_unique<juce::Component>()),
      scroller_(std::make_unique<DragScroller>(DragScroller::Axis::vertical, DragScroller::Keys::none)),
      columns_(columns),
      cellWidth_(cellWidth) {
  const auto add = [this](std::vector<Item>& from, std::vector<std::unique_ptr<Cell>>& to, juce::Component& parent) {
    for (auto& item : from) {
      auto choose = std::exchange(item.choose, nullptr);
      to.push_back(std::make_unique<Cell>(std::move(item), [this, choose] {
        // Copied: the panel may be gone once it is dismissed.
        const auto chosen = choose;
        dismiss();
        if (chosen) chosen();
      }));
      parent.addAndMakeVisible(*to.back());
    }
  };
  add(items, cells_, *content_);
  add(actions, actions_, *this);
  const int rows = (static_cast<int>(cells_.size()) + columns_ - 1) / columns_;
  rowsShown_ = std::min(rowsShown, rows);
  content_->setSize(columns_ * cellWidth_, rows * kCell);
  scroller_->setViewedComponent(content_.get(), false);
  addAndMakeVisible(*scroller_);
  setSize(2 * (kBorder + kInset) + columns_ * cellWidth_,
          2 * (kBorder + kInset) + rowsShown_ * kCell + (actions_.empty() ? 0 : actionRows() * kCell + 2 * kInset + 1));
}

KeyGrid::~KeyGrid() = default;

void KeyGrid::paint(juce::Graphics& g) {
  const auto box = getLocalBounds().toFloat();
  paint::fill(g, box, theme::kPanelCorner, theme::kPanelBg);
  paint::border(g, box, theme::kPanelCorner, theme::kBorder);
  if (!actions_.empty())
    paint::hairlineH(g, kBorder, box.getRight() - kBorder, static_cast<float>(scroller_->getBottom() + kInset), theme::kBorder);
}

void KeyGrid::resized() {
  auto area = contentBounds().reduced(kInset);
  scroller_->setBounds(area.removeFromTop(rowsShown_ * kCell));
  for (size_t i = 0; i < cells_.size(); ++i) {
    const int n = static_cast<int>(i), rows = content_->getHeight() / kCell;
    // Down the columns, as a list is read.
    cells_[i]->setBounds(n / rows * cellWidth_, n % rows * kCell, cellWidth_, kCell);
    if (const int foot = (n % rows + 1) * kCell; cells_[i]->item().lit && foot > scroller_->getHeight()) scroller_->setViewPosition(0, foot - scroller_->getHeight());
  }
  if (actions_.empty()) return;
  area.removeFromTop(2 * kInset + 1);
  const int each = area.getWidth() / kActionColumns;
  for (size_t i = 0; i < actions_.size(); ++i) {
    const int n = static_cast<int>(i);
    actions_[i]->setBounds(area.getX() + n % kActionColumns * each, area.getY() + n / kActionColumns * kCell, each, kCell);
  }
}

// --- Bay -----------------------------------------------------------------------

// The whole of a folded bay behind its essential control.
class Bay::Opener : public Clickable {
public:
  explicit Opener(const juce::String& name) {
    setTitle("Open " + name.toLowerCase());
    setHelpText(help::text(help::Key::practiceOpen));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    if (over || hasKeyboardFocus(false)) {
      // Inside the slanted seams.
      const auto box = getLocalBounds().toFloat().reduced(9.0f, 5.0f);
      paint::fill(g, box, theme::kPanelCorner, theme::kWhite.withAlpha(down ? 0.08f : 0.045f));
    }
    const auto x = static_cast<float>(getWidth()) / 2.0f, y = static_cast<float>(getHeight()) - 13.0f;
    juce::Path arrows;
    for (const float side : {-1.0f, 1.0f}) {
      arrows.startNewSubPath(x + side * 3.0f, y - 3.0f);
      arrows.lineTo(x + side * 6.0f, y);
      arrows.lineTo(x + side * 3.0f, y + 3.0f);
    }
    g.setColour(over ? theme::kWhite : theme::kSubtle);
    g.strokePath(arrows, juce::PathStrokeType(1.3f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
  }
};

Bay::Bay(Services& services, const juce::String& name)
    : AccessibleGroup(name), services_(services), practice_(services.practice), name_(name), opener_(std::make_unique<Opener>(name)) {
  opener_->onClick = [this] {
    if (onOpen) onOpen();
  };
  addChildComponent(*opener_);
}

Bay::~Bay() = default;

void Bay::setFolded(bool folded) {
  if (folded == folded_) return;
  folded_ = folded;
  resized();
  repaint();
}

void Bay::showOnly(std::initializer_list<juce::Component*> kept) {
  for (auto* child : getChildren()) child->setVisible(child == opener_.get() || std::find(kept.begin(), kept.end(), child) != kept.end());
}

void Bay::showAll() {
  for (auto* child : getChildren()) child->setVisible(child != opener_.get());
}

void Bay::paint(juce::Graphics& g) {
  const juce::Rectangle<int> heading(0, kHeadingY, getWidth(), kHeadingHeight);
  // Smaller where the longest name would meet the seams.
  if (folded_) paint::text(g, name_.toUpperCase(), heading, Fonts::panel(8.0f), theme::kMuted, juce::Justification::centred);
  else paint::panelHeading(g, heading, name_, juce::Justification::centred);
}

void Bay::resized() {
  if (getWidth() <= 0) return;
  opener_->setBounds(getLocalBounds());
  auto area = getLocalBounds().withTrimmedTop(kTop).withTrimmedBottom(kBottom);
  if (folded_) layOutFolded(area.reduced(8, 0).withTrimmedBottom(10));
  else layOut(area.reduced(kPad, 0));
}

}  // namespace t3k::ui::practice
