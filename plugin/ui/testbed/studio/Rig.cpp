// The rig in depth: a cabinet's microphones, the frequency split, macros and
// the morph, groups, and what a block says when it is unwell.

#include <juce_gui_basics/juce_gui_basics.h>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"
#include "core/MidiCatalog.h"
#include "views/block/BlockCard.h"
#include "views/rig/CabLab.h"
#include "views/rig/MacroStrip.h"
#include "views/rig/MacroDeck.h"
#include "views/rig/SplitKey.h"
#include "widgets/AlertActionButton.h"
#include "widgets/Slide.h"

namespace t3k::ui::testbed {

namespace {

using namespace drive;

// The recordings a cabinet's maker put on its page.
constexpr const char* kCabinet = R"json({"api": {"models": {"data": [
  {"id": 1103, "name": "M201 Cap Edge 3cm", "model_url": "https://t3k-fixtures.local/1103"},
  {"id": 1104, "name": "M201 Cap 3cm", "model_url": "https://t3k-fixtures.local/1104"},
  {"id": 1105, "name": "Ribbon 121 Cone 10cm", "model_url": "https://t3k-fixtures.local/1105"},
  {"id": 1106, "name": "M201 Cone Edge 3cm", "model_url": "https://t3k-fixtures.local/1106"},
  {"id": 1107, "name": "Condenser Room", "model_url": "https://t3k-fixtures.local/1107"}]}}%s})json";

juce::String cabinetAt(int width, int height) {
  return juce::String(kCabinet).replace("%s", ", \"width\": " + juce::String(width) + ", \"height\": " + juce::String(height));
}
const auto kAt1280 = cabinetAt(1280, 800), kAt720 = cabinetAt(720, 440), kAt1920 = cabinetAt(1920, 1080);

juce::String recording(int id, const juce::String& name) {
  return R"({"id": 103, "title": "UK Greenback - Marshall 1960TV 4x12 M201", "format": "ir", "gear": "cab", "models_count": 5, "models": [{"id": )" +
         juce::String(id) + R"(, "name": ")" + name + R"("}]})";
}

void openCabinet(PluginRoot& root) {
  root.services().panels.setOpen(Panels::Id::inspector, true);
  root.inspect("blk-3");
  wait(150);
}

CabLab* lab(PluginRoot& root) {
  return dynamic_cast<CabLab*>(find(root, [](juce::Component& c) { return dynamic_cast<CabLab*>(&c) != nullptr; }));
}

void setUpMics(MockBackend& backend) {
  backend.setCabMicParam("blk-3", 0, "position", "Cap edge 3 cm");
  backend.loadCabMic("blk-3", -1, recording(1105, "Ribbon 121 Cone 10cm"));
  backend.loadCabMic("blk-3", -1, recording(1107, "Condenser Room"));
  backend.setCabMicParam("blk-3", 1, "level", -4.5);
  backend.setCabMicParam("blk-3", 1, "pan", 0.38);
  backend.setCabMicParam("blk-3", 1, "highCut", 7200.0);
  backend.setCabMicParam("blk-3", 1, "lowCut", 90.0);
  backend.setCabMicParam("blk-3", 1, "delay", 0.42);
  backend.setCabMicParam("blk-3", 2, "level", -14.0);
}

void showCabinet(PluginRoot& root, MockBackend& backend) {
  setUpMics(backend);
  openCabinet(root);
  wait(200);
  if (auto* mics = lab(root)) {
    mics->select(1);
    scrollIntoView(*mics);
  }
  wait(250);
}

void splitAt640(PluginRoot&, MockBackend& backend) {
  backend.setBranchMode("split");
  backend.setBranchCrossover(640);
  wait(150);
}

juce::Component* titled(juce::Component& root, const juce::String& title) {
  return find(root, [&](juce::Component& c) { return c.isVisible() && c.getTitle() == title; });
}

void setUpMacros(MockBackend& backend) {
  backend.renameMacro(0, "Edge");
  backend.setMacroAssignment(0, "fx-2", "fx.drive", 2.0, 8.5, "s");
  backend.setMacroAssignment(0, "blk-2", "inputGain", 0.42, 0.66, "linear");
  backend.setMacroAssignment(0, "blk-3", "outputGain", 0.6, 0.5, "log");
  backend.renameMacro(1, "Space");
  backend.setMacroAssignment(1, "fx-5", "mix", 0.1, 0.62, "linear");
  backend.setMacroAssignment(1, "fx-4", "fx.feedback", 20.0, 64.0, "linear");
  backend.setMacroAssignment(1, "fx-4", "enabled", 0, 1, "linear");
  backend.setMacroAssignment(2, {}, "outputLevel", 0.5, 0.62, "linear");
  backend.parameter("macro1")->setValueNotifyingHost(0.62f);
  backend.parameter("macro2")->setValueNotifyingHost(0.28f);
}

void showMacros(PluginRoot& root, MockBackend& backend) {
  setUpMacros(backend);
  root.services().panels.setOpen(Panels::Id::macros, true);
  wait(150);
}

void showMorph(PluginRoot& root, MockBackend& backend) {
  showMacros(root, backend);
  backend.startMorph(0, 2);
  wait(80);
  backend.parameter("morph")->setValueNotifyingHost(0.36f);
  wait(80);
}

void showStage(PluginRoot& root, MockBackend& backend) {
  showMorph(root, backend);
  root.showView(StudioView::stage);
  wait(200);
}

juce::Component* tileOf(PluginRoot& root, const std::string& blockId) {
  return find(root, [&](juce::Component& c) {
    auto* tile = dynamic_cast<GalleryTile*>(&c);
    return tile != nullptr && tile->blockId() == blockId;
  });
}

void shiftClick(juce::Component& tile) {
  const auto at = tile.getLocalBounds().getCentre().toFloat();
  const auto now = juce::Time::getCurrentTime();
  const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), at,
                           juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                           0.0f, &tile, &tile, now, at, now, 1, false);
  tile.mouseDown(e);
  tile.mouseUp(e);
  wait(20);
}

