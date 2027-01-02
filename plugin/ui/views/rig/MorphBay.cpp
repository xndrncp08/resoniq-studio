#include "MorphBay.h"

#include <utility>

#include "MacroTargets.h"
#include "WordKey.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/Accessible.h"
#include "widgets/Clickable.h"
#include "widgets/DragScroller.h"
#include "widgets/Popover.h"

namespace t3k::ui {

namespace {
juce::String letter(int snapshot) { return juce::String::charToString(static_cast<juce::juce_wchar>('A' + snapshot)); }
}  // namespace

// The snapshot at one end: its letter on a key, lit while the rig is nearer
// to it, with the others in its menu.
class MorphBay::End : public Clickable, public a11y::ContextMenuTarget {
public:
  End(MorphBay& bay, bool to) : bay_(bay), to_(to) {
    setHelpText(help::text(to ? help::Key::morphTo : help::Key::morphFrom));
    setToggleable(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    onClick = [this] { openMenu(); };
  }
  void show(int snapshot, bool lit) {
    snapshot_ = snapshot;
    setTitle((to_ ? "To snapshot " : "From snapshot ") + bay_.nameOf(snapshot));
    setToggleState(lit, juce::dontSendNotification);
    repaint();
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const auto box = getLocalBounds().toFloat();
    paint::key(g, box, {over, down, getToggleState()});
    paint::text(g, letter(snapshot_), getLocalBounds().translated(0, down ? 1 : 0), Fonts::panel(bay_.stage_ ? 18.0f : 12.0f),
                getToggleState() ? theme::kAmber : over ? theme::kWhite : theme::kTitanium, juce::Justification::centred);
    if (hasKeyboardFocus(false)) paint::border(g, box, theme::kKeyCorner, theme::kWhite);
  }
  void keyboardContextMenu() override { openMenu(); }

private:
  void openMenu() {
    std::vector<ContextMenu::Item> items;
    for (int i = 0; i < kNumSnapshots; ++i)
      items.push_back({bay_.nameOf(i), i == snapshot_ ? std::optional(Icon::Check) : std::nullopt,
                       to_ ? help::Key::morphTo : help::Key::morphFrom, [this, i] { bay_.choose(to_, i); }});
    menu_ = std::make_unique<ContextMenu>(std::move(items));
    menu_->setTitle(to_ ? "Morph to" : "Morph from");
    menu_->open(*this, to_ ? Popover::Align::right : Popover::Align::left, 6, 0, Popover::Placement::above);
  }

  MorphBay& bay_;
  const bool to_;
  int snapshot_ = 0;
  std::unique_ptr<ContextMenu> menu_;
};

// What the two have that no slide can blend, and where to read it in full.
class MorphBay::Report : public Clickable {
public:
  explicit Report(MorphBay& bay) : bay_(bay) {
    setHelpText(help::text(help::Key::morphReport));
    onClick = [this] { openList(); };
  }

