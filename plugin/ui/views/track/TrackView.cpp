#include "core/Paint.h"
#include "views/Page.h"

namespace t3k::ui {

namespace {

class TrackView : public Page {
public:
  explicit TrackView(Services&) { setTitle("Track"); }
  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kPanelBg);
    paint::panelHeading(g, getLocalBounds().reduced(16).removeFromTop(16), "Track");
  }
};

}  // namespace

std::unique_ptr<Page> makeTrackView(Services& services) { return std::make_unique<TrackView>(services); }

}  // namespace t3k::ui
