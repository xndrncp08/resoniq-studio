#include "core/Paint.h"
#include "views/Page.h"

namespace t3k::ui {

namespace {

class PracticeTray : public Page {
public:
  explicit PracticeTray(Services&) { setTitle("Practice"); }
  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kPanelBg);
    paint::panelHeading(g, getLocalBounds().reduced(16).removeFromTop(16), "Practice");
  }
};

}  // namespace

std::unique_ptr<Page> makePracticeTray(Services& services) { return std::make_unique<PracticeTray>(services); }

}  // namespace t3k::ui
