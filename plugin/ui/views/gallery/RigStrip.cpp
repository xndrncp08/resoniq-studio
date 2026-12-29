#include "RigStrip.h"

#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/Accessible.h"

namespace t3k::ui {

namespace {
constexpr int kKeyWidth = 36, kKeyGap = 6, kMaxNameWidth = 96, kNameFieldWidth = 132;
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

  void set(const juce::String& name, bool active) {
    name_ = name;
    setTitle("Snapshot " + letter_ + (name.isEmpty() ? juce::String() : ", " + name));
    setToggleState(active, juce::dontSendNotification);
    const int text = name.isEmpty() ? 0 : 8 + juce::jmin(kMaxNameWidth, 1 + juce::roundToInt(juce::GlyphArrangement::getStringWidth(Fonts::sans(kNamePx), name)));
    setSize(kKeyWidth + text, kHeight);
    repaint();
  }

  void paintButton(juce::Graphics& g, bool over, bool) override {
    const bool on = getToggleState();
    auto box = getLocalBounds().toFloat().reduced(0, 4);
    paint::fill(g, box, 5.0f, on ? theme::kAmber.withAlpha(0.16f) : theme::kWhite.withAlpha(over ? 0.09f : 0.05f));
    if (on) {
      g.setColour(theme::kAmber.withAlpha(0.55f));
      g.drawRoundedRectangle(box.reduced(0.5f), 4.5f, 1.0f);
    }
    g.setColour(on ? theme::kAmber : over ? theme::kWhite : theme::kGray);
    g.setFont(Fonts::panel(12.0f));
    g.drawText(letter_, box.removeFromLeft(static_cast<float>(kKeyWidth)), juce::Justification::centred, false);
    if (name_.isEmpty()) return;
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

RigStrip::RigStrip(Services& services) : a11y::AccessibleGroup("Snapshots and routing", true), services_(services) {
  for (int i = 0; i < kNumSnapshots; ++i) {
    auto& key = snapshots_[static_cast<size_t>(i)] = std::make_unique<Snapshot>(i, [this, i] {
      juce::MessageManager::callAsync([self = juce::Component::SafePointer<RigStrip>(this), i] {
        if (self != nullptr) self->rename(i);
      });
    });
    key->onClick = [this, i] { services_.chain.selectSnapshot(i); };
    addAndMakeVisible(*key);
  }
  stereo_.onToggle = [this](bool stereo) { services_.chain.setStereoMode(stereo); };
  addAndMakeVisible(stereo_);
  services_.chain.addListener(this);
  chainChanged(services_.chain.state());
}

RigStrip::~RigStrip() { services_.chain.removeListener(this); }

void RigStrip::chainChanged(const ChainState& state) {
  for (size_t i = 0; i < snapshots_.size(); ++i)
    snapshots_[i]->set(state.snapshotNames[i], static_cast<int>(i) == state.activeSnapshot);
  stereo_.setStereoEnabled(state.stereoEnabled);
  resized();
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
  resized();
  name_->focus();
}

void RigStrip::endRename(bool keep) {
  if (name_ == nullptr) return;
  const auto text = name_->text().trim().substring(0, kMaxNameLength);
  const int index = std::exchange(naming_, -1);
  name_.reset();
  if (keep) services_.chain.renameSnapshot(index, text);
  resized();
}

void RigStrip::resized() {
  int x = 0;
  for (size_t i = 0; i < snapshots_.size(); ++i) {
    const bool naming = static_cast<int>(i) == naming_ && name_ != nullptr;
    snapshots_[i]->setVisible(!naming);
    if (naming) name_->setBounds(x, 4, kNameFieldWidth, kHeight - 8);
    snapshots_[i]->setTopLeftPosition(x, 0);
    x += (naming ? kNameFieldWidth : snapshots_[i]->getWidth()) + kKeyGap;
  }
  stereo_.setTopLeftPosition(getWidth() - stereo_.getWidth(), 0);
}

}  // namespace t3k::ui