  void refresh() {
    rows_.clear();
    int moving = 0;
    text_ = {};
    if (bay_.on_) {
      const auto report = bay_.services_.backend.getMorphReport();
      const auto& state = bay_.services_.chain.state();
      if (const auto* items = report.getArray())
        for (const auto& item : *items) {
          const auto motion = item["motion"].toString();
          if (motion == "morphs") ++moving;
          if (motion != "switches") continue;
          const auto id = item["blockId"].toString().toStdString();
          const auto* block = state.findBlock(id);
          rows_.push_back({block != nullptr ? bay_.services_.identity.shown(*block).tone.title : juce::String("Console"),
                           macro::nameOf(state, id, item["target"].toString())});
        }
      const int n = static_cast<int>(rows_.size());
      if (n > 0) text_ = juce::String(n) + (n == 1 ? " control switches halfway" : " controls switch halfway");
      else if (moving == 0) text_ = letter(bay_.from_) + " and " + letter(bay_.to_) + " are the same";
      else text_ = "Everything blends";
    }
    setTitle(text_);
    setVisible(text_.isNotEmpty());
    setEnabled(!rows_.empty());
    setMouseCursor(rows_.empty() ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    if (list_ != nullptr && list_->isOpen()) list_->close();
    repaint();
  }

  void paintButton(juce::Graphics& g, bool over, bool) override {
    const auto font = Fonts::sans(bay_.stage_ ? 14.0f : 12.0f);
    paint::text(g, text_, getLocalBounds(), font, isEnabled() && over ? theme::kWhite : theme::kMuted, juce::Justification::centred);
    if (!isEnabled()) return;
    const float width = juce::jmin(static_cast<float>(getWidth()), juce::GlyphArrangement::getStringWidth(font, text_));
    paint::hairlineH(g, (static_cast<float>(getWidth()) - width) / 2, (static_cast<float>(getWidth()) + width) / 2,
                     static_cast<float>(getHeight()) - 2.0f, theme::kSubtle);
  }

private:
  struct Row {
    juce::String owner, name;
  };
  class List : public Popover {
  public:
    static constexpr int kRow = 24, kPad = 12;
    List(std::vector<Row> rows, int most) : rows_(std::move(rows)) {
      setTitle("Switches halfway");
      body_.rows = &rows_;
      body_.setSize(260, kRow * static_cast<int>(rows_.size()));
      scroller_.setViewedComponent(&body_, false);
      addAndMakeVisible(scroller_);
      setSize(260 + 2 * kPad, juce::jmin(most, body_.getHeight() + 2 * kPad));
      scroller_.setBounds(getLocalBounds().reduced(kPad));
      juce::StringArray words;
      for (const auto& row : rows_) words.add(row.owner + ", " + row.name);
      setDescription(words.joinIntoString(". "));
    }
    void paint(juce::Graphics& g) override {
      paint::fill(g, getLocalBounds().toFloat(), theme::kPanelCorner, theme::kPanelBg);
      paint::border(g, getLocalBounds().toFloat(), theme::kPanelCorner, theme::kBorder);
    }

  private:
    struct Body : juce::Component {
      const std::vector<Row>* rows = nullptr;
      void paint(juce::Graphics& g) override {
        auto area = getLocalBounds();
        for (const auto& row : *rows) {
          auto line = area.removeFromTop(kRow);
          paint::text(g, row.name, line.removeFromRight(112), Fonts::sans(12.0f), theme::kWhite, juce::Justification::centredRight);
          paint::text(g, row.owner, line.withTrimmedRight(8), Fonts::sans(12.0f), theme::kGray);
        }
      }
    };
    const std::vector<Row> rows_;
    Body body_;
    DragScroller scroller_{DragScroller::Axis::vertical};
  };

  void openList() {
    if (rows_.empty()) return;
    const int above = getTopLevelComponent()->getLocalPoint(this, juce::Point<int>()).y;
    list_ = std::make_unique<List>(rows_, juce::jlimit(80, 320, above - 20));
    list_->open(*this, Popover::Align::right, 6, 0, Popover::Placement::above);
  }

  MorphBay& bay_;
  juce::String text_;
  std::vector<Row> rows_;
  std::unique_ptr<List> list_;
};

MorphBay::MorphBay(Services& services, bool stage)
    : a11y::AccessibleGroup("Morph"),
      services_(services),
      morph_(services.backend, "morph"),
      stage_(stage),
      a_(std::make_unique<End>(*this, false)),
      b_(std::make_unique<End>(*this, true)),
      keep_(std::make_unique<WordKey>("KEEP", help::Key::morphKeep, Fonts::panel(stage ? 11.0f : 8.5f))),
      report_(std::make_unique<Report>(*this)),
      slide_({"Morph", &scales::percent(), std::nullopt, help::Key::morph, 0.0f, stage ? 22 : 14}) {
  slide_.onDragStateChange = [this](bool held) {
    if (!held) {
      morph_.endGesture();
      return sync();
    }
    if (!on_) services_.chain.startMorph(from_, to_);  // back through chainChanged
    morph_.beginGesture();
  };
  slide_.onChange = [this](float v) {
    morph_.dragTo(v);
    sync();
  };
  morph_.onChange = [this] { sync(); };
  keep_->setTitle("Keep this blend");
  keep_->onClick = [this] {  // it goes from under its own click
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MorphBay>(this)] {
      if (safe != nullptr) safe->services_.chain.stopMorph();
    });
  };
  for (juce::Component* c : std::initializer_list<juce::Component*>{a_.get(), &slide_, b_.get()}) addAndMakeVisible(c);
  addChildComponent(*report_);
  addChildComponent(*keep_);
  int order = 1;
  for (juce::Component* c : std::initializer_list<juce::Component*>{a_.get(), &slide_, b_.get(), keep_.get(), report_.get()})
    c->setExplicitFocusOrder(order++);
  services_.chain.addListener(this);
  chainChanged(services_.chain.state());
}

MorphBay::~MorphBay() { services_.chain.removeListener(this); }

juce::String MorphBay::nameOf(int snapshot) const {
  const auto& name = services_.chain.state().snapshotNames[static_cast<size_t>(snapshot)];
  return letter(snapshot) + (name.isEmpty() ? juce::String() : "  " + name);
}

void MorphBay::chainChanged(const ChainState& state) {
  const bool was = std::exchange(on_, state.morph.has_value());
  if (state.morph) {
    from_ = state.morph->from;
    to_ = state.morph->to;
  } else if (from_ != state.activeSnapshot) {
    // It starts from what plays: the other end is what it came from, when
    // that is where it was going.
    const int left = std::exchange(from_, state.activeSnapshot);
    if (to_ == from_) to_ = left;
  }
  if (on_ || was) report_->refresh();
  keep_->setVisible(on_);
  repaint();
  sync();
}

void MorphBay::sync() {
  if (!on_) slide_.setValue(0.0f);
  else slide_.setValue(morph_.normalised());
  const float at = slide_.value();
  a_->show(from_, on_ && at < 0.5f);
  b_->show(to_, on_ && at >= 0.5f);
  slide_.setDescription(nameOf(from_) + " to " + nameOf(to_));
}

// From a menu row: the chain answers at once, and the menu is still up.
void MorphBay::choose(bool to, int snapshot) {
  juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MorphBay>(this), to, snapshot] {
    if (safe == nullptr) return;
    auto& bay = *safe;
    int from = to ? bay.from_ : snapshot, end = to ? snapshot : bay.to_;
    if (from == end) (to ? from : end) = to ? bay.to_ : bay.from_;  // they change places
    if (bay.on_) {
      bay.services_.chain.startMorph(from, end);
    } else {
      bay.to_ = end;
      if (from != bay.from_) bay.services_.chain.selectSnapshot(from);
      bay.to_ = end;
      bay.sync();
    }
  });
}

