// The practice tray: captures and tests, over the real workstation
// (MockBackend::playAudio is its audio device).

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"

namespace t3k::ui::testbed {

namespace {

using namespace drive;
using LoopState = Practice::LoopState;

// A song of its own making: chords that swell and fade, with a beat on them.
juce::File makeSong(const juce::File& file, double seconds = 90.0) {
  constexpr double kRate = 24000.0;
  file.deleteFile();
  std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
  auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(kRate).withNumChannels(1).withBitsPerSample(16));
  juce::AudioBuffer<float> block(1, static_cast<int>(kRate));
  for (int second = 0; second < static_cast<int>(seconds); ++second) {
    const double loud = 0.25 + 0.55 * std::abs(std::sin(second * 0.23)) * (second / 16 % 2 == 0 ? 0.6 : 1.0);
    for (int i = 0; i < block.getNumSamples(); ++i) {
      const double t = i / kRate, beat = std::fmod(t * 2.0, 1.0);
      block.setSample(0, i, static_cast<float>(loud * (0.5 * std::exp(-4.0 * beat) + 0.3) * std::sin(juce::MathConstants<double>::twoPi * 220.0 * t)));
    }
    writer->writeFromAudioSampleBuffer(block, 0, block.getNumSamples());
  }
  return file;
}

juce::File song() {
  static const juce::TemporaryFile folder;
  static const auto file = [] {
    folder.getFile().createDirectory();
    return makeSong(folder.getFile().getChildFile("Slow blues in A.wav"));
  }();
  return file;
}

void openTray(PluginRoot& root) {
  root.services().panels.setOpen(Panels::Id::tray, true);
  wait(260);
}

// As much of the audio as one frame of the interface is apart, so that both see
// the same moments.
void playAlong(MockBackend& backend, double seconds) {
  for (double done = 0.0; done < seconds; done += 0.04) {
    backend.playAudio(0.04);
    wait(34);
  }
}

// Everything in use at once.
void perform(PluginRoot& root, MockBackend& backend) {
  auto& services = root.services();
  auto& practice = services.practice;
  practice.openSong(song());
  openTray(root);
  wait(300);
  auto marked = practice.song();
  marked.loopStart = 32.0;
  marked.loopEnd = 48.0;
  marked.loopOn = true;
  marked.speed = 0.8;
  practice.setSong(marked);
  practice.seekSong(32.0);
  services.studio.workstation().metronome.setOn(true);
  services.studio.workstation().drums.setOn(true);
  practice.setBarQuantise(true);
  services.studio.togglePlay();
  practice.playSong();
  practice.stomp();
  playAlong(backend, 2.1);
  practice.stomp();
  playAlong(backend, 0.4);
  practice.selectLoop(1);
  practice.stomp();
  playAlong(backend, 2.2);
  practice.stomp();
  playAlong(backend, 0.6);
  practice.selectLoop(0);
  playAlong(backend, 0.3);
}

// isShowing() also asks for a window, and the tests have none.
bool isShown(const juce::Component& c) {
  return c.isVisible() && (c.getParentComponent() == nullptr || isShown(*c.getParentComponent()));
}

// The first shown button a screen reader calls that, or whose name begins so.
juce::Button* titled(juce::Component& root, const juce::String& title) {
  auto* hit = find(root, [&](juce::Component& c) {
    return isShown(c) && dynamic_cast<juce::Button*>(&c) != nullptr && (c.getTitle() == title || c.getTitle().startsWith(title + ","));
  });
  return dynamic_cast<juce::Button*>(hit);
}
void clickTitled(PluginRoot& root, const juce::String& title, bool right = false) {
  if (auto* button = titled(root, title)) click(root, *button, right);
  else jassertfalse;
}

// Opens a pop-up of the tray from its key.
void press(PluginRoot& root, const char* help) {
  clickByHelp(root, help);
  wait(200);
}

const StudioScenarios scenarios{{
    {"practice", "main-mono", R"({"hints": true})", [](PluginRoot& root, MockBackend& backend) { perform(root, backend); }},
    {"practice-new", "main-mono", R"({"hints": true})", [](PluginRoot& root, MockBackend&) { openTray(root); }},
    {"practice-1920", "main-mono", R"({"width": 1920, "height": 1080})", [](PluginRoot& root, MockBackend& backend) { perform(root, backend); }},
    {"practice-3840", "main-mono", R"({"width": 3840, "height": 1400})", [](PluginRoot& root, MockBackend& backend) { perform(root, backend); }},
    {"practice-narrow", "main-mono", R"({"width": 720, "height": 440})", [](PluginRoot& root, MockBackend& backend) { perform(root, backend); }},
    {"practice-narrow-looper", "main-mono", R"({"width": 720, "height": 440})",
     [](PluginRoot& root, MockBackend& backend) {
       perform(root, backend);
       clickTitled(root, "Open looper");
       wait(300);
     }},
    {"practice-1000-backing", "main-mono", R"({"width": 1000, "height": 640})",
     [](PluginRoot& root, MockBackend& backend) {
       perform(root, backend);
       clickTitled(root, "Open backing");
       wait(300);
     }},
    {"practice-patterns", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend&) {
       root.services().practice.choosePattern(7);
       root.services().practice.copyPattern();
       root.services().practice.choosePattern(4);
       root.services().practice.editDrums([](resoniq::DrumProject& d) { d.patterns[4].at(resoniq::DrumVoice::crash, 0, 0).velocity = 110; });
       openTray(root);
       press(root, "Pattern:");
     }},
    {"practice-song", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend& backend) {
       auto& practice = root.services().practice;
       practice.editDrums([](resoniq::DrumProject& d) { d.song = {{0, 4}, {1, 8}, {0, 4}, {13, 2}, {11, 8}}; });
       practice.setSongMode(true);
       openTray(root);
       root.services().studio.workstation().drums.setOn(true);
       root.services().studio.togglePlay();
       playAlong(backend, 0.4);
     }},
    {"practice-count-in", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend& backend) {
       auto& practice = root.services().practice;
       practice.setMetre(6, 8);
       practice.setAccent(3, Practice::Accent::accent);
       practice.setAccent(5, Practice::Accent::off);
       practice.setClick({0.7f, 2, 2});
       practice.openSong(song().getSiblingFile("Not here.wav"));
       openTray(root);
       root.services().studio.workstation().metronome.startWithCountIn(false);
       playAlong(backend, 1.6);
       hover(root, *byHelpPrefix(root, "Count-in:"));
     }},
    {"practice-pad", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend&) {
       openTray(root);
       clickTitled(root, "Snare", /*right=*/true);
       wait(200);
     }},
    {"practice-recording", "main-mono", R"({"zoom": 2, "width": 1920, "height": 1080})",
     [](PluginRoot& root, MockBackend& backend) {
       openTray(root);
       root.services().practice.stomp();
       playAlong(backend, 1.6);
     }},
    {"practice-overdub", "main-mono", R"({"zoom": 0.75, "width": 1280, "height": 800})",
     [](PluginRoot& root, MockBackend& backend) {
       auto& practice = root.services().practice;
       openTray(root);
       practice.stomp();
       backend.playAudio(1.5);
       practice.stomp();
       playAlong(backend, 0.3);
       practice.clearLoop();
       practice.restoreLoop();
       practice.stomp();
       playAlong(backend, 0.2);
       practice.stomp();
       playAlong(backend, 0.6);
       practice.selectLoop(4);
       practice.setBarQuantise(true);
       root.services().studio.togglePlay();
       practice.stomp();
       playAlong(backend, 0.1);
       practice.setBarQuantise(false);
       practice.selectLoop(0);
       practice.stomp();
       playAlong(backend, 0.2);
     }},
    {"practice-keep", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend& backend) {
       perform(root, backend);
       press(root, "Keep:");
     }},
    {"practice-foot", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend&) {
       openTray(root);
       press(root, "Foot control:");
     }},
    {"practice-metre", "main-mono", R"({"width": 720, "height": 440, "hints": true})",
     [](PluginRoot& root, MockBackend&) {
       openTray(root);
       clickTitled(root, "Open metronome");
       wait(300);
       press(root, "Metre:");
     }},
}};