void showGroups(PluginRoot& root, MockBackend&) {
  auto& groups = root.services().groups;
  groups.save("Touch", "fx-1", "fx-2");
  groups.save("Cranked", "fx-2", "blk-3");
  groups.save("Wide wash", "fx-3", "fx-5");
  root.setBrowserShown(true);
  clickByHelp(root, "Groups:");
  wait(150);
}

// Levels for every block, with what the test wants of some of them.
void setLevels(MockBackend& backend, const juce::String& blocks) {
  backend.setMeters(juce::JSON::parse(R"({"input": [-18, -20], "output": [-12, -13], "cpu": 0.2, "correlation": 0.9, "blocks": {)" + blocks + "}}"));
}

// A clipping pedal, one that faulted, and an amp the engine gave up on.
void showHealth(PluginRoot& root, MockBackend& backend) {
  setLevels(backend, R"("fx-1": {"in": -14, "out": -12, "reduction": 6.5}, "fx-2": {"in": -12, "out": 1.5}, "fx-3": {"in": -12, "out": -9})");
  wait(600);
  backend.setFaults("fx-3", 2);
  backend.switchOff("blk-2");
  root.services().panels.setOpen(Panels::Id::inspector, true);
  root.inspect("fx-1");
  wait(700);
}

// An expression pedal, two switches and a knob, already learned.
juce::String midiAt(int width, int height) {
  return R"({"midiMap": {"channel": 0, "learnTargetId": "", "mappings": [
    {"targetId": "morph", "source": "cc", "number": 11, "min": 0.2, "max": 0.85, "curve": "s", "mode": "absolute"},
    {"targetId": "block1Power", "source": "cc", "number": 64, "mode": "momentary"},
    {"targetId": "sceneNext", "source": "cc", "number": 65, "mode": "trigger"},
    {"targetId": "macro1", "source": "note", "number": 60, "mode": "toggle"}]}, "width": )" +
         juce::String(width) + ", \"height\": " + juce::String(height) + "}";
}
const auto kMidi1280 = midiAt(1280, 800), kMidi720 = midiAt(720, 440);

void openMidi(PluginRoot& root) {
  openSettings(root);
  if (auto* tab = buttonNamed(root, "Studio")) click(root, *tab);
  scrollSettingsTo(root, "MIDI Mapping");
}

void showMidi(PluginRoot& root, MockBackend&) {
  openMidi(root);
  click(root, *titled(root, "Options for Morph"));
  wait(100);
}

const StudioScenarios scenarios{{
    {"rig-midi", "settings-midi-empty", kMidi1280, showMidi},
    {"rig-midi-720", "settings-midi-empty", kMidi720, showMidi},
    {"rig-health", "main-pedals", "{}", showHealth},
    {"rig-health-off", "main-pedals", "{}",
     [](PluginRoot& root, MockBackend& backend) {
       showHealth(root, backend);
       root.inspect("blk-2");
       wait(200);
     }},
    {"rig-health-720", "main-pedals", R"({"width": 720, "height": 440})",
     [](PluginRoot& root, MockBackend& backend) {
       showHealth(root, backend);
       root.inspect("fx-2");
       wait(200);
     }},
    {"rig-health-runaway", "main-pedals", "{}",
     [](PluginRoot&, MockBackend& backend) {
       backend.setRunaway();
       wait(300);
     }},
    {"rig-health-runaway-720", "main-pedals", R"({"width": 720, "height": 440})",
     [](PluginRoot&, MockBackend& backend) {
       backend.setRunaway();
       wait(300);
     }},
    {"rig-groups", "main-pedals", "{}",
     [](PluginRoot& root, MockBackend& backend) {
       showGroups(root, backend);
       if (auto* group = titled(root, "Cranked")) hoverAt(root, *group, group->getLocalBounds().getCentre());
       wait(200);
     }},
    {"rig-groups-empty", "main-pedals", "{}",
     [](PluginRoot& root, MockBackend&) {
       root.setBrowserShown(true);
       clickByHelp(root, "Groups:");
       wait(150);
     }},
    {"rig-groups-720", "main-pedals", R"({"width": 720, "height": 440})",
     [](PluginRoot& root, MockBackend& backend) {
       root.services().panels.setWidth(Panels::Id::library, 264);
       showGroups(root, backend);
       root.services().groups.remove(root.services().groups.all()[0].id);
       wait(100);
     }},
    {"rig-groups-mark", "main-pedals", "{}",
     [](PluginRoot& root, MockBackend&) {
       shiftClick(*tileOf(root, "fx-1"));
       shiftClick(*tileOf(root, "blk-2"));
       click(root, *titled(root, "Save group"));
       wait(150);
     }},
    {"rig-groups-mark-720", "main-pedals", R"({"width": 720, "height": 440})",
     [](PluginRoot& root, MockBackend&) {
       shiftClick(*tileOf(root, "fx-1"));
       shiftClick(*tileOf(root, "fx-2"));
     }},
    {"rig-groups-carry", "main-pedals", "{}",
     [](PluginRoot& root, MockBackend& backend) {
       showGroups(root, backend);
       const auto bench = root.places().bench;
       if (auto* group = titled(root, "Cranked"))
         drag(root, *group, [bench] { return bench.getRelativePoint(0.45f, 0.4f); }, /*release=*/false);
     }},
    {"rig-cab-one", "main-detail", kAt1280, [](PluginRoot& root, MockBackend&) { openCabinet(root); }},
    {"rig-cab", "main-detail", kAt1280, showCabinet},
    {"rig-cab-720", "main-detail", kAt720, showCabinet},
    {"rig-cab-1920", "main-detail", kAt1920, showCabinet},
    {"rig-split", "main-stereo-branched", "{}", splitAt640},
    {"rig-split-720", "main-stereo-branched", R"({"width": 720, "height": 440})", splitAt640},
    {"rig-split-deck", "main-stereo-branched", "{}",
     [](PluginRoot& root, MockBackend& backend) {
       splitAt640(root, backend);
       clickByHelp(root, "Branch: what each");
     }},
    {"rig-macros", "main-pedals", "{}", showMacros},
    {"rig-macros-720", "main-pedals", R"({"width": 720, "height": 440})", showMacros},
    {"rig-macros-1920", "main-pedals", R"({"width": 1920, "height": 1080})", showMorph},
    {"rig-macros-marks-720", "main-pedals", R"({"width": 720, "height": 440})",
     [](PluginRoot&, MockBackend& backend) {
       for (const char* knob : {"inputLevel", "gateThreshold", "toneTreble", "outputLevel"}) backend.setMacroAssignment(0, "", knob, 0.2, 0.8, "linear");
       backend.setMacroAssignment(2, "", "outputLevel", 0.4, 0.6, "linear");
       wait(150);
     }},
    {"rig-macros-deck", "main-pedals", "{}",
     [](PluginRoot& root, MockBackend& backend) {
       showMacros(root, backend);
       click(root, *titled(root, "Macro 1, Edge settings"));
       wait(150);
     }},
    {"rig-macros-add", "main-pedals", R"({"width": 720, "height": 440})",
     [](PluginRoot& root, MockBackend& backend) {
       showMacros(root, backend);
       click(root, *titled(root, "Macro 2, Space settings"));
       wait(150);
       clickByHelp(root, "Add control");
       wait(150);
     }},
    {"rig-macros-learn", "main-pedals", "{}",
     [](PluginRoot& root, MockBackend& backend) {
       showMacros(root, backend);
       root.services().panels.setOpen(Panels::Id::inspector, true);
       root.inspect("fx-2");
       click(root, *titled(root, "Learn macro 5"));
       wait(150);
     }},
    {"rig-stage", "main-pedals", "{}", showStage},
    {"rig-stage-1920", "main-pedals", R"({"width": 1920, "height": 1080})", showStage},
    {"rig-morph", "main-pedals", R"({"width": 720, "height": 440})", showMorph},
}};

