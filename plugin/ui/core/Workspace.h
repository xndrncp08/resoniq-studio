// Where everything in the window goes, worked out from the room there is.
//
//   +----------------------- rail -----------------------+
//   | library |            bench            | inspector  |
//   +----------------------- tray -----------------------+
//   +---------------------- console ---------------------+
//   +----------------------- strip ----------------------+
//
// All sizes are in interface points: window points divided by the zoom, so a
// larger window or a smaller zoom means more room, never larger parts. The
// side panels stand beside the bench while it keeps kBenchMin; without that
// room they give up width first and then float over the bench. A pure
// function: every size the window can take is checked in the self-tests.
#pragma once

#include <juce_graphics/juce_graphics.h>

namespace t3k::ui::workspace {

// The least the interface is laid out in. A window with less room than this
// at its zoom scrolls (views/RootViewport.h).
inline constexpr int kMinWidth = 720, kMinHeight = 440;
// What Fit to Window keeps in view: both panels open beside a roomy bench.
inline constexpr int kFitWidth = 1200, kFitHeight = 740;
// A new window.
inline constexpr int kDefaultWidth = 1280, kDefaultHeight = 800;

inline constexpr int kRail = 52, kStrip = 34, kBanner = 44;
inline constexpr int kConsole = 124, kConsoleFolded = 34;
inline constexpr int kBenchMin = 420;
// The practice tray slides up over the console. In a low window the console
// folds to make room for it.
inline constexpr int kTray = 204, kBenchLow = 180;

struct Panel {
  int least, preferred, most;
};
inline constexpr Panel kLibrary{264, 320, 640}, kInspector{312, 356, 560};
// A floating panel leaves this much of the bench to click on.
inline constexpr int kFloatGap = 56;

struct Room {
  int width = 0, height = 0;
  bool libraryOpen = false, inspectorOpen = false, consoleOpen = true;
  int libraryWidth = kLibrary.preferred, inspectorWidth = kInspector.preferred;
  bool banner = false, trayOpen = false;
};

struct Places {
  juce::Rectangle<int> rail, banner, library, inspector, bench, tray, console, strip;
  // The bench with both panels' room: where a view other than the rig goes.
  juce::Rectangle<int> page;
  // Everything between the rail (and banner) and the strip, for the screens
  // that cover the workspace.
  juce::Rectangle<int> body;
  bool libraryFloats = false, inspectorFloats = false, consoleFolded = false;
};

Places arrange(const Room& room);

}  // namespace t3k::ui::workspace
