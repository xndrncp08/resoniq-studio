#include "RigStrip.h"

#include <utility>

#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/Accessible.h"

namespace t3k::ui {

namespace {
constexpr int kKeyWidth = 28, kKeyGap = 4, kMaxNameWidth = 96, kNameFieldWidth = 132;
constexpr int kMaxNameLength = 24;
constexpr float kNamePx = 13.0f;
}  // namespace

// A key with its letter, its name once it has one, and a lamp while it is up.
class RigStrip::Snapshot : public Clickable, public a11y::ContextMenuTarget {
public:
  Snapshot(int index, std::function<void()> onRename) : letter_(juce::String::charToString(static_cast<juce::juce_wchar>('A' + index))), onRename_(std::move(onRename)) {
    setHelpText(help::text(help::Key::snapshot));
    setToggleable(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }

  int widthFor(bool compact) const {
    if (compact || name_.isEmpty()) return kKeyWidth;
    return kKeyWidth + 6 + juce::jmin(kMaxNameWidth, 1 + juce::roundToInt(juce::GlyphArrangement::getStringWidth(Fonts::sans(kNamePx), name_)));
  }

  void set(const juce::String& name, bool active) {
    name_ = name;
    setTitle("Snapshot " + letter_ + (name.isEmpty() ? juce::String() : ", " + name));
    setToggleState(active, juce::dontSendNotification);
    repaint();
  }

  void paintButton(juce::Graphics& g, bool over, bool) override {
    const bool on = getToggleState();
    auto box = getLocalBounds().toFloat().reduced(0, 6);
    paint::fill(g, box, 5.0f, on ? theme::kAmber.withAlpha(0.16f) : theme::kWhite.withAlpha(over ? 0.09f : 0.05f));
    if (on) {
      g.setColour(theme::kAmber.withAlpha(0.55f));
      g.drawRoundedRectangle(box.reduced(0.5f), 4.5f, 1.0f);
    }
    g.setColour(on ? theme::kAmber : over ? theme::kWhite : theme::kGray);
    g.setFont(Fonts::panel(12.0f));
    g.drawText(letter_, box.removeFromLeft(static_cast<float>(kKeyWidth)), juce::Justification::centred, false);
    if (box.getWidth() < 12.0f) return;
    g.setColour(on ? theme::kWhite : theme::kGray);
    g.setFont(Fonts::sans(kNamePx));
    g.drawText(name_, box.withTrimmedRight(8.0f), juce::Justification::centredLeft, true);
  }

  void mouseDown(const juce::MouseEvent& e) override {
    if (e.mods.isPopupMenu()) openMenu(e.getPosition());
    else Clickable::mouseDown(e);
  }
  void keyboardContextMenu() override { openMenu(getLocalBounds().getCentre()); }

private:
  void openMenu(juce::Point<int> at) {
    menu_ = std::make_unique<ContextMenu>(std::vector<ContextMenu::Item>{
        {name_.isEmpty() ? "Name" : "Rename", Icon::Pencil, help::Key::snapshotRename, onRename_}});
    menu_->openAtPoint(*this, at);
  }

  juce::String letter_, name_;
  std::function<void()> onRename_;
  std::unique_ptr<ContextMenu> menu_;
};

RigStrip::RigStrip(Services& services) : a11y::AccessibleGroup("Snapshots", true), services_(services) {
  for (int i = 0; i < kNumSnapshots; ++i) {
    auto& key = snapshots_[static_cast<size_t>(i)] = std::make_unique<Snapshot>(i, [this, i] {
      juce::MessageManager::callAsync([self = juce::Component::SafePointer<RigStrip>(this), i] {
        if (self != nullptr) self->rename(i);
      });
    });
    key->onClick = [this, i] { services_.chain.selectSnapshot(i); };
    addAndMakeVisible(*key);
  }
  services_.chain.addListener(this);
  chainChanged(services_.chain.state());
}

RigStrip::~RigStrip() { services_.chain.removeListener(this); }

void RigStrip::chainChanged(const ChainState& state) {
  for (size_t i = 0; i < snapshots_.size(); ++i)
    snapshots_[i]->set(state.snapshotNames[i], static_cast<int>(i) == state.activeSnapshot);
  layOut();
}

void RigStrip::rename(int index) {
  naming_ = index;
  name_ = std::make_unique<TextField>();
  name_->setAccessibleLabel("Snapshot name");
  name_->setFontSize(kNamePx);
  name_->setCornerRadius(5.0f);
  name_->setPadding(5, 10, 10);
  name_->setBorder(theme::kAmber);
  name_->setText(services_.chain.state().snapshotNames[static_cast<size_t>(index)]);
  // Each of these ends the field from inside its own callback.
  const auto end = [self = juce::Component::SafePointer<RigStrip>(this)](bool keep) {
    juce::MessageManager::callAsync([self, keep] {
      if (self != nullptr) self->endRename(keep);
    });
  };
  name_->onEnter = [end] { end(true); };
  name_->onBlur = [end] { end(true); };
  name_->onEscape = [end] { end(false); };
  addAndMakeVisible(*name_);
  layOut();
  name_->focus();
}

void RigStrip::endRename(bool keep) {
  if (name_ == nullptr) return;
  const auto text = name_->text().trim().substring(0, kMaxNameLength);
  const int index = std::exchange(naming_, -1);
  name_.reset();
  if (keep) services_.chain.renameSnapshot(index, text);
  layOut();
}

void RigStrip::setCompact(bool compact) {
  if (std::exchange(compact_, compact) != compact) layOut();
}

int RigStrip::widthFor(bool compact) const {
  int width = -kKeyGap;
  for (size_t i = 0; i < snapshots_.size(); ++i)
    width += kKeyGap + (static_cast<int>(i) == naming_ && name_ != nullptr ? kNameFieldWidth : snapshots_[i]->widthFor(compact));
  return width;
}

void RigStrip::layOut() {
  int x = 0;
  for (size_t i = 0; i < snapshots_.size(); ++i) {
    const bool naming = static_cast<int>(i) == naming_ && name_ != nullptr;
    const int width = naming ? kNameFieldWidth : snapshots_[i]->widthFor(compact_);
    snapshots_[i]->setVisible(!naming);
    (naming ? static_cast<juce::Component&>(*name_) : *snapshots_[i]).setBounds(x, naming ? 5 : 0, width, naming ? kHeight - 10 : kHeight);
    x += width + kKeyGap;
  }
  setSize(x - kKeyGap, kHeight);
}

}  // namespace t3k::ui
