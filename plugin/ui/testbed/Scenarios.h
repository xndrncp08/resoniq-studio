// The scenario table: fixtures/scenarios.json (one mock backend state per
// screen the UI can show) plus the drive steps (clicks, hovers, scrolls)
// that take the UI from that state to the screen being captured.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace t3k::ui {
class PluginRoot;
}

namespace t3k::ui::testbed {

class MockBackend;

struct Scenario {
  juce::String id;
  juce::var data;  // the scenario's entry (chain, device, auth, api, ...)
  bool hasDrive = false;

  bool hints() const { return static_cast<bool>(data.getProperty("hints", true)); }
  bool banner() const { return static_cast<bool>(data.getProperty("banner", false)); }
  int settleMs() const { return static_cast<int>(data.getProperty("settle", 400)); }
  double zoom() const { return static_cast<double>(data.getProperty("zoom", 1.0)); }
  // The window's size.
  int width() const { return static_cast<int>(data.getProperty("width", 1280)); }
  int height() const { return static_cast<int>(data.getProperty("height", 800)); }
};

struct Fixtures {
  juce::var root;  // whole scenarios.json
  std::vector<Scenario> scenarios;

  static Fixtures load(const juce::File& scenariosJson);
  const Scenario* find(const juce::String& id) const;
};

// A drive step runs against the live root + mock after the scenario has
// settled, then the capture waits `settle` again. Null when the scenario
// has no drive (the capture table flags ids whose `hasDrive` says it needs
// one).
using Drive = std::function<void(PluginRoot&, MockBackend&)>;
const Drive* driveFor(const juce::String& scenarioId);

// A scenario that is another one's state with some of it changed, in the app
// (the base entries are mostly a plugin's). Each area of
// the interface keeps its own beside its tests, in studio/<Area>.cpp, as a
// static StudioScenarios; Fixtures::load and driveFor know them all.
struct StudioScenario {
  const char* id;
  const char* base;       // an id in scenarios.json
  juce::String overrides;  // a JSON object laid over the base's entry
  Drive drive;
};
struct StudioScenarios {
  explicit StudioScenarios(std::vector<StudioScenario> added);
  static std::vector<StudioScenario>& all();
};

}  // namespace t3k::ui::testbed