// A click of speaker: one sample, then a decay, `late` samples after the start.
juce::AudioBuffer<float> clickAt(int late, float gain = 1.0f) {
  juce::AudioBuffer<float> ir(1, 2048);
  ir.clear();
  juce::Random random(7);
  for (int n = late; n < ir.getNumSamples(); ++n)
    ir.setSample(0, n, gain * std::exp(-static_cast<float>(n - late) / 90.0f) * (random.nextFloat() * 2.0f - 1.0f));
  return ir;
}

struct CabinetTests : juce::UnitTest {
  CabinetTests() : juce::UnitTest("Cabinet lab", "ui") {}

  void runTest() override {
    logic();
    view();
  }

  void logic() {
    beginTest("a place is read from a recording's name, and only when it says one");
    const auto place = [](const char* words) { return cab::placeFrom(words); };
    expect(place("M201 Cap Edge") == cab::Place{0.27f, {}});
    expect(place("SM57_cap_3cm") == cab::Place{0.0f, 3.0f});
    expect(place("121 cone edge 1in") == cab::Place{0.85f, 2.54f});
    expect(!place("4x12 V30 12\"") && !place("Bright mix"), "a speaker's size is no place");
    expectEquals(cab::wordsFor({0.55f, 10.0f}), juce::String("Cone 10 cm"));

    beginTest("the scales meet the engine's units at their ends");
    expectWithinAbsoluteError(cab::levelDb().toDisplay(0.75), 0.0, 1e-9);
    expectWithinAbsoluteError(cab::levelDb().toDisplay(0.0), -60.0, 1e-9);
    expectWithinAbsoluteError(cab::levelDb().toDisplay(1.0), 12.0, 1e-9);
    for (const double db : {-48.0, -6.0, 3.0}) expectWithinAbsoluteError(cab::levelDb().toDisplay(cab::levelDb().fromDisplay(db)), db, 1e-6);
    expectEquals(cab::lowCutHz().toDisplay(0.0), 0.0);
    expectEquals(cab::highCutHz().toDisplay(1.0), 0.0);
    expectWithinAbsoluteError(cab::highCutHz().toDisplay(cab::highCutHz().fromDisplay(20000)), 20000.0, 1.0);

    beginTest("aligning finds the late and the flipped microphone, and the sum gains");
    std::vector<juce::AudioBuffer<float>> irs;
    irs.push_back(clickAt(60));
    irs.push_back(clickAt(12));
    irs.push_back(clickAt(84, -1.0f));
    const auto recordings = cab::measure(std::move(irs));
    std::vector<CabMicState> mics(3);
    const auto found = cab::align(*recordings, mics);
    expectEquals(static_cast<int>(found.moves.size()), 3);
    if (found.moves.size() == 3) {
      expectWithinAbsoluteError(found.moves[0].delay, 24 / 48.0, 0.03);
      expectWithinAbsoluteError(found.moves[1].delay, 72 / 48.0, 0.03);
      expectWithinAbsoluteError(found.moves[2].delay, 0.0, 0.03);
      expect(!found.moves[0].invert && !found.moves[1].invert && found.moves[2].invert);
    }
    const auto alone = cab::align(*recordings, {CabMicState{}});
    expect(alone.moves.empty() && alone.problem.isNotEmpty());

    beginTest("the response is the blend's: silent when all are off, and a mic that is off has no line");
    auto quiet = mics;
    quiet[1].on = false;
    const auto two = cab::respond(*recordings, quiet);
    expect(!two.sum.empty() && !two.mics[0].empty() && two.mics[1].empty());
    for (auto& mic : quiet) mic.on = false;
    expect(cab::respond(*recordings, quiet).sum.empty());
  }

