#include "Library.h"

#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace {
constexpr const char* kTabPref = "studio.libraryTab";
}

Library::Library(Services& services)
    : AccessibleGroup("Library"),
      services_(services),
      tabs_("Library tabs", {{Tab::tones, "Tones", help::Key::libraryTones}, {Tab::pedals, "Pedals", help::Key::libraryPedals}, {Tab::groups, "Groups", help::Key::libraryGroups}}) {
  setOpaque(true);
  tabs_.onSelect = [this](Tab tab) { showTab(tab); };
  addAndMakeVisible(tabs_);
  close_.setHelpText(help::text(help::Key::closeToneBrowser));
  close_.onClick = [this] { if (onClose) onClose(); };
  addAndMakeVisible(close_);
  const auto last = services.prefs.get(kTabPref);
  showTab(last == "pedals" ? Tab::pedals : last == "groups" ? Tab::groups : Tab::tones);
}

void Library::showTones() {
  tones_.reset();
  showTab(Tab::tones);
}

void Library::showTab(Tab tab) {
  tabs_.show(tab);
  if (tab == Tab::tones ? tones_ != nullptr : tab == Tab::pedals ? pedals_ != nullptr : groups_ != nullptr) return;
  services_.prefs.set(kTabPref, tab == Tab::pedals ? "pedals" : tab == Tab::groups ? "groups" : "tones");
  if (tab == Tab::tones) {
    pedals_.reset();
    groups_.reset();
    tones_ = std::make_unique<ToneBrowser>(services_);
    tones_->onSignIn = [this] { if (onSignIn) onSignIn(); };
    tones_->onSearchByAudio = [this] { if (onSearchByAudio) onSearchByAudio(); };
  } else if (tab == Tab::groups) {
    services_.audition.stop();
    tones_.reset();
    pedals_.reset();
    groups_ = std::make_unique<GroupShelf>(services_);
    const auto later = [this](std::function<void(const Groups::Group&)>& then) {
      return [self = juce::Component::SafePointer<Library>(this), &then](const Groups::Group& group) {
        juce::MessageManager::callAsync([self, &then, group] { if (self != nullptr && then) then(group); });
      };
    };
    groups_->onPick = later(onPickGroup);
    groups_->onLetGo = later(onLetGoGroup);
    groups_->onCarry = [this](const Groups::Group& group, const juce::MouseEvent& e) { if (onCarryGroup) onCarryGroup(group, e); };
  } else {
    services_.audition.stop();  // its stop button goes with the cards
    tones_.reset();
    groups_.reset();
    pedals_ = std::make_unique<PedalShelf>();
    // Landing may close this panel, so not from inside the pedal's click.
    const auto later = [this](std::function<void(const FxSpec&)>& then) {
      return [self = juce::Component::SafePointer<Library>(this), &then](const FxSpec& pedal) {
        juce::MessageManager::callAsync([self, &then, &pedal] { if (self != nullptr && then) then(pedal); });
      };
    };
    pedals_->onPick = later(onPick);
    pedals_->onLetGo = later(onLetGo);
    pedals_->onCarry = [this](const FxSpec& pedal, const juce::MouseEvent& e) { if (onCarry) onCarry(pedal, e); };
  }
  addAndMakeVisible(front());
  resized();
}

juce::Component& Library::front() {
  if (pedals_ != nullptr) return *pedals_;
  if (groups_ != nullptr) return *groups_;
  return *tones_;
}

void Library::paint(juce::Graphics& g) {
  g.fillAll(theme::kPanelBg);
  g.setColour(theme::kBorder);
  g.fillRect(getLocalBounds().removeFromRight(1));
  paint::hairlineH(g, 0, static_cast<float>(getWidth()), kHead - 1.0f, theme::kBorder);
}

void Library::resized() {
  auto area = getLocalBounds().withTrimmedRight(1);
  const auto head = area.removeFromTop(kHead);
  // Closer together in a narrow panel, clear of the ×.
  tabs_.setTight(ToneBrowser::kPadX - LampTabs<Tab>::kPadX + tabs_.widthFor(false) > head.getRight() - close_.getWidth() - 14);
  tabs_.setTopLeftPosition(ToneBrowser::kPadX - LampTabs<Tab>::kPadX, head.getCentreY() - tabs_.getHeight() / 2);
  close_.setTopLeftPosition(head.getRight() - close_.getWidth() - 10, head.getCentreY() - close_.getHeight() / 2);
  front().setBounds(area);
}

}  // namespace t3k::ui