// Presses a component at the first point and takes the pointer through the others.
void stroke(juce::Component& target, const std::vector<juce::Point<float>>& points, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier) {
  auto source = juce::Desktop::getInstance().getMainMouseSource();
  const auto now = juce::Time::getCurrentTime();
  const auto event = [&](juce::Point<float> at) {
    return juce::MouseEvent(source, at, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &target, &target, now, points.front(), now, 1, points.size() > 1);
  };
  target.mouseDown(event(points.front()));
  for (size_t i = 1; i < points.size(); ++i) target.mouseDrag(event(points[i]));
  target.mouseUp(event(points.back()));
  wait(10);
}

juce::Component& byTitle(PluginRoot& root, const juce::String& title) {
  auto* hit = find(root, [&](juce::Component& c) { return isShown(c) && (c.getTitle() == title || c.getName() == title); });
  jassert(hit != nullptr);
  return *hit;
}

struct PracticeTests : juce::UnitTest {
  PracticeTests() : juce::UnitTest("Practice tray", "ui") {}

  std::unique_ptr<Fixtures> fixtures_;
  const Scenario* scenario_ = nullptr;

  // A window of its own for each, so that no test hears the one before.
  void with(const juce::String& name, int width, const std::function<void(PluginRoot&, MockBackend&)>& test) {
    beginTest(name);
    MockBackend backend(scenario_->data);
    ScaledHost host(backend, *scenario_, fixtures_->root);
    host.setSize(width, 800);
    wait(50);
    openTray(host.pluginRoot());
    backend.playAudio(0.02);
    test(host.pluginRoot(), backend);
  }