  void view() {
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("rig-cab");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    ScaledHost host(backend, *scenario, fixtures.root);
    host.setSize(1280, 1400);
    drive::wait(100);
    auto& root = host.pluginRoot();
    auto& chain = root.services().chain;
    openCabinet(root);
    const auto mics = [&]() -> const std::vector<CabMicState>& { return chain.state().findBlock("blk-3")->mics; };

    beginTest("one microphone is the cabinet as it is; a file adds another and undo takes it away");
    expect(lab(root) != nullptr);
    if (lab(root) == nullptr) return;
    expect(byHelpPrefix(root, "Solo:") == nullptr, "nothing to balance yet");
    lab(root)->addFile(juce::File("/tmp/Other cab cone 5cm.wav"));
    wait(50);
    expectEquals(static_cast<int>(mics().size()), 2);
    chain.undo();
    wait(50);
    expect(mics().size() < 2);
    lab(root)->filesDropped({"/tmp/Other cab cone 5cm.wav"}, 0, 0);
    lab(root)->addFile(juce::File("/tmp/notes.txt"));
    wait(50);
    expectEquals(static_cast<int>(mics().size()), 2, "only a .wav is taken");

    beginTest("each control reaches the engine");
    auto* solo = byHelpPrefix(root, "Solo:");
    expect(solo != nullptr);
    if (solo == nullptr) return;
    click(root, *solo);
    wait(50);
    expect(mics()[0].solo);
    click(root, *byHelpPrefix(root, "Solo:"));
    click(root, *byHelpPrefix(root, "Invert:"));
    auto* level = byHelpPrefix(root, "Level:");
    const auto from = root.getLocalArea(level, level->getLocalBounds());
    drag(root, *level, [&] { return juce::Point<int>(from.getX() + 8, from.getCentreY()); });
    wait(200);
    expect(!mics()[0].solo && mics()[0].invert);
    expect(mics()[0].level < -40.0, "the last place of a drag is the one that is kept: " + juce::String(mics()[0].level));

    beginTest("another recording of the same cabinet, up to four in all");
    lab(root)->addAnotherRecording();
    wait(150);
    expectEquals(static_cast<int>(mics().size()), 3);
    if (mics().size() == 3) expectEquals(mics()[2].tone.models.front().name, juce::String("M201 Cap 3cm"));
    lab(root)->addAnotherRecording();
    lab(root)->addAnotherRecording();
    wait(150);
    expectEquals(static_cast<int>(mics().size()), 4);

    beginTest("carried across the cone, a microphone takes the recording that was made there");
    lab(root)->select(0);
    wait(50);
    auto* picture = lab(root)->pictureForTests();
    const auto start = lab(root)->micCentreForTests(0);
    const auto playing = chain.state().findBlock("blk-3")->activeModelId;
    auto source = juce::MouseInputSource(juce::Desktop::getInstance().getMainMouseSource());
    const auto event = [&](juce::Point<float> at, bool dragged) {
      const auto now = juce::Time::getCurrentTime();
      return juce::MouseEvent(source, at, juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0, picture, picture, now, start, now, 1, dragged);
    };
    picture->mouseDown(event(start, false));
    for (int i = 1; i <= 10; ++i) picture->mouseDrag(event(start.translated(0, -5.0f * static_cast<float>(i)), true));
    picture->mouseUp(event(start.translated(0, -50.0f), true));
    wait(150);
    expect(chain.state().findBlock("blk-3")->activeModelId != playing, "it plays the cone's edge now: " + juce::String(playing) + " " + start.toString() + " " + juce::String(lab(root)->selected()));

    beginTest("aligning is one step back");
    const auto before = mics()[1].delay;
    for (int i = 0; i < 40 && !lab(root)->measuredForTests(); ++i) wait(50);
    expect(lab(root)->measuredForTests());
    lab(root)->autoAlign();
    wait(600);
    const bool moved = std::any_of(mics().begin(), mics().end(), [](const auto& m) { return m.delay > 0.0; });
    expect(moved);
    chain.undo();
    wait(50);
    expectWithinAbsoluteError(mics()[1].delay, before, 1e-6);

    beginTest("a microphone goes, and closing while the sum is worked out is safe");
    lab(root)->select(1);
    click(root, *byHelpPrefix(root, "Remove this microphone"));
    wait(100);
    expectEquals(static_cast<int>(mics().size()), 3);
    expect(unnamedFocusables(root).isEmpty(), unnamedFocusables(root).joinIntoString("; "));
    lab(root)->autoAlign();
    root.services().panels.setOpen(Panels::Id::inspector, false);
    wait(200);
    root.services().panels.setOpen(Panels::Id::inspector, true);
    root.inspect("blk-3");
    chain.removeBlock("blk-3");
    wait(200);
    expect(lab(root) == nullptr);
  }
};
CabinetTests cabinetTests;

// The box in the cable where a rig branches.
struct SplitTests : juce::UnitTest {
  SplitTests() : juce::UnitTest("Frequency split", "ui") {}

