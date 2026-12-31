// The library panel beside the bench: what can go on it. Three tabs, TONE3000's
// tones, Studio's own pedals and the player's saved groups, and the × that puts
// the panel away. The tab is remembered; only the one that is up exists.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

#include "PedalShelf.h"
#include "ToneBrowser.h"
#include "views/rig/GroupShelf.h"
#include "widgets/IconButton.h"
#include "widgets/LampTabs.h"

namespace t3k::ui {

class Library : public a11y::AccessibleGroup {
public:
  enum class Tab { tones, pedals, groups };
  static constexpr int kHead = 40;

  explicit Library(Services& services);

  std::function<void()> onClose;
  // The tone browser's (see there).
  std::function<void()> onSignIn, onSearchByAudio;
  // The pedal shelf's (see there); onPick comes once its click has unwound.
  std::function<void(const FxSpec&)> onPick, onLetGo;
  std::function<void(const FxSpec&, const juce::MouseEvent&)> onCarry;
  // The groups', in the same way.
  std::function<void(const Groups::Group&)> onPickGroup, onLetGoGroup;
  std::function<void(const Groups::Group&, const juce::MouseEvent&)> onCarryGroup;

  void showTab(Tab tab);
  // The tones as the browser state has them now (a swap moves it).
  void showTones();
  // The tones, while their tab is up.
  ToneBrowser* tones() { return tones_.get(); }
  // What the tab shows, for the keyboard to go into.
  juce::Component& front();
  DragScroller& scroller() { return pedals_ != nullptr ? pedals_->scroller() : groups_ != nullptr ? groups_->scroller() : tones_->scroller(); }

  void paint(juce::Graphics& g) override;
  void resized() override;

private:
  Services& services_;
  LampTabs<Tab> tabs_;
  IconButton close_{Icon::X, 24, 14};
  std::unique_ptr<ToneBrowser> tones_;
  std::unique_ptr<PedalShelf> pedals_;
  std::unique_ptr<GroupShelf> groups_;
};

}  // namespace t3k::ui
