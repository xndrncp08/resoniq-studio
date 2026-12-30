// The app's own menu bar on the Mac: what the window's rail, panels and zoom
// do, where a Mac app is expected to list it with its shortcuts. The plugin
// never has one; the bar is its host's.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_MAC

namespace t3k::ui {

class PluginRoot;

class AppMenu : public juce::MenuBarModel, public juce::ApplicationCommandTarget {
public:
  enum Command {
    settings = 1,
    setUp,
    newRig,
    savePreset,
    undo,
    redo,
    rig,
    track,
    lab,
    stage,
    tuner,
    library,
    inspector,
    console,
    zoomIn,
    zoomOut,
    actualSize,
    fitWindow,
    fullScreen,
    practice,
    play,
    record,
    toStart,
    loop,
    metronome,
    newSession,
    openSession,
    exportSession,
    minimise
  };

  explicit AppMenu(PluginRoot& root);
  ~AppMenu() override;

  // MenuBarModel
  juce::StringArray getMenuBarNames() override { return {"File", "Edit", "View", "Transport", "Window"}; }
  juce::PopupMenu getMenuForIndex(int index, const juce::String& name) override;
  void menuItemSelected(int, int) override {}

  // ApplicationCommandTarget
  juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
  void getAllCommands(juce::Array<juce::CommandID>& commands) override;
  void getCommandInfo(juce::CommandID command, juce::ApplicationCommandInfo& info) override;
  bool perform(const InvocationInfo& info) override;

private:
  PluginRoot& root_;
  juce::ApplicationCommandManager commands_;
};

}  // namespace t3k::ui

#endif