  void runTest() override {
    beginTest("the branch says what the chains hear, and its panel chooses");
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("main-stereo-branched");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    ScaledHost host(backend, *scenario, fixtures.root);
    wait(100);
    auto& root = host.pluginRoot();
    const auto& state = root.services().chain.state();
    const auto key = [&] { return dynamic_cast<SplitKey*>(byHelpPrefix(root, "Branch: what each")); };
    expect(key() != nullptr);
    if (key() == nullptr) return;
    drag(root, *key(), [&] { return root.getLocalArea(key(), key()->getLocalBounds()).getCentre().translated(60, 0); });
    expect(state.branch && !state.branch->split, "full, there is nothing to drag");
    click(root, *key());
    wait(50);
    clickByHelp(root, "Split:");
    wait(50);
    expect(state.branch && state.branch->split);

    beginTest("dragged sideways the crossover follows, inside its range, and a click is no drag");
    if (byHelpPrefix(root, "Split:") != nullptr) click(root, *key());  // the panel goes
    wait(50);
    const auto from = root.getLocalArea(key(), key()->getLocalBounds()).getCentre();
    drag(root, *key(), [&] { return from.translated(52, 0); });
    wait(50);
    expectWithinAbsoluteError(state.branch->crossoverHz, 500.0 * std::pow(100.0, 52.0 / 260.0), 40.0);
    drag(root, *key(), [&] { return from.translated(-600, 0); });
    wait(50);
    expectWithinAbsoluteError(state.branch->crossoverHz, 60.0, 0.5);
    expect(byHelpPrefix(root, "Full:") == nullptr, "a drag opens nothing");
    key()->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    wait(50);
    expect(state.branch->crossoverHz > 61.0);

    beginTest("a branch that is taken away takes the box along");
    click(root, *key());
    root.services().chain.clearBranch();
    wait(50);
    expect(key() == nullptr && byHelpPrefix(root, "Full:") == nullptr);
  }
};
SplitTests splitTests;

// The macro strip, its decks, learning, and the slide between snapshots.
struct MacroTests : juce::UnitTest {
  MacroTests() : juce::UnitTest("Macros and morph", "ui") {}

  void runTest() override {
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("main-pedals");
    beginTest("the strip comes out on its key and stays as it was left");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    ScaledHost host(backend, *scenario, fixtures.root);
    wait(100);
    auto& root = host.pluginRoot();
    auto& services = root.services();
    const auto& state = services.chain.state();
    const auto strip = [&] { return titled(root, "Macros") != nullptr && find(root, [](juce::Component& c) { return dynamic_cast<MacroStrip*>(&c) != nullptr && c.isVisible(); }) != nullptr; };
    expect(!strip());
    clickByHelp(root, "Macros:");
    expect(strip());
    expect(services.prefs.getBool("studio.macros", false));

    beginTest("in a low window the console makes room, and takes it back");
    host.setSize(720, 440);
    wait(50);
    expect(strip());
    const auto below = [&] { return titled(root, "Unfold console") != nullptr; };
    expect(below());
    click(root, *titled(root, "Unfold console"));
    wait(50);
    expect(!below() && !strip(), "the macros give way");
    clickByHelp(root, "Macros:");
    if (const auto* played = fixtures.find("studio-transport")) {
      MockBackend other(played->data);
      ScaledHost small(other, *played, fixtures.root);
      small.setSize(720, 440);
      auto& panels = small.pluginRoot().services().panels;
      for (const auto last : {Panels::Id::tray, Panels::Id::macros}) {
        const auto first = last == Panels::Id::tray ? Panels::Id::macros : Panels::Id::tray;
        panels.setOpen(first, true);
        wait(50);
        panels.setOpen(last, true);
        wait(80);
        expect(panels.isOpen(last) && !panels.isOpen(first), "the one opened last has the room");
      }
      expect(small.pluginRoot().tray() == nullptr);
    }
    host.setSize(1280, 800);
    wait(50);
    expect(unnamedFocusables(root).isEmpty(), unnamedFocusables(root).joinIntoString("; "));

    const auto held = [&](int i) -> const std::vector<MacroAssignment>& { return state.macros[static_cast<size_t>(i)].assignments; };
    const auto knob = [&](const char* name) { return titled(root, name); };
    const auto turn = [&](juce::Component& c, int by) {
      const auto at = root.getLocalPoint(&c, c.getLocalBounds().getCentre());
      drag(root, c, [=] { return at.translated(0, -by); });
      wait(450);  // the hand has left it
    };

    beginTest("a macro learns the control that moves, from where it was to where it is left");
    services.panels.setOpen(Panels::Id::inspector, true);
    root.inspect("fx-2");
    wait(100);
    click(root, *titled(root, "Learn macro 1"));
    expectEquals(services.macroLearn.armed(), 0);
    const double before = state.findBlock("fx-2")->params.mix;
    turn(*knob("Mix"), -60);
    expectEquals(services.macroLearn.armed(), -1);
    expectEquals(static_cast<int>(held(0).size()), 1);
    if (held(0).empty()) return;
    expectEquals(held(0)[0].target, juce::String("mix"));
    expectWithinAbsoluteError(held(0)[0].min, before, 1e-4);
    expectWithinAbsoluteError(held(0)[0].max, state.findBlock("fx-2")->params.mix, 1e-4);
    expect(held(0)[0].max < before - 0.2);
    expectWithinAbsoluteError(backend.parameter("macro1")->getValue(), 1.0f, 1e-6f, "the knob stands where the control was left");
    expectEquals(macro::label(state, 0), juce::String("Mix"));
    expectEquals(knob("Mix")->getDescription(), juce::String("Held by macro 1"));

    beginTest("a nudge says which control, and a console knob will do as well");
    click(root, *titled(root, "Learn macro 2"));
    turn(*knob("Bass"), 1);
    expectEquals(static_cast<int>(held(1).size()), 1);
    if (held(1).empty()) return;
    expect(held(1)[0].blockId.empty() && held(1)[0].target == "toneBass");
    expect(std::abs(held(1)[0].max - held(1)[0].min) > 0.3, "to the far end");
    expectEquals(knob("Bass")->getDescription(), juce::String("Held by macro 2"));

    beginTest("the armed key lets go again, and a full macro says so");
    click(root, *titled(root, "Learn macro 3"));
    click(root, *titled(root, "Learn macro 3"));
    expectEquals(services.macroLearn.armed(), -1);
    turn(*knob("Middle"), 40);
    expect(held(2).empty());
    for (const char* target : {"fx.drive", "fx.tone", "fx.level", "inputGain", "outputGain", "enabled", "mix"}) backend.setMacroAssignment(2, "fx-2", target, 0, 1, "linear");
    backend.setMacroAssignment(2, "blk-2", "mix", 0, 1, "linear");
    wait(80);
    click(root, *titled(root, "Learn macro 3"));
    turn(*knob("Treble"), 40);
    expectEquals(static_cast<int>(held(2).size()), kMaxMacroTargets);
    expectEquals(services.toast.message(), juce::String("Macro 3 is full"));

    beginTest("its deck changes a range and a curve, adds from the list, lets go and clears");
    click(root, *titled(root, "Macro 1, Mix settings"));
    wait(80);
    const auto deck = [&] { return dynamic_cast<MacroDeck*>(find(root, [](juce::Component& c) { return dynamic_cast<MacroDeck*>(&c) != nullptr; })); };
    expect(deck() != nullptr);
    if (deck() == nullptr) return;
    auto* end = byHelpPrefix(*deck(), "End:");
    drag(root, *end, [&] { return root.getLocalPoint(end, juce::Point<int>(end->getWidth() - 2, end->getHeight() / 2)); });
    wait(80);
    expectWithinAbsoluteError(held(0)[0].max, 1.0, 0.03);
    click(root, *byHelpPrefix(*deck(), "Curve:"));
    wait(50);
    expectEquals(held(0)[0].curve, juce::String("log"));
    clickByHelp(root, "Add control:");
    wait(80);
    fill(root, "Find", "drive");
    wait(50);
    click(root, *titled(*deck(), "Overdrive, Drive"));
    wait(80);
    expectEquals(static_cast<int>(held(0).size()), 2);
    expectEquals(held(0).back().target, juce::String("fx.drive"));
    clickByHelp(root, "Let go:");
    wait(80);
    expectEquals(static_cast<int>(held(0).size()), 1);
    clickByHelp(root, "Clear macro:");
    wait(80);
    expect(held(0).empty());
    services.chain.undo();
    wait(50);
    expectEquals(static_cast<int>(held(0).size()), 1);
    deck()->dismiss();

    beginTest("the slide starts a morph from what plays, says what switches, and keeps the sound");
    auto* slide = byHelpPrefix(root, "Morph:");
    expect(slide != nullptr && !state.morph);
    const auto to = [&](float x) { return root.getLocalPoint(slide, juce::Point<int>(juce::roundToInt(x * static_cast<float>(slide->getWidth())), slide->getHeight() / 2)); };
    drag(root, *slide, [&] { return to(0.8f); });
    wait(50);
    expect(state.morph.has_value());
    if (!state.morph) return;
    expect(state.morph->from == 0 && state.morph->to == 1);
    expectWithinAbsoluteError(backend.parameter("morph")->getValue(), 0.8f, 0.06f);
    expect(titled(root, "1 control switches halfway") != nullptr);
    click(root, *titled(root, "Keep this blend"));
    wait(50);
    expect(!state.morph && titled(root, "Keep this blend") == nullptr);
    clickByHelp(root, "Morph to:");
    wait(50);
    clickByHelp(root, "Morph to:");  // the menu's own row would be next; the key closes it
    wait(50);

    beginTest("closing while a macro waits is safe");
    click(root, *titled(root, "Learn macro 5"));
    clickByHelp(root, "Macros:");
    wait(50);
    expect(!strip());
    expectEquals(services.macroLearn.armed(), -1);
    expectEquals(services.toast.message(), juce::String());
    root.showView(StudioView::stage);
    wait(50);
    expect(byHelpPrefix(root, "Morph:") != nullptr);
    expect(unnamedFocusables(root).isEmpty(), unnamedFocusables(root).joinIntoString("; "));
    host.setSize(720, 440);
    wait(50);
    expect(byHelpPrefix(root, "Morph:") == nullptr, "no room for it over the switches");
  }
};
MacroTests macroTests;

