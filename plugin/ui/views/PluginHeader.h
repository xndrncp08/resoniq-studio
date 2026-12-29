// Full-width top bar: Studio's mark, the views, preset controls, tuner,
// undo/redo and the account menu.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AccountMenu.h"
#include "PresetBar.h"
#include "ViewTabs.h"
#include "core/Design.h"
#include "services/Services.h"
#include "widgets/IconButton.h"
#include "widgets/AccessibleGroup.h"

namespace t3k::ui {

class PluginHeader : public juce::Component, private ChainStore::Listener, private ToneSession::Listener {
public:
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::ignoredHandler(*this); }
  static constexpr int kHeight = design::kHeaderHeight;

  explicit PluginHeader(Services& services);
  ~PluginHeader() override;

  PresetBar& presetBar() { return presetBar_; }

  ViewTabs& views() { return views_; }
  void setTunerShown(bool shown);
  void focusTunerButton() { if (tuner_.isShowing()) tuner_.grabKeyboardFocus(); }
  void focusAccount() { if (account_.isShowing()) account_.grabKeyboardFocus(); }

  std::function<void(bool show)> onToggleTuner;
  std::function<void()> onUndo, onRedo, onOpenSettings, onLogin, onLogout;

  void paint(juce::Graphics& g) override;
  void resized() override;

private:
  void chainChanged(const ChainState& state) override;
  // Signed in / out, or the identity refreshed: the account pill's menu
  // and avatar follow the session.
  void sessionChanged() override;

  Services& services_;
  juce::String avatarUrl_;
  ViewTabs views_;
  PresetBar presetBar_;
  IconButton tuner_;
  IconButton undo_{Icon::Undo2, 28};
  IconButton redo_{Icon::Redo2, 28};
  AccountMenu account_;
  // Tuner, undo/redo and account: one group for screen
  // readers and the group keys, the preset bar being another.
  a11y::AccessibleGroup tools_{"Toolbar", true};
  bool tunerShown_ = false;
};

}  // namespace t3k::ui
