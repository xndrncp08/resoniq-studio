#include "MacroDeck.h"

#include <algorithm>

#include "CurveKey.h"
#include "WordKey.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/Accessible.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/Slide.h"

namespace t3k::ui {

namespace {
constexpr int kPad = 14, kHead = 46, kFoot = 40, kRow = 62, kChoice = 26, kHeading = 28;
}  // namespace

// A control it holds: whose it is, where the macro takes it from and to, and
// how it travels between.
class MacroDeck::Held : public a11y::AccessibleGroup {
public:
  Held(MacroDeck& deck, const macro::Target& target, const MacroAssignment& held)
      : AccessibleGroup(target.name),
        deck_(deck),
        target_(target),
        held_(held),
        from_({"At the start", &target_.scale, std::nullopt, help::Key::macroFrom, 0.0f}),
        to_({"At the end", &target_.scale, std::nullopt, help::Key::macroTo, 0.0f}),
        remove_(Icon::X, ChromeIconButton::Tone::plain, help::Key::macroLetGo) {
    remove_.setTitle("Let go of " + target_.name);
    remove_.onClick = [this] { deck_.services_.chain.removeMacroAssignment(deck_.index_, held_.blockId, held_.target); };
    addAndMakeVisible(remove_);
    if (target_.isSwitch) {
      turn_.setHelpText(help::text(help::Key::macroTurn));
      turn_.onClick = [this] {
        std::swap(held_.min, held_.max);
        commit();
      };
      addAndMakeVisible(turn_);
    } else {
      for (auto* slide : {&from_, &to_}) {
        slide->onChange = [this, slide](float travel) {
          (slide == &from_ ? held_.min : held_.max) = target_.toValue(static_cast<double>(travel));
          repaint();
        };
        slide->onDragStateChange = [this](bool in) {
          if (!in) commit();
        };
        addAndMakeVisible(*slide);
      }
      curve_.onCurve = [this](const juce::String& curve) {
        held_.curve = curve;
        commit();
      };
      addAndMakeVisible(curve_);
    }
    show(held);
  }

  bool is(const MacroAssignment& other) const { return held_.blockId == other.blockId && held_.target == other.target; }
  void show(const MacroAssignment& held) {
    held_ = held;
    from_.setValue(static_cast<float>(target_.toTravel(held_.min)));
    to_.setValue(static_cast<float>(target_.toTravel(held_.max)));
    curve_.set(held_.curve);
    turn_.setButtonText(target_.reading(held_.min) + juce::String::fromUTF8(" \xe2\x86\x92 ") + target_.reading(held_.max));
    turn_.setTitle(target_.reading(held_.min) + " to " + target_.reading(held_.max));
    repaint();
  }

  void resized() override {
    auto top = getLocalBounds().withTrimmedTop(6).removeFromTop(22);
    remove_.setBounds(top.removeFromRight(20).withSizeKeepingCentre(20, 20));
    auto foot = getLocalBounds().withTrimmedTop(30).removeFromTop(24);
    turn_.setBounds(foot.withWidth(112).withSizeKeepingCentre(112, 22));
    foot.removeFromLeft(kReading);
    foot.removeFromRight(kReading);
    curve_.setBounds(foot.withSizeKeepingCentre(30, 20));
    from_.setBounds(foot.withRight(curve_.getX() - 4));
    to_.setBounds(foot.withLeft(curve_.getRight() + 4));
  }

  void paint(juce::Graphics& g) override {
    paint::hairlineH(g, 0, static_cast<float>(getWidth()), 0, theme::kBorder);
    auto top = getLocalBounds().withTrimmedTop(6).removeFromTop(22).withTrimmedRight(26);
    const auto font = Fonts::sans(13.0f, true);
    const int name = juce::jmin(top.getWidth() / 2, juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, target_.name)) + 8);
    paint::text(g, target_.name, top.removeFromLeft(name), font, theme::kWhite);
    paint::text(g, target_.owner, top, Fonts::sans(12.0f), theme::kGray);
    if (target_.isSwitch) return;
    const auto foot = getLocalBounds().withTrimmedTop(30).removeFromTop(24);
    const auto mono = Fonts::mono(11.0f);
    paint::text(g, target_.reading(held_.min), foot.withWidth(kReading - 6), mono, theme::kWhite);
    paint::text(g, target_.reading(held_.max), foot.withLeft(foot.getRight() - kReading + 6), mono, theme::kWhite, juce::Justification::centredRight);
  }

private:
  static constexpr int kReading = 62;

  void commit() { deck_.services_.chain.setMacroAssignment(deck_.index_, held_); }

  MacroDeck& deck_;
  const macro::Target target_;
  MacroAssignment held_;
  Slide from_, to_;
  CurveKey curve_;
  WordKey turn_{"", help::Key::macroTurn, Fonts::mono(11.0f)};
  ChromeIconButton remove_;
};