// How a learned control plays.
struct MidiOptionTests : juce::UnitTest {
  MidiOptionTests() : juce::UnitTest("MIDI mapping options", "ui") {}

  void runTest() override {
    beginTest("a mapping is offered what the engine takes for it");
    const auto choices = [](const char* target, MidiSource source, int number) { return midi::choicesFor({target, source, number}); };
    expect(!choices("tapTempo", MidiSource::cc, 1).any && !choices("sceneNext", MidiSource::note, 60).any);
    const auto pedal = choices("morph", MidiSource::cc, 11), high = choices("morph", MidiSource::cc, 64), note = choices("morph", MidiSource::note, 60),
               power = choices("block1Power", MidiSource::cc, 11);
    expect(pedal.follows && pedal.range && pedal.highRes);
    expect(high.follows && !high.highRes);
    expect(note.any && note.range && !note.follows && !note.highRes);
    expect(power.any && !power.range && !power.follows && !power.highRes);
    for (const char* id : {"scenePrevious", "sceneNext", "scene1", "scene4", "tapTempo", "macro8", "morph"}) expect(midi::targetById(id) != nullptr, id);
    expectEquals(midi::behaviorLabel({"block1Power", MidiSource::cc, 64}), juce::String("Toggle"));
    expectEquals(midi::behaviorLabel({"morph", MidiSource::cc, 11, 0.2, 0.85, true}), juce::String::fromUTF8("Absolute \xc2\xb7 20 to 85% \xc2\xb7 Inverted"));

    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("rig-midi");
    beginTest("the options open under their row, and each reaches the mapping");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    ScaledHost host(backend, *scenario, fixtures.root);
    wait(100);
    auto& root = host.pluginRoot();
    openMidi(root);
    const auto mapping = [&](const char* id) { return *root.services().midiMap.state()->mappingFor(id); };
    const auto absolute = [&] { return byHelpPrefix(root, "Absolute:"); };
    expect(titled(root, "Options for Next Snapshot") == nullptr || !titled(root, "Options for Next Snapshot")->isVisible(), "a trigger only fires");
    expect(absolute() == nullptr);
    click(root, *titled(root, "Options for Morph"));
    wait(50);
    expect(absolute() != nullptr);
    if (absolute() == nullptr) return;
    expect(unnamedFocusables(root).isEmpty(), unnamedFocusables(root).joinIntoString("; "));
    juce::Component::SafePointer<juce::Component> invert(byHelpPrefix(root, "Invert:"));
    click(root, *invert);
    wait(50);
    expect(invert != nullptr, "the row stands while its options change");
    expect(mapping("morph").invert);
    clickByHelp(root, "14-bit:");
    wait(50);
    expect(mapping("morph").highRes);
    clickByHelp(root, "Curve:");
    wait(50);
    expectEquals(mapping("morph").curve, juce::String("linear"));
    auto* to = dynamic_cast<Slide*>(titled(root, "To"));
    expect(to != nullptr);
    if (to == nullptr) return;
    to->keyPressed(juce::KeyPress(juce::KeyPress::homeKey));
    wait(50);
    expectEquals(mapping("morph").max, 0.0);
    clickByHelp(root, "Momentary:");
    wait(50);
    expectEquals(mapping("morph").mode, juce::String("momentary"));
    expect(byHelpPrefix(root, "Curve:") == nullptr, "a switch has no way between its ends");

    beginTest("one row at a time, and a removed mapping takes its options along");
    click(root, *titled(root, "Options for Block 1 Power"));
    wait(50);
    expect(absolute() == nullptr && byHelpPrefix(root, "From:") == nullptr);
    clickByHelp(root, "Toggle:");
    wait(50);
    expectEquals(mapping("block1Power").mode, juce::String("toggle"));
    click(root, *titled(root, "Remove Block 1 Power"));
    wait(50);
    expect(root.services().midiMap.state()->mappingFor("block1Power") == nullptr && byHelpPrefix(root, "Toggle:") == nullptr);
  }
};
MidiOptionTests midiOptionTests;

