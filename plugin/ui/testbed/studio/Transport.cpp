// The strip's transport and the views it runs under: captures and tests, over
// the real workstation (MockBackend::playAudio is its audio device).

#include <juce_gui_basics/juce_gui_basics.h>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"
#include "views/TransportBar.h"

namespace t3k::ui::testbed {

namespace {

using namespace drive;

const StudioScenarios scenarios{{
    {"studio-transport", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend& backend) {
       auto& studio = root.services().studio;
       studio.workstation().metronome.setCountInBars(0);
       studio.toggleRecord();
       backend.playAudio(7.3);
       wait(100);
     }},
    {"studio-narrow", "main-mono", R"({"width": 720, "height": 600})", [](PluginRoot&, MockBackend&) { wait(50); }},
}};

struct TransportTests : juce::UnitTest {
  TransportTests() : juce::UnitTest("Transport", "ui") {}

  void runTest() override {
    beginTest("space plays and stops, R records into a new session, Enter goes back");
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("studio-transport");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    ScaledHost host(backend, *scenario, fixtures.root);
    host.setSize(1280, 800);
    wait(50);
    auto& root = host.pluginRoot();
    auto& studio = root.services().studio;
    expect(studio.available());
    if (!studio.available()) return;
    studio.workstation().metronome.setCountInBars(0);
    const auto press = [&](const char* help) {
      clickByHelp(root, help);
      wait(20);
    };
    press("Play:");
    backend.playAudio(1.0);
    wait(60);
    expect(studio.isPlaying());
    expect(studio.position() > 40000);
    press("Play:");
    expect(!studio.isPlaying());
    press("Return to Start:");
    backend.playAudio(0.1);
    expectEquals(static_cast<int>(studio.position()), 0);

    press("Record:");
    backend.playAudio(2.0);
    wait(60);
    expect(studio.isRecording());
    expect(studio.sessionName().isNotEmpty());
    press("Record:");
    expect(!studio.isRecording());
    const auto data = studio.data();
    expect(data != nullptr && data->tracks.size() == 1 && data->tracks[0].clips.size() == 1);
    expect(studio.recentSessions().size() == 1);

    beginTest("undo in Track is the session's, elsewhere the rig's");
    root.showView(StudioView::track);
    root.undo();  // the recording
    expect(studio.data()->tracks.empty() || studio.data()->tracks[0].clips.empty());
    root.redo();
    expect(!studio.data()->tracks.empty() && studio.data()->tracks[0].clips.size() == 1);
    root.showView(StudioView::rig);
    root.undo();
    expect(studio.data()->tracks[0].clips.size() == 1);

    beginTest("each view keeps its place at every size, with and without the tray");
    for (const bool tray : {false, true}) {
      root.services().panels.setOpen(Panels::Id::tray, tray);
      for (const auto size : {juce::Point<int>(720, 440), juce::Point<int>(1280, 800), juce::Point<int>(2560, 1400)}) {
        host.setSize(size.x, size.y);
        for (const auto view : {StudioView::rig, StudioView::track, StudioView::lab, StudioView::stage, StudioView::rig}) {
          root.showView(view);
          expect(root.view() == view);
          expect((root.page() != nullptr) == (view != StudioView::rig));
          if (root.page() != nullptr) expect(root.page()->getBounds() == root.places().page);
          expect((root.tray() != nullptr) == tray);
        }
        auto* bar = find(root, [](juce::Component& c) { return dynamic_cast<TransportBar*>(&c) != nullptr; });
        expect(bar != nullptr && bar->getParentComponent()->getLocalBounds().contains(bar->getBounds()));
        expect(unnamedFocusables(root).isEmpty(), unnamedFocusables(root).joinIntoString(", "));
      }
    }

    beginTest("one drag of the tempo is one step to undo");
    const double before = studio.tempo().bpm;
    for (int i = 1; i <= 10; ++i) studio.setTempo({before + i, 4, 4}, "drag");
    expectEquals(studio.tempo().bpm, before + 10);
    expect(studio.undo());
    expectEquals(studio.tempo().bpm, before);
  }
};

TransportTests transportTests;

}  // namespace

}  // namespace t3k::ui::testbed
