// Unit tests for what Studio adds to the interface. They register themselves
// and run with the rest under `UiTestbed --selftest` (see SelfTests.cpp).

#include <juce_gui_basics/juce_gui_basics.h>

#include "Drive.h"
#include "Host.h"
#include "MockBackend.h"
#include "core/Equipment.h"
#include "services/ChainStore.h"
#include "services/UiClock.h"
#include "views/StageView.h"
#include "views/gallery/RigStrip.h"
#include "widgets/NeedleMeter.h"

namespace t3k::ui::testbed {

namespace {

struct PedalStoreTests : juce::UnitTest {
  PedalStoreTests() : juce::UnitTest("Pedals and snapshots", "ui") {}

  void runTest() override {
    MockBackend backend(juce::JSON::parse(R"({"chain":{"revision":1,"chain":[
      {"blockId":"in1","kind":"insert"}]}})"));
    UiClock clock;
    ChainStore store(backend, clock);

    beginTest("a pedal lands on the slot with its own controls");
    const auto id = store.addPedal("delay", "in1");
    const auto* pedal = store.state().findBlock(id);
    expect(pedal != nullptr && pedal->fx.has_value());
    if (pedal == nullptr || !pedal->fx) return;
    expect(store.state().chain.front().blockId == id, "not at the slot it was added to");
    expect(pedal->fx->spec == &fxSpec(FxKind::Delay));
    expect(pedal->fx->values == fxSpec(FxKind::Delay).defaults());

    beginTest("a knob writes through, and a wild value is clamped on the way back");
    const auto& knob = fxSpec(FxKind::Delay).params[0];
    store.setPedalParam(id, knob.id, knob.max);
    store.refresh();
    expectEquals(store.state().findBlock(id)->fx->values[0], knob.max);
    store.setPedalParam(id, knob.id, 1.0e9);
    store.refresh();
    expectEquals(store.state().findBlock(id)->fx->values[0], knob.max);

    beginTest("an unknown pedal is refused, and one from a newer version is not drawn as a pedal");
    expect(store.addPedal("no-such-pedal").empty());
    const auto odd = ChainState::parse(juce::JSON::parse(
        R"({"chain":[{"blockId":"x","kind":"tone","fx":{"kind":"from-the-future","values":{}}}]})"));
    expect(!odd.chain.front().fx.has_value());

    beginTest("snapshots switch and take names");
    expectEquals(store.state().activeSnapshot, 0);
    expect(store.selectSnapshot(2));
    expect(store.renameSnapshot(2, "Lead"));
    expectEquals(store.state().activeSnapshot, 2);
    expectEquals(store.state().snapshotNames[2], juce::String("Lead"));
    expect(!store.selectSnapshot(kNumSnapshots));
    expectEquals(ChainState::parse(juce::JSON::parse(R"({"scenes":{"active":99}})")).activeSnapshot, kNumSnapshots - 1);

    beginTest("a compressor reports its gain reduction");
    const auto levels = MeterLevels::parse(juce::JSON::parse(R"({"blocks":{"c":{"in":-20,"out":-18,"reduction":6.5}}})"));
    expectEquals(levels.blocks.front().reduction, 6.5f);
  }
};

struct EquipmentTests : juce::UnitTest {
  EquipmentTests() : juce::UnitTest("Equipment artwork", "ui") {}

  void runTest() override {
    equipment::Hold hold;
    beginTest("every pedal has a render with a place for each of its controls");
    for (int i = 0; i < kNumFxKinds; ++i) {
      const auto& spec = fxSpec(static_cast<FxKind>(i));
      const auto* shot = equipment::shot(spec.id);
      expect(shot != nullptr && equipment::exists(spec.id), juce::String(spec.id) + " has no render");
      if (shot != nullptr)
        expectEquals(static_cast<int>(shot->knobs.size()), spec.numParams, juce::String(spec.id) + " controls");
    }

    beginTest("a render keeps its shape and paints");
    const auto box = equipment::fit("overdrive", {0, 0, 200, 200});
    expectWithinAbsoluteError(box.getHeight(), 200.0f, 0.01f);
    expect(box.getWidth() < 200.0f);
    juce::Image page(juce::Image::ARGB, 200, 200, true);
    {
      juce::Graphics g(page);
      equipment::draw(g, "overdrive", box);
    }
    expect(page.getPixelAt(100, 100).getAlpha() == 255);
    expect(equipment::shot("no-such-thing") == nullptr);
  }
};