// What a block says when it is unwell, and the output that was cut.
struct HealthTests : juce::UnitTest {
  HealthTests() : juce::UnitTest("Block health", "ui") {}

  void runTest() override {
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("main-pedals");
    beginTest("a block that clips says so on its gear, and is quiet once cleared");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    backend.setFaults("fx-5", 3);  // from before the editor opened
    ScaledHost host(backend, *scenario, fixtures.root);
    auto& root = host.pluginRoot();
    auto& health = root.services().health;
    const auto quiet = R"("fx-1": {"in": -14, "out": -12, "reduction": 6.5}, "fx-2": {"in": -12, "out": -8})";
    setLevels(backend, quiet);
    wait(700);
    const auto says = [&](const std::string& id) { return tileOf(root, id)->getHelpText(); };
    for (const char* id : {"fx-1", "fx-2", "fx-3", "fx-5"}) expect(health.of(id) == BlockTrouble::none, id);
    setLevels(backend, R"("fx-1": {"in": -14, "out": -12}, "fx-2": {"in": 2, "out": 1.5}, "fx-3": {"in": 2, "out": -8})");
    wait(700);
    expect(health.of("fx-2") == BlockTrouble::hotOut);
    expect(health.of("fx-3") == BlockTrouble::none, "what came in hot is said where it began");
    expect(says("fx-2").contains("Turn Out down"), says("fx-2"));
    setLevels(backend, quiet);
    root.services().panels.setOpen(Panels::Id::inspector, true);
    root.inspect("fx-2");
    wait(100);
    expect(titled(root, "Clear warning") != nullptr, "the clip stays until it is seen");
    if (titled(root, "Clear warning") == nullptr) return;
    expect(unnamedFocusables(root).isEmpty(), unnamedFocusables(root).joinIntoString("; "));
    click(root, *titled(root, "Clear warning"));
    wait(50);
    expect(health.of("fx-2") == BlockTrouble::none && titled(root, "Clear warning") == nullptr);
    expect(says("fx-2").contains("Click: open"), says("fx-2"));

    beginTest("a broken signal is a fault until cleared, and again when it comes back");
    backend.setFaults("fx-3", 1);
    wait(700);
    expect(health.of("fx-3") == BlockTrouble::fault && health.of("fx-5") == BlockTrouble::none);
    health.clear("fx-3");
    expect(health.of("fx-3") == BlockTrouble::none);
    wait(600);
    expect(health.of("fx-3") == BlockTrouble::none);
    backend.setFaults("fx-3", 2);
    wait(700);
    expect(health.of("fx-3") == BlockTrouble::fault);

    beginTest("a capture the engine gave up on can be loaded again");
    backend.switchOff("blk-2");
    root.inspect("blk-2");
    wait(700);
    expect(health.of("blk-2") == BlockTrouble::off);
    expect(says("blk-2").contains("Switched off"), says("blk-2"));
    health.clear("blk-2");
    expect(health.of("blk-2") == BlockTrouble::off, "it is still off");
    expect(titled(root, "Load again") != nullptr);
    if (titled(root, "Load again") == nullptr) return;
    click(root, *titled(root, "Load again"));
    wait(700);
    expect(health.of("blk-2") == BlockTrouble::none && titled(root, "Load again") == nullptr);

    beginTest("only a pedal that turns the level down has a reduction meter");
    const auto meter = [&] { return byHelpPrefix(root, "Reduction:") != nullptr; };
    root.inspect("fx-1");
    wait(50);
    expect(meter());
    expectEquals(root.services().meters.reduction("fx-1"), 6.5f);
    root.inspect("fx-2");
    wait(50);
    expect(!meter());

    beginTest("an output that was cut says so and is heard again with one click");
    const auto resume = [&] {
      return find(root, [](juce::Component& c) { return dynamic_cast<AlertActionButton*>(&c) != nullptr && c.isVisible() && c.getParentComponent()->isVisible() && c.getName() == "Resume"; });
    };
    backend.setRunaway();
    wait(200);
    expect(resume() != nullptr);
    if (resume() == nullptr) return;
    click(root, *resume());
    wait(200);
    expect(!root.services().meters.runaway() && resume() == nullptr);
  }
};
HealthTests healthTests;

