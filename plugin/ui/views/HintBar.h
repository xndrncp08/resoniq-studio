// The status strip along the foot of the window: the transport, the help line
// for whatever is under the pointer, and at the right the engine's load and
// the zoom. With
// hints off in Settings the line is blank; the strip stays.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

#include "TransportBar.h"
#include "services/Services.h"
#include "widgets/ContextMenu.h"
#include "widgets/IconButton.h"

namespace t3k::ui {

class HintBar : public juce::Component, private HintBus::Listener, private Zoom::Listener {
public:
  explicit HintBar(Services& services);
  ~HintBar() override;

  void paint(juce::Graphics& g) override;
  void resized() override;

  // The MACROS key: the strip belongs to the rig, so the root answers it.
  std::function<void()> onToggleMacros;
  void setMacrosShown(bool shown);

private:
  // Audio-callback load, tabular in a fixed-width slot so the row doesn't
  // shimmy as digits change.
  class CpuReadout : public juce::Component, private MeterStore::Listener {
  public:
    explicit CpuReadout(MeterStore& meters);
    ~CpuReadout() override;
    void paint(juce::Graphics& g) override;
    // Static text "CPU", value "12 percent": readable by screen-reader
    // review, never focused, and no change events (it moves constantly).
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

  private:
    void cpuChanged() override { repaint(); }
    MeterStore& meters_;
  };
  // The zoom as a percentage; opens the menu of sizes.
  class ZoomLevel;
  class MacrosKey;

  void hintChanged() override { repaint(); }
  void zoomChanged() override;
  void openZoomMenu();

  Services& services_;
  std::unique_ptr<TransportBar> transport_;  // none in a plugin
  CpuReadout cpu_;
  IconButton out_, in_;
  std::unique_ptr<ZoomLevel> level_;
  std::unique_ptr<MacrosKey> macros_;
  std::unique_ptr<ContextMenu> menu_;
};

}  // namespace t3k::ui
