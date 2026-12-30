// First launch: plugging in. Captures and tests.

#include <juce_gui_basics/juce_gui_basics.h>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"
#include "views/SetupView.h"

namespace t3k::ui::testbed {

namespace {

using namespace drive;

// A scenario on an interface, after its other properties.
juce::String with(const char* more, const char* hears, const char* mic = "granted") {
  return juce::String(R"({%MORE%"device": {"deviceTypes": ["CoreAudio"], "currentType": "CoreAudio", "separateIO": true,
    "inputDevices": ["MacBook Air Microphone", "GX-1"], "outputDevices": ["MacBook Air Speakers", "GX-1"],
    "inputDevice": "GX-1", "outputDevice": "GX-1", "deviceOpen": true,
    "inputChannels": [{"index": 0, "name": "Input 1", "active": true}], "outputPairs": [], "activeOutputPair": -1,
    "sampleRates": [48000], "sampleRate": 48000, "bufferSizes": [128], "bufferSize": 128, "hearYourself": %HEARS%,
    "feedbackRisk": false, "micPermission": "%MIC%"}})")
      .replace("%MORE%", more)
      .replace("%HEARS%", hears)
      .replace("%MIC%", mic);
}

const auto show = [](PluginRoot& root, MockBackend&) {
  root.setSetupShown(true);
  wait(900);
};

const StudioScenarios scenarios{{
    {"studio-setup", "main-mono", with("", "true"), show},
    {"studio-setup-narrow", "main-mono", with(R"("width": 720, "height": 440, )", "false"), show},
    {"studio-setup-wide", "main-pedals", with(R"("width": 2056, "height": 1290, )", "true", "denied"), show},
    {"studio-first-run", "main-empty",
     with(R"("firstRun": true, "presets": [{"id": "f1", "name": "Rat into Twin", "factory": true},
                                           {"id": "f2", "name": "Matchless Crunch", "factory": true}], )", "false"),
     nullptr},
}};

struct SetupTests : juce::UnitTest {
  SetupTests() : juce::UnitTest("Set up", "ui") {}

  void runTest() override {
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto run = [&](const char* id, const std::function<void(PluginRoot&, ScaledHost&)>& check) {
      const auto* scenario = fixtures.find(id);
      expect(scenario != nullptr);
      if (scenario == nullptr) return;
      MockBackend backend(scenario->data);
      ScaledHost host(backend, *scenario, fixtures.root);
      host.setSize(1280, 800);
      wait(80);
      check(host.pluginRoot(), host);
    };

    beginTest("an empty bench is met by the set-up, with a rig on it, once");
    run("studio-first-run", [&](PluginRoot& root, ScaledHost&) {
      expect(root.setup() != nullptr);
      const auto& preset = root.services().chain.state().preset;
      expect(preset && preset->name == "Matchless Crunch");
      auto* start = find(root, [](juce::Component& c) { return c.getTitle() == "Start playing" || c.getName() == "Start playing"; });
      expect(start != nullptr);
      if (start != nullptr) click(root, *start);
      wait(50);
      expect(root.setup() == nullptr);
      expect(root.services().prefs.getBool("studio.setUp", false));
    });

    beginTest("it stays out of a plugin's way and of a bench with gear on it");
    run("studio-transport", [&](PluginRoot& root, ScaledHost&) { expect(root.setup() == nullptr); });

    beginTest("nothing is cut off or unnamed at any size, and Skip leaves");
    run("studio-setup", [&](PluginRoot& root, ScaledHost& host) {
      root.setSetupShown(true);
      auto* view = root.setup();
      expect(view != nullptr);
      if (view == nullptr) return;
      for (const auto size : {juce::Point<int>(720, 440), juce::Point<int>(960, 600), juce::Point<int>(1280, 800), juce::Point<int>(2560, 1400)}) {
        host.setSize(size.x, size.y);
        juce::Array<juce::Component*> shown;
        for (auto* child : view->getChildren())
          if (child->isVisible()) shown.add(child);
        for (auto* child : shown) {
          expect(view->getLocalBounds().contains(child->getBounds()), child->getTitle() + " at " + juce::String(size.x));
          for (auto* inner : child->getChildren())
            if (inner->isVisible())
              expect(child->getLocalBounds().contains(inner->getBounds()) && !inner->getBounds().isEmpty(), inner->getTitle() + " at " + juce::String(size.x));
          for (auto* other : shown)
            expect(child == other || !child->getBounds().intersects(other->getBounds()), child->getTitle() + " on " + other->getTitle());
        }
        expect(unnamedFocusables(root).isEmpty(), unnamedFocusables(root).joinIntoString(", "));
      }
      if (auto* skip = find(root, [](juce::Component& c) { return c.getName() == "Skip"; })) click(root, *skip);
      wait(20);
      expect(root.setup() == nullptr);
    });
  }
};

SetupTests setupTests;

}  // namespace

}  // namespace t3k::ui::testbed
