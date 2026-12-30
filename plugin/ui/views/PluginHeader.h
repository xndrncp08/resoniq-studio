// The rail along the top. Left: the library's switch, Studio's mark and the
// views. Middle: the program window, a dark display with the preset and its
// four snapshots. Right: undo/redo, tuner, the account and the inspector's
// switch. A narrow rail drops the snapshots' names, then shortens the
// preset's, then drops the mark.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AccountMenu.h"
#include "PresetBar.h"
#include "ViewTabs.h"
#include "gallery/RigStrip.h"
#include "services/Services.h"
#include "widgets/IconButton.h"
#include "widgets/AccessibleGroup.h"

namespace t3k::ui {

class PluginHeader : public juce::Component, private ChainStore::Listener, private ToneSession::Listener, private Studio::Listener {
public:
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::ignoredHandler(*this); }
  explicit PluginHeader(Services& services);
  ~PluginHeader() override;

  PresetBar& presetBar() { return presetBar_; }

  ViewTabs& views() { return views_; }
  void setTunerShown(bool shown);
  void focusTunerButton() { if (tuner_.isShowing()) tuner_.grabKeyboardFocus(); }
  void focusAccount() { if (account_.isShowing()) account_.grabKeyboardFocus(); }

  void setPanels(bool library, bool inspector);
  void focusLibraryButton() { if (library_.isShowing()) library_.grabKeyboardFocus(); }

  // Whether there is a step to undo and one to redo, in the view in front.
  std::function<std::pair<bool, bool>()> history;
  void syncHistory();

  std::function<void()> onToggleLibrary, onToggleInspector;
  std::function<void(bool show)> onToggleTuner;
  std::function<void()> onUndo, onRedo, onOpenSettings, onLogin, onLogout;

  void paint(juce::Graphics& g) override;
  void resized() override;
  void childBoundsChanged(juce::Component* child) override;  // the snapshots' names

private:
  void chainChanged(const ChainState&) override { syncHistory(); }
  void studioChanged() override { syncHistory(); }
  // Signed in / out, or the identity refreshed: the account pill's menu
  // and avatar follow the session.
  void sessionChanged() override;

  Services& services_;
  juce::String avatarUrl_;
  IconButton library_, inspector_;
  ViewTabs views_;
  PresetBar presetBar_;
  RigStrip snapshots_;
  juce::Rectangle<int> window_, mark_;
  bool layingOut_ = false;
  IconButton tuner_;
  IconButton undo_{Icon::Undo2, 28};
  IconButton redo_{Icon::Redo2, 28};
  AccountMenu account_;
  // Undo/redo, tuner, account and the inspector: one group for screen
  // readers and the group keys, the preset bar being another.
  a11y::AccessibleGroup tools_{"Toolbar", true};
  bool tunerShown_ = false;
};

}  // namespace t3k::ui