  void runTest() override {
    beginTest("the scenario is there");
    fixtures_ = std::make_unique<Fixtures>(Fixtures::load(fixturesDir().getChildFile("scenarios.json")));
    scenario_ = fixtures_->find("practice-new");
    expect(scenario_ != nullptr);
    if (scenario_ == nullptr) return;
    layout();
    metronome();
    drums();
    looper();
    backing();
    closing();
  }

  void layout() {
    for (const int width : {720, 800, 900, 1000, 1150, 1279, 1280, 1500, 1920, 2560, 3840}) {
      with("every bay opens, whole and with nothing over it, at " + juce::String(width) + " points", width, [&](PluginRoot& root, MockBackend&) {
        root.services().practice.openSong(song());
        for (const char* bay : {"Metronome", "Drums", "Looper", "Backing"}) {
          if (auto* folded = titled(root, "Open " + juce::String(bay).toLowerCase())) click(root, *folded);
          wait(240);
          expect(titled(root, "Open " + juce::String(bay).toLowerCase()) == nullptr, juce::String(bay) + " stays folded");
          for (const char* name : {"Metronome", "Drums", "Looper", "Backing"}) {
            auto& shown = byTitle(root, name);
            juce::Array<juce::Component*> inside;
            for (auto* c : shown.getChildren())
              if (c->isVisible() && !c->getTitle().startsWith("Open ")) inside.add(c);
            for (int i = 0; i < inside.size(); ++i) {
              expect(shown.getLocalBounds().contains(inside[i]->getBounds()) && !inside[i]->getBounds().isEmpty(),
                     juce::String(name) + ": " + inside[i]->getTitle() + " at " + inside[i]->getBounds().toString());
              for (int j = 0; j < i; ++j)
                expect(inside[i]->getBounds().getIntersection(inside[j]->getBounds()).isEmpty(),
                       juce::String(name) + ": " + inside[i]->getTitle() + " over " + inside[j]->getTitle());
            }
          }
        }
        const auto nameless = unnamedFocusables(root);
        expect(nameless.isEmpty(), nameless.joinIntoString("; "));
      });
    }
  }

