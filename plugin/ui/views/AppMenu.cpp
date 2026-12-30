#include "AppMenu.h"

#if JUCE_MAC

#include "PluginRoot.h"

namespace t3k::ui {

AppMenu::AppMenu(PluginRoot& root) : root_(root) {
  commands_.registerAllCommandsForTarget(this);
  commands_.setFirstCommandTarget(this);
  setApplicationCommandManagerToWatch(&commands_);
  juce::PopupMenu app;
  app.addCommandItem(&commands_, settings);
  app.addCommandItem(&commands_, setUp);
  setMacMainMenu(this, &app);
}

AppMenu::~AppMenu() {
  setMacMainMenu(nullptr);
  setApplicationCommandManagerToWatch(nullptr);
  commands_.setFirstCommandTarget(nullptr);
}

juce::PopupMenu AppMenu::getMenuForIndex(int index, const juce::String&) {
  static const std::vector<std::vector<int>> kMenus[] = {
      {{newRig, savePreset}, {newSession, openSession, exportSession}},
      {{undo, redo}},
      {{rig, track, lab, stage, tuner}, {library, inspector, console, practice}, {zoomIn, zoomOut, actualSize, fitWindow}, {fullScreen}},
      {{play, record, toStart}, {loop, metronome}},
      {{minimise}},
  };
  juce::PopupMenu menu;
  if (!juce::isPositiveAndBelow(index, static_cast<int>(std::size(kMenus)))) return menu;
  for (const auto& section : kMenus[index]) {
    menu.addSeparator();  // none before the first item
    for (const int command : section) menu.addCommandItem(&commands_, command);
  }
  return menu;
}

void AppMenu::getAllCommands(juce::Array<juce::CommandID>& commands) {
  for (int c = settings; c <= minimise; ++c) commands.add(c);
}

void AppMenu::getCommandInfo(juce::CommandID command, juce::ApplicationCommandInfo& info) {
  const auto& services = root_.services();
  const auto& state = services.chain.state();
  constexpr int cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier, ctrl = juce::ModifierKeys::ctrlModifier;
  const auto describe = [&](const juce::String& name, int key, int mods, bool ticked = false, bool enabled = true) {
    info.setInfo(name, name, "Studio", 0);
    info.setTicked(ticked);
    info.setActive(enabled);
    if (key != 0) info.addDefaultKeypress(key, juce::ModifierKeys(mods));
  };
  const auto [canUndo, canRedo] = root_.history();
  const auto panel = [&](Panels::Id id) { return services.panels.isOpen(id); };
  switch (command) {
    case settings: return describe(juce::String::fromUTF8("Settings\xe2\x80\xa6"), ',', cmd);
    case setUp: return describe(juce::String::fromUTF8("Plug In\xe2\x80\xa6"), 'u', cmd, root_.setup() != nullptr);
    case newRig: return describe("New Rig", 'n', cmd, false, !state.atDefault);
    case savePreset: return describe(juce::String::fromUTF8("Save Preset\xe2\x80\xa6"), 's', cmd);
    case newSession: return describe("New Session", 'n', cmd | shift);
    case openSession: return describe(juce::String::fromUTF8("Open Session\xe2\x80\xa6"), 'o', cmd);
    case exportSession: return describe(juce::String::fromUTF8("Export\xe2\x80\xa6"), 'e', cmd, false, services.studio.data() != nullptr);
    case undo: return describe("Undo", 'z', cmd, false, canUndo);
    case redo: return describe("Redo", 'z', cmd | shift, false, canRedo);
    case rig: return describe("Rig", '1', cmd, root_.view() == StudioView::rig && !root_.tunerShown());
    case track: return describe("Track", '2', cmd, root_.view() == StudioView::track);
    case lab: return describe("Lab", '3', cmd, root_.view() == StudioView::lab);
    case stage: return describe("Stage", '4', cmd, root_.view() == StudioView::stage);
    // Space, R and Enter do the same with nothing focused (PluginRoot::transportKey).
    case play: return describe(services.studio.isPlaying() ? "Stop" : "Play", 'p', cmd);
    case record: return describe("Record", 'r', cmd, services.studio.isRecording());
    case toStart: return describe("Return to Start", juce::KeyPress::returnKey, cmd);
    case loop: return describe("Loop", 'l', cmd | shift, services.studio.workstation().loop().on);
    case metronome: return describe("Metronome", 'm', cmd | shift, services.studio.workstation().metronome.isOn());
    case practice: return describe("Practice Tray", 'j', cmd, panel(Panels::Id::tray));
    case tuner: return describe("Tuner", 't', cmd, root_.tunerShown());
    case library: return describe("Library", 'l', cmd, panel(Panels::Id::library));
    case inspector: return describe("Inspector", 'i', cmd, panel(Panels::Id::inspector));
    case console: return describe("Full Console", 'k', cmd, panel(Panels::Id::console));
    case zoomIn: return describe("Zoom In", '+', cmd, false, services.zoom.factor() < Zoom::kMost);
    case zoomOut: return describe("Zoom Out", '-', cmd, false, services.zoom.factor() > Zoom::kLeast);
    case actualSize: return describe("Actual Size", '0', cmd);
    case fitWindow: return describe("Fit to Window", '9', cmd, services.zoom.fitsWindow());
    case fullScreen: {
      const auto* peer = root_.getPeer();
      return describe(peer != nullptr && peer->isFullScreen() ? "Exit Full Screen" : "Enter Full Screen", 'f', cmd | ctrl, false,
                      services.shell.canFillScreen());
    }
    case minimise: return describe("Minimise", 'm', cmd);
    default: break;
  }
}

bool AppMenu::perform(const InvocationInfo& info) {
  auto& services = root_.services();
  // A panel of the rig is asked for: bring the rig to the front with it.
  const auto toggle = [&](Panels::Id id) {
    const bool covered = root_.view() != StudioView::rig || root_.settings() != nullptr;
    root_.closeSettings();
    root_.showView(StudioView::rig);
    services.panels.setOpen(id, covered || !services.panels.isOpen(id));
  };
  switch (info.commandID) {
    case settings: root_.openSettings(); return true;
    case setUp: root_.setSetupShown(true); return true;
    case newRig: root_.presetBar().startNew(); return true;
    case savePreset:
      root_.closeSettings();
      if (root_.view() == StudioView::stage) root_.showView(StudioView::rig);
      root_.presetBar().openSavePanel();
      return true;
    case newSession:
    case openSession:
    case exportSession:
      root_.closeSettings();
      root_.setTunerShown(false);
      root_.showView(StudioView::track);
      if (auto* page = root_.frontPage())
        page->sessionCommand(info.commandID == newSession ? Page::Session::create : info.commandID == openSession ? Page::Session::open : Page::Session::exportIt);
      return true;
    case undo: root_.undo(); return true;
    case redo: root_.redo(); return true;
    case rig:
      root_.closeSettings();
      root_.setTunerShown(false);
      root_.showView(StudioView::rig);
      return true;
    case track:
    case lab:
    case stage:
      root_.closeSettings();
      root_.setTunerShown(false);
      root_.showView(info.commandID == track ? StudioView::track : info.commandID == lab ? StudioView::lab : StudioView::stage);
      return true;
    case play: services.studio.togglePlay(); return true;
    case record: services.studio.toggleRecord(); return true;
    case toStart: services.studio.toStart(); return true;
    case loop: services.studio.toggleLoop(); return true;
    case metronome: services.studio.workstation().metronome.setOn(!services.studio.workstation().metronome.isOn()); return true;
    case practice: services.panels.toggle(Panels::Id::tray); return true;
    case tuner:
      root_.closeSettings();
      if (root_.view() == StudioView::stage) root_.showView(StudioView::rig);
      root_.setTunerShown(!root_.tunerShown());
      return true;
    case library: toggle(Panels::Id::library); return true;
    case inspector: toggle(Panels::Id::inspector); return true;
    case console: toggle(Panels::Id::console); return true;
    case zoomIn: services.zoom.step(1); return true;
    case zoomOut: services.zoom.step(-1); return true;
    case actualSize: services.zoom.actualSize(); return true;
    case fitWindow: services.zoom.fitWindow(); return true;
    case fullScreen: services.shell.toggleFillScreen(); return true;
    case minimise:
      if (auto* peer = root_.getPeer()) peer->setMinimised(true);
      return true;
    default: return false;
  }
}

}  // namespace t3k::ui

#endif