class MacroDeck::Heading : public juce::Component {
public:
  explicit Heading(const juce::String& name) : name_(name) { setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics& g) override {
    paint::text(g, name_, getLocalBounds().withTrimmedTop(6), Fonts::sans(12.0f, true), theme::kGray);
  }

private:
  const juce::String name_;
};

// A control to add, with where it is now.
class MacroDeck::Choice : public Clickable {
public:
  Choice(MacroDeck& deck, const macro::Target& target, bool held) : held_(held), name_(target.name), now_(target.reading(target.raw["value"])) {
    setTitle(target.owner + ", " + target.name);
    setHelpText(help::text(help::Key::macroChoice));
    setEnabled(!held);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    onClick = [&deck, raw = target.raw] {
      juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MacroDeck>(&deck), raw] {
        if (safe == nullptr) return;
        safe->services_.macroLearn.hold(safe->index_, raw);
        safe->choosing(false);
      });
    };
  }
  void paintButton(juce::Graphics& g, bool over, bool) override {
    if ((over && isEnabled()) || hasKeyboardFocus(false)) paint::fill(g, getLocalBounds().toFloat(), 4.0f, theme::kHighlight);
    auto line = getLocalBounds().reduced(10, 0);
    if (held_) Icons::draw(g, Icon::Check, line.removeFromRight(14).toFloat().withSizeKeepingCentre(12, 12), theme::kAmber);
    else paint::text(g, now_, line.removeFromRight(80), Fonts::mono(11.0f), theme::kGray, juce::Justification::centredRight);
    paint::text(g, name_, line, Fonts::sans(13.0f), theme::kWhite.withAlpha(held_ ? 0.5f : 1.0f));
  }

private:
  const bool held_;
  const juce::String name_, now_;
};

MacroDeck::MacroDeck(Services& services, int index, int most)
    : services_(services),
      index_(index),
      most_(most),
      learn_(std::make_unique<WordKey>("LEARN", help::Key::macroLearn)),
      add_(std::make_unique<WordKey>("ADD CONTROL", help::Key::macroAdd)),
      back_(std::make_unique<WordKey>("BACK", help::Key::macroBack)),
      clear_(Icon::Trash2, ChromeIconButton::Tone::plain, help::Key::macroClear) {
  setTitle("Macro " + juce::String(index + 1));
  for (auto* field : {&name_, &find_}) {
    field->setFontSize(13.0f);
    field->setCornerRadius(theme::kKeyCorner);
    field->setPadding(5, 10, 10);
    field->setBackground(juce::Colour(0xff0a0908));
    field->setBorder(theme::kBorder);
  }
  name_.setAccessibleLabel("Macro name");
  name_.setPlaceholder("Macro " + juce::String(index + 1));
  name_.setText(macro().name);
  name_.onEnter = [this] { rename(); };
  name_.onBlur = [this] { rename(); };
  name_.onEscape = [this] { name_.setText(macro().name); };
  find_.setAccessibleLabel("Find a control");
  find_.setPlaceholder("Find");
  find_.setLeadingIcon(Icon::Search, 13.0f, 10, theme::kGray);
  find_.setPadding(5, 30, 10);
  find_.onChange = [this](const juce::String&) { filter(); };
  find_.onEscape = [this] { choosing(false); };
  learn_->onClick = [this] {
    // The deck would be in the way of the control it asks for.
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MacroDeck>(this)] {
      if (safe == nullptr) return;
      auto& learn = safe->services_.macroLearn;
      safe->dismiss();
      if (learn.armed() != safe->index_) learn.arm(safe->index_);
    });
  };
  add_->onClick = [this] { choosing(true); };
  back_->onClick = [this] { choosing(false); };
  clear_.setTitle("Clear macro");
  clear_.onClick = [this] { services_.chain.clearMacro(index_); };
  for (juce::Component* c : std::initializer_list<juce::Component*>{&name_, learn_.get(), &clear_, &scroller_, add_.get()}) addAndMakeVisible(c);
  addChildComponent(find_);
  addChildComponent(*back_);
  scroller_.setViewedComponent(&list_, false);
  scroller_.setFocusMargin(8);
  services_.chain.addListener(this);
  handleAsyncUpdate();
}

MacroDeck::~MacroDeck() {
  services_.chain.removeListener(this);
  cancelPendingUpdate();
}

void MacroDeck::rename() {
  if (name_.text().trim() != macro().name) services_.chain.renameMacro(index_, name_.text().trim());
}

bool MacroDeck::keyPressed(const juce::KeyPress& key) {
  if (choosing_ && key == juce::KeyPress::escapeKey) {
    choosing(false);
    return true;
  }
  return Popover::keyPressed(key);
}