// Stage and the rig strip on the real root view.
struct StageTests : juce::UnitTest {
  StageTests() : juce::UnitTest("Stage", "ui") {}

  void runTest() override {
    beginTest("the strip's keys switch snapshots");
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("stage");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    ScaledHost host(backend, *scenario, fixtures.root);
    drive::wait(100);
    auto& root = host.pluginRoot();
    auto& chain = root.services().chain;
    const auto stage = [&] {
      return dynamic_cast<StageView*>(drive::find(root, [](juce::Component& c) { return dynamic_cast<StageView*>(&c) != nullptr; }));
    };

    // No window here, so "on screen" is every parent being visible.
    const auto shown = [&](juce::Component& c) {
      for (auto* p = &c; p != &root && p != nullptr; p = p->getParentComponent())
        if (!p->isVisible()) return false;
      return true;
    };
    const auto press = [&](const juce::String& title) {
      auto* target = drive::find(root, [&](juce::Component& c) { return c.getTitle() == title && shown(c); });
      expect(target != nullptr, "no control named " + title);
      if (target != nullptr) drive::click(root, *target);
    };

    press("Snapshot C, Lead");
    expectEquals(chain.state().activeSnapshot, 2);
    auto* strip = drive::find(root, [](juce::Component& c) { return dynamic_cast<RigStrip*>(&c) != nullptr; });
    expect(strip != nullptr && shown(*strip));
    if (strip == nullptr) return;

    beginTest("the tab opens Stage over everything");
    press("Stage");
    drive::wait(50);
    expect(stage() != nullptr && root.view() == StudioView::stage);
    if (stage() == nullptr) return;
    expect(!shown(*strip), "the rig is hidden behind it");
    expectEquals(stage()->getBottom(), root.getHeight());
    expect(drive::unnamedFocusables(root).isEmpty(), drive::unnamedFocusables(root).joinIntoString("; "));

    beginTest("1 to 4 switch snapshots, 5 to 8 bypass the pedals, arrows step presets");
    expect(stage()->keyPressed(juce::KeyPress('1', {}, '1')));
    expectEquals(chain.state().activeSnapshot, 0);
    const auto pedal = [&] {
      for (const auto& item : chain.state().chain)
        if (item.fx) return item;
      return ChainItem{};
    };
    const bool before = pedal().params.enabled;
    expect(stage()->keyPressed(juce::KeyPress('5', {}, '5')));
    expect(pedal().params.enabled != before, "the first pedal did not switch");
    expect(!stage()->keyPressed(juce::KeyPress('9', {}, '9')));
    const auto presetId = [&] { return chain.state().preset ? chain.state().preset->id : juce::String(); };
    const auto first = presetId();
    expect(stage()->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    drive::wait(100);
    expect(presetId() != first, "the next preset did not load");
    expect(stage() != nullptr, "a preset change leaves Stage");

    beginTest("Escape leaves, and Stage can be opened again");
    expect(root.closeFrontScreen());  // what Escape does
    expect(stage() == nullptr && root.view() == StudioView::rig && shown(*strip));
    root.showView(StudioView::stage);
    press("Leave Stage");
    drive::wait(50);
    expect(stage() == nullptr, "the button leaves too");

    beginTest("the needle follows its printed scale");
    expect(NeedleMeter::travel(-100.0f) < 0.0f, "rests on the pin");
    expectWithinAbsoluteError(NeedleMeter::travel(0.0f), 0.92f, 0.001f);
    expectEquals(NeedleMeter::travel(20.0f), 1.0f);
    float last = NeedleMeter::travel(-39.9f);
    for (float db = -39.0f; db <= 3.0f; db += 0.5f) {
      const float t = NeedleMeter::travel(db);
      expect(t > last, "not rising at " + juce::String(db));
      last = t;
    }
  }
};

PedalStoreTests pedalStoreTests;
StageTests stageTests;
EquipmentTests equipmentTests;

}  // namespace

}  // namespace t3k::ui::testbed
