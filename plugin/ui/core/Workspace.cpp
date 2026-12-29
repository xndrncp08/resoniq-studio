#include "Workspace.h"

#include <algorithm>

namespace t3k::ui::workspace {

Places arrange(const Room& room) {
  Places p;
  juce::Rectangle<int> area(room.width, room.height);
  p.rail = area.removeFromTop(kRail);
  p.strip = area.removeFromBottom(kStrip);
  if (room.banner) p.banner = area.removeFromTop(kBanner);
  p.body = area;
  const int tray = room.trayOpen ? kTray : 0;
  p.consoleFolded = !room.consoleOpen || (tray > 0 && area.getHeight() - tray - kConsole < kBenchLow);
  p.console = area.removeFromBottom(p.consoleFolded ? kConsoleFolded : kConsole);
  p.tray = area.removeFromBottom(tray);
  p.page = area;

  int library = room.libraryOpen ? juce::jlimit(kLibrary.least, kLibrary.most, room.libraryWidth) : 0;
  int inspector = room.inspectorOpen ? juce::jlimit(kInspector.least, kInspector.most, room.inspectorWidth) : 0;

  // What the bench is short of, taken from the panels down to their least.
  const auto give = [&](int& width, int least) {
    const int over = library + inspector + kBenchMin - area.getWidth();
    if (width > 0 && over > 0) width = std::max(least, width - over);
  };
  give(library, kLibrary.least);
  give(inspector, kInspector.least);
  const auto fits = [&] { return library + inspector + kBenchMin <= area.getWidth(); };
  // Both do not fit: the library floats, as it is there to pick from and be
  // put away; then the inspector.
  if (!fits() && library > 0) {
    p.libraryFloats = true;
    library = 0;
    if (inspector > 0)
      inspector = std::min(juce::jlimit(kInspector.least, kInspector.most, room.inspectorWidth),
                           std::max(kInspector.least, area.getWidth() - kBenchMin));
  }
  if (!fits() && inspector > 0) {
    p.inspectorFloats = true;
    inspector = 0;
  }
  p.bench = area.withTrimmedLeft(library).withTrimmedRight(inspector);
  const auto floating = [&](int width, const Panel& limits) {
    return std::min(juce::jlimit(limits.least, limits.most, width), p.bench.getWidth() - kFloatGap);
  };
  if (room.libraryOpen)
    p.library = area.withWidth(p.libraryFloats ? floating(room.libraryWidth, kLibrary) : library);
  if (room.inspectorOpen)
    p.inspector = area.removeFromRight(p.inspectorFloats ? floating(room.inspectorWidth, kInspector) : inspector);
  return p;
}

}  // namespace t3k::ui::workspace
