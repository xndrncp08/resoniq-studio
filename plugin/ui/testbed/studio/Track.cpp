// The Track view: captures and tests, over the real workstation.

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"
#include "views/track/ClipView.h"
#include "views/track/Deck.h"
#include "views/track/Ruler.h"

namespace t3k::ui::testbed {

namespace {

using namespace drive;
using namespace track;

// Something recorded, stopped, and in view.
void record(PluginRoot& root, MockBackend& backend, double seconds) {
  auto& studio = root.services().studio;
  studio.workstation().metronome.setCountInBars(0);
  studio.toggleRecord();
  backend.playAudio(seconds);
  wait(60);
  studio.toggleRecord();
  wait(400);
}

const StudioScenarios scenarios{{
    {"track-empty", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend&) {
       root.showView(StudioView::track);
       wait(100);
     }},
    {"track-take", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend& backend) {
       root.showView(StudioView::track);
       record(root, backend, 9.0);
     }},
    {"track-recording", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend& backend) {
       root.showView(StudioView::track);
       auto& studio = root.services().studio;
       studio.workstation().metronome.setCountInBars(0);
       studio.toggleRecord();
       backend.playAudio(7.0);
       wait(800);
       backend.playAudio(0.3);
       wait(100);
     }},
}};

}  // namespace

}  // namespace t3k::ui::testbed
