// The library's pedal shelf: its captures and its tests.

#include <juce_gui_basics/juce_gui_basics.h>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"
#include "views/browser/Library.h"

namespace t3k::ui::testbed {

namespace {

using namespace drive;

const StudioScenarios scenarios{{
    {"library-pedals", "main-mono", "{}",
     [](PluginRoot& root, MockBackend&) {
       root.setBrowserShown(true);
       clickByHelp(root, "Pedals:");
       wait(200);
       if (auto* pedal = byHelpPrefix(root, "Overdrive:")) hoverAt(root, *pedal, pedal->getLocalBounds().getCentre());
     }},
    {"library-carry", "main-stereo", "{}",
     [](PluginRoot& root, MockBackend&) {
       root.setBrowserShown(true);
       clickByHelp(root, "Pedals:");
       wait(100);
       const auto bench = root.places().bench;
       if (auto* pedal = byHelpPrefix(root, "Fuzz:"))
         drag(root, *pedal, [bench] { return bench.getRelativePoint(0.42f, 0.34f); }, /*release=*/false);
     }},
}};

// The library's pedals, on the real root view.
struct ShelfTests : juce::UnitTest {
  ShelfTests() : juce::UnitTest("Pedal shelf", "ui") {}

  void runTest() override {
    beginTest("every pedal is on the shelf once, with a name and a way to the keyboard");
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("library-pedals");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    ScaledHost host(backend, *scenario, fixtures.root);
    drive::wait(100);
    auto& root = host.pluginRoot();
    auto& services = root.services();
    services.panels.setOpen(Panels::Id::inspector, true);
    services.panels.setOpen(Panels::Id::library, true);
    const auto chain = [&] {
      juce::StringArray names;
      for (const auto& item : services.chain.state().chain)
        names.add(item.isInsert ? juce::String("-") : item.fx ? juce::String(item.fx->spec->id) : juce::String("tone"));
      return names.joinIntoString(" ");
    };
    const auto inspected = [&] {
      auto* panel = dynamic_cast<Inspector*>(drive::find(root, [](juce::Component& c) { return dynamic_cast<Inspector*>(&c) != nullptr; }));
      return panel != nullptr ? panel->blockId() : std::string();
    };
    const auto pedal = [&](const juce::String& name) { return drive::byHelpPrefix(root, name + ":"); };

    drive::clickByHelp(root, "Pedals:");
    drive::wait(50);
    auto* shelf = drive::find(root, [](juce::Component& c) { return dynamic_cast<PedalShelf*>(&c) != nullptr; });
    expect(shelf != nullptr);
    if (shelf == nullptr) return;
    juce::StringArray shelved;
    const std::function<void(juce::Component&)> collect = [&](juce::Component& c) {
      if (dynamic_cast<Clickable*>(&c) != nullptr) shelved.add(c.getTitle());
      for (auto* child : c.getChildren()) collect(*child);
    };
    collect(*shelf);
    expectEquals(shelved.size(), kNumFxKinds);
    for (int i = 0; i < kNumFxKinds; ++i) expect(shelved.contains(fxSpec(static_cast<FxKind>(i)).name), fxSpec(static_cast<FxKind>(i)).name);
    expect(drive::unnamedFocusables(root).isEmpty());

    beginTest("a click lands in the slot that asked, and the inspector turns to it");
    expectEquals(chain(), juce::String("tone tone tone - -"));
    services.loadFlow.select(ChainSide::left, services.chain.state().chain.back().blockId);
    drive::click(root, *pedal("Fuzz"));
    drive::wait(50);
    expectEquals(chain(), juce::String("tone tone tone - fuzz -"));
    expect(root.browserShown(), "a docked library stays");
    expect(inspected() == services.chain.state().chain[4].blockId);

    beginTest("a pedal let go between two blocks goes between them");
    // A point of a tile, wherever it is by now; the last one once it is gone.
    const auto over = [&](std::string blockId, float across) {
      return [&root, blockId, across, last = juce::Point<int>()]() mutable {
        auto* tile = drive::find(root, [&](juce::Component& c) {
          auto* t = dynamic_cast<GalleryTile*>(&c);
          return t != nullptr && t->blockId() == blockId;
        });
        if (tile != nullptr) last = root.getLocalArea(tile, tile->getLocalBounds()).getRelativePoint(across, 0.5f);
        return root.places().bench.reduced(8).getConstrainedPoint(last);
      };
    };
    const auto first = services.chain.state().chain.front().blockId;
    drive::drag(root, *pedal("Chorus"), over(first, 0.25f));
    expectEquals(chain(), juce::String("chorus tone tone tone - fuzz -"));
    drive::drag(root, *pedal("Delay"), over(first, 0.9f));
    expectEquals(chain(), juce::String("chorus tone delay tone tone - fuzz -"));

    beginTest("held at the edge it scrolls to a free slot and takes it; off the bench nothing happens");
    const auto slot = services.chain.state().chain[5].blockId;
    drive::drag(root, *pedal("Reverb"), over(slot, 0.8f));
    expectEquals(chain(), juce::String("chorus tone delay tone tone reverb fuzz -"));
    drive::drag(root, *pedal("Reverb"), [&] { return juce::Point<int>(root.getWidth() / 2, 10); });
    expectEquals(chain(), juce::String("chorus tone delay tone tone reverb fuzz -"));

    beginTest("a floating library is out of the way of what is carried from it");
    host.setSize(900, 600);
    expect(root.places().libraryFloats);
    auto* boost = pedal("Boost");
    const auto gap = juce::Point<int>(root.places().library.getRight() + 20, root.places().bench.getCentreY());
    drive::drag(root, *boost, [&] { return gap; }, /*release=*/false);
    expect(drive::find(root, [](juce::Component& c) { return dynamic_cast<Library*>(&c) != nullptr && c.getAlpha() == 0.0f; }) != nullptr);
    drive::drag(root, *boost, [&] { return gap; });
    drive::wait(50);
    expect(chain().contains("boost"), chain());
    expect(!root.browserShown(), "and goes once it has landed");

    beginTest("the tab is remembered, and a swap is on the tones whatever it was");
    root.setBrowserShown(true);
    expect(pedal("Boost") != nullptr);
    services.panels.setOpen(Panels::Id::library, false);
    services.loadFlow.onBrowse(true);
    expect(pedal("Boost") == nullptr && drive::find(root, [](juce::Component& c) { return dynamic_cast<ToneBrowser*>(&c) != nullptr; }) != nullptr);
  }
};

ShelfTests shelfTests;

}  // namespace

}  // namespace t3k::ui::testbed