void MorphBay::paint(juce::Graphics& g) {
  if (!stage_) {
    // The console's cut, off the macros beside it.
    const juce::Line<float> cut(12.0f, 0.0f, 0.0f, static_cast<float>(getHeight()));
    g.setColour(theme::kBlack.withAlpha(0.75f));
    g.drawLine(cut, 1.5f);
    g.setColour(theme::kWhite.withAlpha(0.09f));
    g.drawLine({cut.getStartX() + 1.5f, 0, cut.getEndX() + 1.5f, static_cast<float>(getHeight())}, 1.0f);
  }
  else {
    // On bare black a groove needs an edge.
    paint::fill(g, slide_.getBounds().toFloat().withSizeKeepingCentre(static_cast<float>(slide_.getWidth()), 9.0f), 4.5f, theme::kSurfaceRaised);
  }
  auto line = heading_.toFloat().withTrimmedLeft(stage_ ? 4.0f : 0.0f);
  const float px = stage_ ? 13.0f : 10.0f;
  const auto lamp = line.removeFromLeft(px + 6.0f).removeFromLeft(px * 0.6f).withSizeKeepingCentre(px * 0.6f, px * 0.6f);
  if (on_) {
    g.setColour(theme::kAmber.withAlpha(0.25f));
    g.fillEllipse(lamp.expanded(3.0f));
  }
  g.setColour(on_ ? theme::kAmber : theme::kTitanium.withAlpha(0.35f));
  g.fillEllipse(lamp);
  paint::text(g, "MORPH", line.toNearestInt(), Fonts::panel(px), on_ ? theme::kWhite : theme::kGray);
}

void MorphBay::resized() {
  auto area = stage_ ? getLocalBounds() : getLocalBounds().withTrimmedLeft(18).withTrimmedRight(10).withTrimmedTop(6);
  const int side = stage_ ? 48 : 28, high = stage_ ? 44 : 26;
  heading_ = area.removeFromTop(stage_ ? 28 : 24);
  keep_->setBounds(heading_.withLeft(heading_.getRight() - (stage_ ? 64 : 46)).withSizeKeepingCentre(stage_ ? 64 : 46, stage_ ? 24 : 18));
  auto row = area.removeFromTop(stage_ ? 48 : 34);
  a_->setBounds(row.removeFromLeft(side).withSizeKeepingCentre(side, high));
  b_->setBounds(row.removeFromRight(side).withSizeKeepingCentre(side, high));
  slide_.setBounds(row.reduced(8, 0));
  report_->setBounds(area.removeFromTop(stage_ ? 28 : 22));
}

}  // namespace t3k::ui