  void metronome() {
    with("the pendulum swings on its own until it, or the strip's key, stops it", 1280, [&](PluginRoot& root, MockBackend& backend) {
      auto& metronome = root.services().studio.workstation().metronome;
      clickTitled(root, "Pendulum");
      playAlong(backend, 0.3);
      expect(metronome.currentBeat() >= 0);
      expect(!root.services().studio.isPlaying());
      clickTitled(root, "Pendulum");
      playAlong(backend, 0.1);
      expectEquals(metronome.currentBeat(), -1);
      clickTitled(root, "Pendulum");
      playAlong(backend, 0.1);
      clickByHelp(root, "Metronome:");
      playAlong(backend, 0.1);
      clickByHelp(root, "Metronome:");
      playAlong(backend, 0.1);
      expect(metronome.isOn());
      expectEquals(metronome.currentBeat(), -1, "switched on in the strip it waits for Play");
    });
    with("beats, metre, subdivision, count-in and taps reach the engine", 1280, [&](PluginRoot& root, MockBackend&) {
      auto& services = root.services();
      auto& metronome = services.studio.workstation().metronome;
      using Accent = Practice::Accent;
      expect(metronome.accent(0) == Accent::accent && metronome.accent(1) == Accent::beat);
      clickTitled(root, "Beat 2");
      expect(metronome.accent(1) == Accent::accent);
      clickTitled(root, "Beat 2");
      expect(metronome.accent(1) == Accent::off);
      clickTitled(root, "Triplets");
      expectEquals(services.practice.click().subdivision, 3);
      clickTitled(root, "Count-in");
      expectEquals(services.practice.click().countIn, 2);
      clickTitled(root, "Metre");
      clickTitled(root, "7/8");
      expectEquals(services.studio.tempo().beatsPerBar, 7);
      expectEquals(services.studio.tempo().beatUnit, 8);
      expect(titled(root, "Beat 7") != nullptr && titled(root, "Beat 8") == nullptr);
      services.practice.setMetre(4, 4);
      for (int i = 0; i < 4; ++i) services.practice.tap(10.0 + i * 0.4);
      expectWithinAbsoluteError(services.studio.tempo().bpm, 150.0, 0.11);
    });
  }

