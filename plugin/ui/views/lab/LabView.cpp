#include "core/Paint.h"
#include "views/Page.h"

namespace t3k::ui {

namespace {

class LabView : public Page {
public:
  explicit LabView(Services&) { setTitle("Lab"); }
  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kPanelBg);
    paint::panelHeading(g, getLocalBounds().reduced(16).removeFromTop(16), "Lab");
  }
};

}  // namespace

std::unique_ptr<Page> makeLabView(Services& services) { return std::make_unique<LabView>(services); }

}  // namespace t3k::ui