void MacroDeck::choosing(bool on) {
  juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MacroDeck>(this), on] {
    if (safe == nullptr) return;
    safe->choosing_ = on;
    safe->find_.setText({});
    safe->handleAsyncUpdate();
    if (on) safe->find_.focus();
  });
}

void MacroDeck::handleAsyncUpdate() {
  targets_ = macro::targets(services_);
  const auto& now = macro().assignments;
  if (!name_.hasFocus()) name_.setText(macro().name);
  const bool same = now.size() == held_.size() && std::equal(now.begin(), now.end(), held_.begin(), [](const auto& a, const auto& row) { return row->is(a); });
  if (same) {
    for (size_t i = 0; i < now.size(); ++i) held_[i]->show(now[i]);
  } else {
    held_.clear();
    for (const auto& a : now)
      for (const auto& target : targets_)
        if (target.blockId == a.blockId && target.id == a.target) {
          held_.push_back(std::make_unique<Held>(*this, target, a));
          list_.addAndMakeVisible(*held_.back());
          break;
        }
  }
  clear_.setEnabled(!now.empty() || macro().name.isNotEmpty());
  clear_.setAlpha(clear_.isEnabled() ? 1.0f : theme::kDisabledOpacity);
  add_->setEnabled(now.size() < static_cast<size_t>(kMaxMacroTargets));
  filter();
}

// The list of what there is, by whose it is; only while it shows.
void MacroDeck::filter() {
  choices_.clear();
  if (choosing_) {
    const auto wanted = juce::StringArray::fromTokens(find_.text(), " ", "");
    juce::String owner;
    for (const auto& target : targets_) {
      const auto words = target.owner + " " + target.name;
      if (std::any_of(wanted.begin(), wanted.end(), [&](const juce::String& w) { return !words.containsIgnoreCase(w); })) continue;
      const auto key = juce::String(target.blockId) + "/" + target.owner;
      if (key != owner) choices_.push_back(std::make_unique<Heading>(target.owner));
      owner = key;
      const auto& held = macro().assignments;
      choices_.push_back(std::make_unique<Choice>(*this, target, std::any_of(held.begin(), held.end(), [&](const auto& a) {
        return a.blockId == target.blockId && a.target == target.id;
      })));
    }
    for (auto& choice : choices_) list_.addAndMakeVisible(*choice);
  }
  layOut();
}

void MacroDeck::layOut() {
  name_.setVisible(!choosing_);
  learn_->setVisible(!choosing_);
  clear_.setVisible(!choosing_);
  add_->setVisible(!choosing_);
  find_.setVisible(choosing_);
  back_->setVisible(choosing_);
  const int width = kWidth - 2 * kPad;
  int y = 0;
  for (auto& row : held_) {
    row->setVisible(!choosing_);
    if (choosing_) continue;
    row->setBounds(0, y, width, kRow);
    y += kRow;
  }
  for (auto& choice : choices_) {
    const int height = dynamic_cast<Heading*>(choice.get()) != nullptr ? kHeading : kChoice;
    choice->setBounds(0, y, width, height);
    y += height;
  }
  if (y == 0) y = 44;  // the line that says there is nothing
  const int foot = choosing_ ? 10 : kFoot;
  list_.setSize(width, y);
  setSize(kWidth, juce::jmin(most_, kHead + y + foot));
  scroller_.setBounds(kPad, kHead, width, getHeight() - kHead - foot);
  resized();
  if (isOpen()) reposition();
  repaint();
}

void MacroDeck::resized() {
  auto head = getLocalBounds().removeFromTop(kHead).reduced(kPad, 9);
  clear_.setBounds(head.removeFromRight(20).withSizeKeepingCentre(20, 20));
  head.removeFromRight(10);
  learn_->setBounds(head.removeFromRight(learn_->widthFor()).withSizeKeepingCentre(learn_->widthFor(), 22));
  head.removeFromRight(10);
  name_.setBounds(head);
  auto find = getLocalBounds().removeFromTop(kHead).reduced(kPad, 9);
  back_->setBounds(find.removeFromLeft(back_->widthFor()).withSizeKeepingCentre(back_->widthFor(), 22));
  find.removeFromLeft(10);
  find_.setBounds(find);
  add_->setBounds(getLocalBounds().removeFromBottom(kFoot).withSizeKeepingCentre(add_->widthFor(), 22));
}

void MacroDeck::paint(juce::Graphics& g) {
  const auto box = getLocalBounds().toFloat();
  paint::fill(g, box, theme::kPanelCorner, theme::kPanelBg);
  paint::border(g, box, theme::kPanelCorner, theme::kBorder);
  if (choosing_ ? choices_.empty() : held_.empty())
    paint::text(g, choosing_ ? "No control by that name" : "Holds nothing yet", {kPad, kHead, getWidth() - 2 * kPad, 44}, Fonts::sans(13.0f), theme::kMuted,
                juce::Justification::centred);
}

}  // namespace t3k::ui