  void drums() {
    using Voice = resoniq::DrumVoice;
    with("a pattern brings its metre; its steps are set, painted, made louder and taken back", 1280, [&](PluginRoot& root, MockBackend&) {
      auto& services = root.services();
      auto& practice = services.practice;
      clickTitled(root, "Pattern");
      clickTitled(root, "Slow Blues 12/8");
      expectEquals(services.studio.tempo().beatsPerBar, 12);
      expectEquals(services.studio.tempo().beatUnit, 8);
      practice.setMetre(4, 4);
      wait(20);
      clickTitled(root, "Match the metre");
      expectEquals(services.studio.tempo().beatsPerBar, 12);
      expect(titled(root, "Match the metre") == nullptr);

      practice.choosePattern(0);
      auto& grid = byTitle(root, "Steps");
      const auto& p = practice.shownPattern();
      const float cell = static_cast<float>(grid.getWidth()) / 16.0f;
      // The crash is the first row, the rim the eighth.
      const auto at = [&](int row, int step) { return juce::Point<float>(cell * (static_cast<float>(step) + 0.5f), 10.0f + 12.0f * static_cast<float>(row) + 6.0f); };
      const auto velocity = [&](Voice v, int step) { return static_cast<int>(practice.shownPattern().at(v, 0, step).velocity); };
      expectEquals(velocity(Voice::crash, 2), 0);
      stroke(grid, {at(0, 2)});
      expectEquals(velocity(Voice::crash, 2), 100);
      stroke(grid, {at(0, 2), at(0, 2).translated(0, 5), at(0, 2).translated(0, 20)});
      expectEquals(velocity(Voice::crash, 2), 74);
      stroke(grid, {at(0, 2)});
      expectEquals(velocity(Voice::crash, 2), 0);
      stroke(grid, {at(7, 3), at(7, 5), at(7, 8)});
      for (int s = 3; s <= 8; ++s) expectEquals(velocity(Voice::rim, s), 100);
      expect(practice.isEdited(0));
      expectEquals(p.bars, 2);
      clickTitled(root, "Undo drums");
      for (int s = 3; s <= 8; ++s) expectEquals(velocity(Voice::rim, s), 0);
      expectEquals(velocity(Voice::crash, 2), 0);
      clickTitled(root, "Undo drums");
      expectEquals(velocity(Voice::crash, 2), 74, "one drag is one step");
      clickTitled(root, "Undo drums");
      clickTitled(root, "Undo drums");
      expect(!practice.isEdited(0) && !practice.canUndoDrums());

      grid.grabKeyboardFocus();
      grid.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
      grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
      expectEquals(velocity(Voice::kick, 1), 100);
      grid.keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0));
      expectEquals(velocity(Voice::kick, 1), 109);
    });
    with("a pattern of one's own, and a song, are there after a restart", 1280, [&](PluginRoot& root, MockBackend&) {
      auto& services = root.services();
      auto& practice = services.practice;
      const auto count = practice.drums().patterns.size();
      clickTitled(root, "Pattern");
      clickTitled(root, "Copy");
      expectEquals(practice.drums().patterns.size(), count + 1);
      expectEquals(practice.shownPattern().name, juce::String("Straight Rock 2"));
      practice.editDrums([&](resoniq::DrumProject& d) { d.patterns.back().at(Voice::crash, 0, 0).velocity = 90; });
      clickTitled(root, "Song");
      expect(practice.songMode());
      practice.editDrums([](resoniq::DrumProject& d) { d.song.push_back({3, 2}); });
      practice.setDrumLevel(0.5f);
      practice.setAccent(2, Practice::Accent::off);
      wait(500);
      {
        Practice again(services.studio, services.prefs, services.toast);
        expectEquals(again.shownPattern().name, juce::String("Straight Rock 2"));
        expectEquals(static_cast<int>(again.shownPattern().at(Voice::crash, 0, 0).velocity), 90);
        expectEquals(static_cast<int>(again.drums().song.size()), 2);
        expect(again.songMode());
        expectWithinAbsoluteError(again.drumLevel(), 0.5f, 0.001f);
        expect(services.studio.workstation().metronome.accent(2) == Practice::Accent::off);
        again.setDrumLevel(0.3f);
      }
      expectWithinAbsoluteError(Practice(services.studio, services.prefs, services.toast).drumLevel(), 0.3f, 0.001f, "kept though closed at once");
      practice.setSongMode(false);
      practice.editDrums([&](resoniq::DrumProject& d) { d.song = {{static_cast<int>(count), 1}, {3, 2}}; });
      clickTitled(root, "Pattern");
      clickTitled(root, "Delete");
      expectEquals(practice.drums().patterns.size(), count);
      expectEquals(static_cast<int>(practice.drums().song.size()), 1, "its parts go with it");
      clickTitled(root, "Undo drums");
      expectEquals(practice.drums().patterns.size(), count + 1);
    });
  }

  void looper() {
    with("the switch records, plays and overdubs; a layer comes off and goes back on", 1280, [&](PluginRoot& root, MockBackend& backend) {
      auto& practice = root.services().practice;
      auto& engine = root.services().studio.workstation().looper;
      const auto stomp = [&](double then) {
        clickTitled(root, "Looper switch");
        backend.playAudio(then);
        wait(50);
      };
      expect(practice.loopState(0) == LoopState::empty);
      stomp(1.0);
      expect(practice.loopState(0) == LoopState::recording);
      stomp(0.3);
      expect(practice.loopState(0) == LoopState::playing);
      expectWithinAbsoluteError(static_cast<double>(engine.length(0)), 48000.0, 600.0);
      stomp(1.2);
      expect(practice.loopState(0) == LoopState::overdubbing);
      stomp(0.1);
      expect(practice.loopState(0) == LoopState::playing);
      expect(engine.canUndo(0));
      clickTitled(root, "Undo layer");
      backend.playAudio(0.1);
      wait(50);
      expect(!engine.canUndo(0) && engine.canRedo(0));
      clickTitled(root, "Redo layer");
      backend.playAudio(0.1);
      wait(50);
      expect(engine.canUndo(0));

      clickTitled(root, "Half speed");
      stomp(0.1);
      expect(practice.loopState(0) == LoopState::playing, "the engine cannot overdub at half speed");
      expect(root.services().toast.message().isNotEmpty());
    });
    with("a cleared loop comes back, until the next is recorded, as long as it likes", 1280, [&](PluginRoot& root, MockBackend& backend) {
      auto& practice = root.services().practice;
      auto& engine = root.services().studio.workstation().looper;
      practice.stomp();
      backend.playAudio(1.0);
      practice.stomp();
      backend.playAudio(0.2);
      wait(50);
      const auto length = engine.length(0);
      clickTitled(root, "Clear");
      backend.playAudio(0.1);
      wait(50);
      expect(practice.loopState(0) == LoopState::empty);
      clickTitled(root, "Restore");
      backend.playAudio(0.1);
      wait(50);
      expect(practice.loopState(0) == LoopState::stopped);
      expectEquals(engine.length(0), length);
      clickTitled(root, "Clear");
      practice.selectLoop(3);
      practice.stomp();
      backend.playAudio(1.7);
      practice.stomp();
      backend.playAudio(0.2);
      wait(50);
      expect(!practice.canRestoreLoop(0) && engine.state(0) == LoopState::empty);
      expectWithinAbsoluteError(static_cast<double>(engine.length(3)), 1.7 * 48000.0, 600.0, "the old loop's length no longer counts");
      clickTitled(root, "All loops");
      backend.playAudio(0.1);
      wait(50);
      expect(!practice.anyLoopRuns());
      clickTitled(root, "All loops");
      backend.playAudio(0.1);
      wait(50);
      expect(practice.loopState(3) == LoopState::playing);
    });
    with("a loop is kept as a file and as a track", 1280, [&](PluginRoot& root, MockBackend& backend) {
      auto& services = root.services();
      auto& practice = services.practice;
      practice.stomp();
      backend.playAudio(1.0);
      practice.stomp();
      backend.playAudio(0.2);
      wait(50);
      const auto length = services.studio.workstation().looper.length(0);
      const auto file = song().getSiblingFile("Kept.wav");
      expect(practice.saveLoop(file, false));
      juce::WavAudioFormat wav;
      const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
      expect(reader != nullptr && reader->lengthInSamples == length);
      clickTitled(root, "Keep");
      clickTitled(root, "To a track");
      const auto data = services.studio.data();
      expect(data != nullptr && data->tracks.size() == 1);
      if (data == nullptr || data->tracks.empty()) return;
      expectEquals(static_cast<int>(data->tracks[0].clips.size()), 1);
      expectEquals(data->tracks[0].clips[0].length, length);
      expect(services.studio.workstation().session()->missingAudio().isEmpty());
      services.studio.undo();
      expect(services.studio.data()->tracks.empty());
    });
    with("a footswitch works with the tray closed", 1280, [&](PluginRoot& root, MockBackend& backend) {
      auto& services = root.services();
      services.panels.setOpen(Panels::Id::tray, false);
      wait(30);
      backend.pressStudioControl("looperSwitch");
      backend.playAudio(0.5);
      expect(services.practice.loopState(0) == LoopState::recording);
      backend.pressStudioControl("looperSwitch");
      backend.playAudio(0.2);
      expect(services.practice.loopState(0) == LoopState::playing);
      backend.pressStudioControl("looperStop");
      backend.playAudio(0.2);
      expect(services.practice.loopState(0) == LoopState::stopped);
      backend.pressStudioControl("transportPlay");
      backend.playAudio(0.1);
      expect(services.studio.isPlaying());
    });
  }

  void backing() {
    with("a song is dropped, found by click, looped by dragging, and slowed down in its place", 1280, [&](PluginRoot& root, MockBackend& backend) {
      auto& services = root.services();
      auto& practice = services.practice;
      auto* target = dynamic_cast<juce::FileDragAndDropTarget*>(&byTitle(root, "Backing"));
      expect(target != nullptr);
      if (target == nullptr) return;
      expect(target->isInterestedInFileDrag({song().getFullPathName()}));
      target->filesDropped({song().getFullPathName()}, 10, 10);
      expect(practice.hasSong());
      auto& wave = byTitle(root, "Song position");
      const auto w = static_cast<float>(wave.getWidth());
      const auto settle = [&] {
        for (int i = 0; i < 8; ++i) {
          backend.playAudio(0.02);
          wait(20);
        }
      };
      settle();
      stroke(wave, {{w * 0.5f, 20.0f}});
      settle();
      expectWithinAbsoluteError(practice.songPosition(), 45.0, 0.5);
      stroke(wave, {{w * 0.6f, 20.0f}, {w * 0.5f, 20.0f}, {w * 0.2f, 20.0f}});
      expect(practice.song().loopOn);
      expectWithinAbsoluteError(practice.song().loopStart, 18.0, 0.5);
      expectWithinAbsoluteError(practice.song().loopEnd, 54.0, 0.5);
      stroke(wave, {{w * 0.2f + 1.0f, 20.0f}, {w * 0.3f, 20.0f}, {w * 0.4f, 20.0f}});
      expectWithinAbsoluteError(practice.song().loopStart, 36.0, 0.5, "by its edge");
      expectWithinAbsoluteError(practice.song().loopEnd, 54.0, 0.5);
      clickTitled(root, "Loop part");
      expect(!practice.song().loopOn && practice.song().loopEnd > 50.0, "off, not forgotten");
      clickTitled(root, "Play backing track");
      settle();
      expect(practice.songPlays() && !services.studio.isPlaying());
      const double before = practice.songPosition();
      auto slower = practice.song();
      slower.speed = 0.5;
      practice.setSong(slower);
      settle();
      expectWithinAbsoluteError(practice.songPosition(), before + 0.08, 0.15);
      clickTitled(root, "Play backing track");
      settle();
      expect(!practice.songPlays());
    });
    with("tied to Play it counts in, follows the timeline and keeps its place at another speed", 1280, [&](PluginRoot& root, MockBackend& backend) {
      auto& services = root.services();
      auto& practice = services.practice;
      practice.openSong(song());
      wait(30);
      clickTitled(root, "Tie to Play");
      playAlong(backend, 0.2);
      practice.seekSong(30.0);
      playAlong(backend, 0.3);
      expectWithinAbsoluteError(static_cast<double>(services.studio.position()), 30.0 * 48000.0, 1.0);
      clickTitled(root, "Play backing track");
      playAlong(backend, 0.3);
      expect(services.studio.workstation().metronome.isCountingIn());
      expect(!services.studio.isPlaying());
      playAlong(backend, 2.2);  // a bar of four at 120, and some of the song
      expect(services.studio.isPlaying() && practice.songPlays());
      const double at = practice.songPosition();
      expect(at > 30.1 && at < 31.0, juce::String(at));
      auto slower = practice.song();
      slower.speed = 0.75;
      practice.setSong(slower);
      playAlong(backend, 0.4);
      expectWithinAbsoluteError(practice.songPosition(), at + 0.3, 0.25);
      clickTitled(root, "Play backing track");
      expect(!services.studio.isPlaying());
    });
    with("a file that is no song says so, and the last one is back after a restart", 1280, [&](PluginRoot& root, MockBackend&) {
      auto& services = root.services();
      auto& practice = services.practice;
      const auto text = song().getSiblingFile("Notes.wav");
      text.replaceWithText("not a sound");
      expect(!practice.openSong(text));
      expect(practice.songError().isNotEmpty() && !practice.hasSong());
      practice.openSong(song());
      expect(practice.songError().isEmpty());
      auto marked = practice.song();
      marked.speed = 0.8;
      marked.loopStart = 3.0;
      marked.loopEnd = 9.0;
      practice.setSong(marked);
      wait(500);
      Practice again(services.studio, services.prefs, services.toast);
      expect(again.song().file == song());
      expectWithinAbsoluteError(again.song().speed, 0.8, 0.001);
      expectWithinAbsoluteError(again.song().loopEnd, 9.0, 0.001);
      expect(!again.songFollows(), "nothing plays along unasked");
    });
  }

  void closing() {
    with("it closes in the middle of anything", 1280, [&](PluginRoot& root, MockBackend& backend) {
      auto& services = root.services();
      const auto longSong = makeSong(song().getSiblingFile("Long.wav"), 240.0);
      services.practice.openSong(longSong);  // still being read and drawn
      services.practice.startClick();
      services.practice.stomp();
      playAlong(backend, 0.2);
      clickTitled(root, "Pattern");
      services.panels.setOpen(Panels::Id::tray, false);
      playAlong(backend, 0.2);
      services.panels.setOpen(Panels::Id::tray, true);
      services.panels.setOpen(Panels::Id::tray, false);
      playAlong(backend, 0.1);
      expect(services.practice.hasSong());
      // And the window goes with the song still open.
      services.panels.setOpen(Panels::Id::tray, true);
    });
  }
};

PracticeTests practiceTests;

}  // namespace

}  // namespace t3k::ui::testbed