// Saving a run of blocks, and getting it back out of the library.
struct GroupTests : juce::UnitTest {
  GroupTests() : juce::UnitTest("Groups", "ui") {}

  void runTest() override {
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("main-pedals");
    beginTest("shift-click marks a run, and it is saved under its name");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    ScaledHost host(backend, *scenario, fixtures.root);
    wait(100);
    auto& root = host.pluginRoot();
    auto& services = root.services();
    auto& groups = services.groups;
    const auto chain = [&] {
      juce::StringArray names;
      for (const auto& item : services.chain.state().chain)
        names.add(item.isInsert ? juce::String("-") : item.fx ? juce::String(item.fx->spec->id) : item.tone.gear);
      return names.joinIntoString(" ");
    };
    const auto key = [&] { return titled(root, "Save group"); };
    const auto before = chain();
    expect(key() == nullptr);
    shiftClick(*tileOf(root, "fx-1"));
    expect(key() != nullptr);
    shiftClick(*tileOf(root, "fx-2"));
    expect(services.panels.isOpen(Panels::Id::inspector) == false, "a shift-click opens nothing");
    click(root, *key());
    wait(50);
    fill(root, "Group name", "Front end");
    clickByHelp(root, "Save:");
    wait(80);
    expectEquals(chain(), before);
    groups.refresh();
    expectEquals(static_cast<int>(groups.all().size()), 1);
    if (groups.all().empty()) return;
    expectEquals(groups.all()[0].name, juce::String("Front end"));
    expectEquals(static_cast<int>(groups.all()[0].gear.size()), 2);
    expect(key() == nullptr, "the marking goes once it is saved");

    beginTest("a name that is taken never replaces the group that has it");
    expectEquals(groups.save("front end", "blk-2", "blk-3"), juce::String("front end 2"));
    expectEquals(static_cast<int>(groups.all().size()), 2);

    beginTest("the keyboard marks and lets go");
    auto* tile = dynamic_cast<GalleryTile*>(tileOf(root, "fx-1"));
    const juce::KeyPress right(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0);
    tile->keyPressed(right);
    tile->keyPressed(right);
    expect(key() != nullptr);
    if (auto* bench = tile->findParentComponentOfClass<ChainView>()) bench->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    expect(key() == nullptr);

    beginTest("a click drops the group into the first free slot, as one step to undo");
    root.setBrowserShown(true);
    clickByHelp(root, "Groups:");
    wait(50);
    const auto place = [&](const juce::String& name) { return titled(root, name); };
    expect(place("Front end") != nullptr && unnamedFocusables(root).isEmpty(), unnamedFocusables(root).joinIntoString("; "));
    if (place("Front end") == nullptr) return;
    click(root, *place("Front end"));
    wait(80);
    const auto added = chain();
    expect(added != before && added.contains("delay compressor overdrive reverb"), added);
    services.chain.undo();
    wait(50);
    expectEquals(chain(), before);

    beginTest("carried, it lands between the two blocks it is let go between");
    drag(root, *place("Front end"), [&] {
      auto* over = tileOf(root, "blk-2");
      return over != nullptr ? root.getLocalArea(over, over->getLocalBounds()).getRelativePoint(0.1f, 0.5f) : juce::Point<int>(700, 300);
    });
    wait(80);
    expect(chain().startsWith("compressor overdrive compressor overdrive"), chain());
    services.chain.undo();
    wait(50);
    drag(root, *place("Front end"), [&] { return juce::Point<int>(root.getWidth() / 2, 6); });
    wait(50);
    expectEquals(chain(), before);

    beginTest("rename keeps what is in it; delete can be undone, until the next");
    const auto id = groups.all()[0].id;
    expect(groups.rename(id, "Touch"));
    wait(50);
    expect(place("Touch") != nullptr && groups.all()[0].gear.size() == 2);
    clickByHelp(root, "Delete this group");
    wait(50);
    expectEquals(groups.leaving(), id);
    expectEquals(backend.getGroups().size(), 2, "still on disk");
    expect(place("Undo deleting Touch") != nullptr);
    clickByHelp(root, "Undo: puts the group back");
    wait(50);
    expect(groups.leaving().isEmpty() && place("Touch") != nullptr);
    groups.remove(id);
    groups.remove(groups.all()[1].id);
    expectEquals(backend.getGroups().size(), 1);
    expectEquals(backend.getGroups()[0]["name"].toString(), juce::String("front end 2"));

    beginTest("the tabs fit the narrowest library, and its scroller is the shelf's");
    services.panels.setWidth(Panels::Id::library, workspace::kLibrary.least);
    wait(50);
    auto* library = dynamic_cast<Library*>(find(root, [](juce::Component& c) { return dynamic_cast<Library*>(&c) != nullptr; }));
    expect(library != nullptr);
    if (library == nullptr) return;
    expectEquals(library->getWidth(), workspace::kLibrary.least);
    auto* tabs = titled(*library, "Library tabs");
    auto* close = byHelpPrefix(*library, "Close:");
    expect(tabs != nullptr && close != nullptr && tabs->getX() >= 0 && tabs->getRight() <= close->getX());
    auto* shelf = find(root, [](juce::Component& c) { return dynamic_cast<GroupShelf*>(&c) != nullptr; });
    expect(shelf != nullptr && shelf->isParentOf(&library->scroller()));
    root.setBrowserShown(false);
    root.setBrowserShown(true);
    expect(find(root, [](juce::Component& c) { return dynamic_cast<GroupShelf*>(&c) != nullptr; }) != nullptr, "the tab is remembered");
  }
};
GroupTests groupTests;

}  // namespace

}  // namespace t3k::ui::testbed
