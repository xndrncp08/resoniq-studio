// The window: where everything goes at every size, the zoom, the panels, and
// the real interface laid out across them with nothing cut off or on top of
// anything else. Run with the rest under `UiTestbed --selftest`.

#include <juce_gui_basics/juce_gui_basics.h>

#include "Drive.h"
#include "Host.h"
#include "MockBackend.h"
#include "core/Equipment.h"
#include "core/Workspace.h"
#include "services/Panels.h"
#include "services/Zoom.h"
#include "views/AppMenu.h"
#include "views/Faceplate.h"
#include "views/HintBar.h"
#include "views/PluginHeader.h"
#include "views/block/BlockCard.h"
#include "views/block/Inspector.h"
#include "views/browser/Library.h"
#include "views/gallery/ChainView.h"
#include "views/gallery/ToneTile.h"
#include "widgets/Clickable.h"
#include "widgets/DbMeter.h"
#include "widgets/Divider.h"
#include "widgets/Knob.h"

namespace t3k::ui::testbed {

namespace {

using workspace::arrange;
using workspace::Places;
using workspace::Room;

struct WorkspaceTests : juce::UnitTest {
  WorkspaceTests() : juce::UnitTest("Workspace", "ui") {}

  void runTest() override {
    beginTest("every size and arrangement is filled with no overlap and no gap");
    int bad = 0;
    juce::String first;
    const auto check = [&](bool ok, const char* what, const Room& r) {
      if (ok || bad++ > 0) return;
      first = juce::String(what) + " at " + juce::String(r.width) + "x" + juce::String(r.height) + " library " +
              juce::String(r.libraryOpen ? r.libraryWidth : 0) + " inspector " + juce::String(r.inspectorOpen ? r.inspectorWidth : 0);
    };
    for (int width = workspace::kMinWidth; width <= 3840; width += 13)
      for (const int height : {workspace::kMinHeight, 700, 1440})
        for (int flags = 0; flags < 32; ++flags)
          for (const int wide : {0, 1, 2}) {
            Room r;
            r.width = width;
            r.height = height;
            r.libraryOpen = (flags & 1) != 0;
            r.inspectorOpen = (flags & 2) != 0;
            r.consoleOpen = (flags & 4) != 0;
            r.banner = (flags & 8) != 0;
            r.trayOpen = (flags & 16) != 0;
            const auto pick = [wide](const workspace::Panel& p) { return wide == 0 ? p.least : wide == 1 ? p.preferred : p.most; };
            r.libraryWidth = pick(workspace::kLibrary);
            r.inspectorWidth = pick(workspace::kInspector);
            const Places p = arrange(r);
            const juce::Rectangle<int> all(width, height);
            check(p.bench.getWidth() >= workspace::kBenchMin, "the bench is too narrow", r);
            // Lowest with the tray and a banner in the least window: it scrolls.
            check(p.bench.getHeight() > (r.trayOpen && r.banner ? 60 : 90), "the bench is too low", r);
            check(p.page.getHeight() == p.bench.getHeight() && p.page.getWidth() == width, "a page has another place than the bench", r);
            int area = p.rail.getHeight() * width + p.banner.getHeight() * width + p.strip.getHeight() * width +
                       p.console.getHeight() * width + p.tray.getHeight() * width + p.bench.getWidth() * p.bench.getHeight();
            std::vector<juce::Rectangle<int>> boxes{p.rail, p.banner, p.strip, p.console, p.tray, p.bench};
            const auto panel = [&](const juce::Rectangle<int>& box, bool open, bool floats, const workspace::Panel& limits) {
              check(open != box.isEmpty(), "a panel is missing or stray", r);
              if (!open) return;
              check(all.contains(box), "a panel leaves the window", r);
              if (floats) {
                check(p.bench.getWidth() - box.getWidth() >= workspace::kFloatGap, "a floating panel covers the bench", r);
                return;
              }
              check(box.getWidth() >= limits.least && box.getWidth() <= limits.most, "a panel is outside its limits", r);
              area += box.getWidth() * box.getHeight();
              boxes.push_back(box);
            };
            panel(p.library, r.libraryOpen, p.libraryFloats, workspace::kLibrary);
            panel(p.inspector, r.inspectorOpen, p.inspectorFloats, workspace::kInspector);
            check(area == width * height, "the window is not filled", r);
            for (size_t i = 0; i < boxes.size(); ++i)
              for (size_t j = i + 1; j < boxes.size(); ++j)
                check(!boxes[i].intersects(boxes[j]), "two regions overlap", r);
          }
    expectEquals(bad, 0, first);

    beginTest("a wider window gives the bench its room; the panels keep their widths");
    Room r;
    r.height = 900;
    r.libraryOpen = r.inspectorOpen = true;
    r.width = 1400;
    const auto small = arrange(r);
    r.width = 2400;
    const auto large = arrange(r);
    expectEquals(large.library.getWidth(), small.library.getWidth());
    expectEquals(large.inspector.getWidth(), small.inspector.getWidth());
    expectEquals(large.bench.getWidth() - small.bench.getWidth(), 1000);
    expectEquals(large.rail.getHeight(), small.rail.getHeight());
  }
};

struct ZoomTests : juce::UnitTest {
  ZoomTests() : juce::UnitTest("Zoom and panels", "ui") {}

  void runTest() override {
    beginTest("steps run from 75% to 200% and stop there");
    UiPrefs prefs;
    {
      Zoom zoom(prefs);
      expectEquals(zoom.factor(), 1.0);
      for (int i = 0; i < 30; ++i) zoom.step(1);
      expectEquals(zoom.factor(), 2.0);
      for (int i = 0; i < 30; ++i) zoom.step(-1);
      expectEquals(zoom.factor(), 0.75);
      zoom.set(9.0);
      expectEquals(zoom.factor(), 2.0);
      zoom.set(1.25);
      expectEquals(zoom.label(), juce::String("125%"));
    }
    beginTest("the zoom is remembered, and a damaged value is not believed");
    expectEquals(Zoom(prefs).factor(), 1.25);
    prefs.set("studio.zoom", "banana");
    expectEquals(Zoom(prefs).factor(), 0.75);  // text reads as 0: the least, never nothing

    beginTest("a window's size leaves the zoom alone, except when it is asked to fit");
    {
      Zoom zoom(prefs);
      zoom.actualSize();
      zoom.setWindow(3000, 2000);
      expectEquals(zoom.factor(), 1.0);
      zoom.fitWindow();
      expect(zoom.fitsWindow());
      expectEquals(zoom.factor(), 2.0);
      zoom.setWindow(workspace::kFitWidth, workspace::kFitHeight);
      expectEquals(zoom.factor(), 1.0);
      zoom.setWindow(1500, workspace::kFitHeight);
      expectEquals(zoom.factor(), 1.0);  // the shorter side decides
      zoom.setWindow(100, 100);
      expectEquals(zoom.factor(), 0.75);
      expect(Zoom(prefs).fitsWindow(), "fitting is remembered");
      zoom.step(1);
      expect(!zoom.fitsWindow(), "a step leaves fitting");
    }

    beginTest("fitting at actual size still updates the zoom indicator");
    {
      struct Observer : Zoom::Listener {
        void zoomChanged() override { ++changes; }
        int changes = 0;
      } observer;
      Zoom zoom(prefs);
      zoom.actualSize();
      zoom.setWindow(workspace::kFitWidth, workspace::kFitHeight);
      zoom.addListener(&observer);
      zoom.fitWindow();
      zoom.actualSize();
      zoom.removeListener(&observer);
      expectEquals(observer.changes, 2);
    }

    beginTest("panels remember whether they are open and how wide");
    {
      Panels panels(prefs);
      panels.setOpen(Panels::Id::library, true);
      panels.setWidth(Panels::Id::library, 9999);
      expectEquals(panels.width(Panels::Id::library), workspace::kLibrary.most);
      panels.setWidth(Panels::Id::library, 400);
      panels.keepWidth(Panels::Id::library);
      panels.toggle(Panels::Id::console);
    }
    Panels again(prefs);
    expect(again.isOpen(Panels::Id::library) && !again.isOpen(Panels::Id::console));
    expectEquals(again.width(Panels::Id::library), 400);
    again.resetWidth(Panels::Id::library);
    expectEquals(again.width(Panels::Id::library), workspace::kLibrary.preferred);
  }
};

struct WindowTests : juce::UnitTest {
  WindowTests() : juce::UnitTest("Window layout", "ui") {}

  template <typename T>
  static T* findView(juce::Component& root) {
    return dynamic_cast<T*>(drive::find(root, [](juce::Component& c) { return dynamic_cast<T*>(&c) != nullptr; }));
  }
  static juce::String nameOf(juce::Component& c) {
    return c.getTitle().isNotEmpty() ? c.getTitle() : c.getName().isNotEmpty() ? c.getName() : c.getHelpText().upToFirstOccurrenceOf(":", false, false);
  }

  // Every control in a region: inside its parents (up to a scroller, which
  // may hold more than it shows) and clear of the others.
  juce::String faults(juce::Component& root, juce::Component& region) {
    struct Control {
      juce::Component* c;
      juce::Rectangle<int> box;
    };
    std::vector<Control> controls;
    juce::StringArray wrong;
    const std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
      if (!c.isVisible()) return;
      if (dynamic_cast<Clickable*>(&c) != nullptr || dynamic_cast<Knob*>(&c) != nullptr) {
        controls.push_back({&c, root.getLocalArea(&c, c.getLocalBounds())});
        for (auto* p = c.getParentComponent(); p != nullptr && p != &root; p = p->getParentComponent()) {
          if (dynamic_cast<juce::Viewport*>(p->getParentComponent()) != nullptr) break;
          if (!p->getLocalBounds().expanded(1).contains(p->getLocalArea(&c, c.getLocalBounds())))
            wrong.add(nameOf(c) + " is cut off by " + (nameOf(*p).isNotEmpty() ? nameOf(*p) : juce::String(typeid(*p).name())));
        }
        return;
      }
      for (auto* child : c.getChildren()) walk(*child);
    };
    walk(region);
    for (size_t i = 0; i < controls.size(); ++i)
      for (size_t j = i + 1; j < controls.size(); ++j)
        if (controls[i].box.reduced(1).intersects(controls[j].box.reduced(1)))
          wrong.add(nameOf(*controls[i].c) + " is over " + nameOf(*controls[j].c));
    return wrong.joinIntoString("; ");
  }

  void runTest() override {
    beginTest("nothing is cut off or overlaps, at any window size, zoom or arrangement");
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* mono = fixtures.find("main-mono");
    const auto* stereo = fixtures.find("main-stereo");
    const auto* studio = fixtures.find("studio-narrow");
    expect(mono != nullptr && stereo != nullptr && studio != nullptr);
    if (mono == nullptr || stereo == nullptr || studio == nullptr) return;

    for (const auto* scenario : {mono, stereo, studio}) {
      MockBackend backend(scenario->data);
      ScaledHost host(backend, *scenario, fixtures.root);
      drive::wait(50);
      auto& root = host.pluginRoot();
      auto& services = root.services();
      for (const double zoom : {0.75, 1.0, 1.5, 2.0}) {
        services.zoom.set(zoom);
        for (const auto& size : {juce::Point<int>(720, 440), {900, 600}, {1024, 640}, {1280, 800}, {1512, 944}, {1920, 1080}, {3840, 2100}})
          for (int open = 0; open < 4; ++open) {
            services.panels.setOpen(Panels::Id::library, (open & 1) != 0);
            services.panels.setOpen(Panels::Id::inspector, (open & 2) != 0);
            host.setSize(size.x, size.y);
            const auto where = scenario->id + " " + juce::String(size.x) + "x" + juce::String(size.y) + " at " +
                               services.zoom.label() + " panels " + juce::String(open);
            expect(root.getWidth() >= workspace::kMinWidth && root.getHeight() >= workspace::kMinHeight, where + ": too small a layout");
            for (juce::Component* region : std::initializer_list<juce::Component*>{
                     findView<PluginHeader>(root), findView<Faceplate>(root), findView<HintBar>(root), findView<Inspector>(root)}) {
              if (region == nullptr) continue;
              const auto wrong = faults(root, *region);
              expect(wrong.isEmpty(), where + ": " + wrong);
            }
            // The console fits without scrolling, with the modules it has at first.
            if (auto* console = findView<Faceplate>(root))
              if (auto* hidden = drive::find(*console, [&root](juce::Component& c) {
                    return (dynamic_cast<Knob*>(&c) != nullptr || dynamic_cast<DbMeter*>(&c) != nullptr) &&
                           !root.getLocalBounds().contains(root.getLocalArea(&c, c.getLocalBounds()));
                  }))
                expect(false, where + ": out of sight in the console: " + (hidden->getTitle().isNotEmpty() ? hidden->getTitle() : juce::String("a meter")));
          }
      }
    }

    MockBackend backend(mono->data);
    ScaledHost host(backend, *mono, fixtures.root);
    drive::wait(50);
    auto& root = host.pluginRoot();
    auto& services = root.services();
    auto* bench = findView<ChainView>(root);
    expect(bench != nullptr);
    if (bench == nullptr) return;

    beginTest("a larger window shows more; it does not magnify");
    host.setSize(1280, 800);
    const auto* rail = findView<PluginHeader>(root);
    const int before = bench->getWidth();
    host.setSize(2560, 1440);
    expectEquals(services.zoom.factor(), 1.0);
    expectEquals(rail->getHeight(), workspace::kRail);
    expectEquals(bench->getWidth(), before + 1280);
    expectEquals(root.getWidth(), 2560);

    beginTest("zooming draws the same window with less room");
    services.zoom.set(2.0);
    expectEquals(root.getWidth(), 1280);
    expectEquals(host.getWidth(), 2560);
    services.zoom.actualSize();

    beginTest("at 200% the keyboard can reach both corners of a small window");
    host.setSize(720, 440);
    services.zoom.set(2.0);
    if (auto* viewport = root.findParentComponentOfClass<RootViewport>()) {
      auto* strip = findView<HintBar>(root);
      viewport->reveal(*strip, 0);
      expect(viewport->getViewPositionY() > 0);
      viewport->reveal(*rail, 0);
      expectEquals(viewport->getViewPositionY(), 0);
    } else expect(false);
    services.zoom.actualSize();

    beginTest("the gear stays between its least and most size and keeps its shape");
    for (const auto& size : {juce::Point<int>(720, 440), {1280, 800}, {3840, 2100}}) {
      host.setSize(size.x, size.y);
      const auto* tile = findView<ToneTile>(root);
      expect(tile != nullptr);
      if (tile == nullptr) return;
      expect(tile->getWidth() >= gallery::kTileLeast && tile->getWidth() <= gallery::kTileMost,
             "a tile of " + juce::String(tile->getWidth()) + " in " + juce::String(size.x));
    }

    beginTest("a plugin cannot enter a page that needs a workstation");
    root.showView(StudioView::lab);
    expect(root.view() == StudioView::rig);
    root.showView(StudioView::track);
    expect(root.view() == StudioView::rig);

    beginTest("the zoom keys");
    host.setSize(1280, 800);
    const auto cmd = juce::ModifierKeys::commandModifier;
    expect(!root.zoomKey(juce::KeyPress('=', cmd, 0)), "a host keeps its keys while the plugin has no focus");
    auto app = mono->data.clone();
    app["chain"].getDynamicObject()->setProperty("standalone", true);
    MockBackend appBackend(app);
    ScaledHost appHost(appBackend, Scenario{mono->id, app, mono->hasDrive}, fixtures.root);
    drive::wait(50);
    auto& appRoot = appHost.pluginRoot();
    auto& appZoom = appRoot.services().zoom;
    const auto press = [&](int code) { return appRoot.zoomKey(juce::KeyPress(code, cmd, 0)); };
    expect(press('='));
    expectEquals(appZoom.factor(), 1.1);
    expect(press('-'));
    expect(press('-'));
    expectEquals(appZoom.factor(), 0.9);
    expect(press('0'));
    expectEquals(appZoom.factor(), 1.0);

#if JUCE_MAC
    beginTest("the menu bar's commands do what the window's own controls do");
    {
      AppMenu menu(appRoot);
      const auto choose = [&](AppMenu::Command command) {
        expect(menu.perform(juce::ApplicationCommandTarget::InvocationInfo(command)));
        drive::wait(20);
      };
      auto& panels = appRoot.services().panels;
      const bool tones = panels.isOpen(Panels::Id::library);
      choose(AppMenu::library);
      expect(panels.isOpen(Panels::Id::library) != tones && appRoot.browserShown() != tones);
      choose(AppMenu::library);
      choose(AppMenu::stage);
      expect(appRoot.view() == StudioView::stage);
      choose(AppMenu::console);
      expect(appRoot.view() == StudioView::rig && panels.isOpen(Panels::Id::console), "a panel brings the rig to the front");
      choose(AppMenu::fitWindow);
      expect(appZoom.fitsWindow());
      choose(AppMenu::actualSize);
      expect(!appZoom.fitsWindow() && juce::exactlyEqual(appZoom.factor(), 1.0));
      choose(AppMenu::settings);
      expect(appRoot.settings() != nullptr);
      choose(AppMenu::rig);
      expect(appRoot.settings() == nullptr);
      juce::Array<juce::CommandID> all;
      menu.getAllCommands(all);
      juce::StringArray keys;
      for (const auto id : all) {
        juce::ApplicationCommandInfo info(id);
        menu.getCommandInfo(id, info);
        expect(info.shortName.isNotEmpty() && info.defaultKeypresses.size() == 1, "command " + juce::String(id));
        keys.add(info.defaultKeypresses[0].getTextDescription());
      }
      keys.removeDuplicates(false);
      expectEquals(keys.size(), all.size(), "no two share a shortcut");
    }
#endif

    beginTest("a click on gear opens the inspector on it, and the panel closes again");
    auto* tile = findView<ToneTile>(root);
    expect(tile != nullptr);
    if (tile == nullptr) return;
    drive::click(root, *tile);
    drive::wait(50);
    expect(root.inspectorShown() && findView<BlockCard>(root) != nullptr);
    if (!root.inspectorShown()) return;
    expect(!root.places().inspectorFloats, "there is room to dock it at 1280");
    expectEquals(bench->getRight(), root.places().inspector.getX());
    expect(root.closeFrontScreen() == false || !root.inspectorShown(), "a docked panel is not a screen in front");

    beginTest("a divider changes a panel's width and keeps it within its limits");
    Divider* edge = nullptr;
    for (auto* child : root.getChildren())
      if (auto* d = dynamic_cast<Divider*>(child); d != nullptr && d->isVisible()) edge = d;
    expect(edge != nullptr);
    if (edge == nullptr) return;
    const int was = root.places().inspector.getWidth();
    expect(edge->keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    expect(root.places().inspector.getWidth() > was, "left widens the panel at the right");
    expect(root.getComponentAt(edge->getBounds().getCentre()) == edge, "the divider owns its hit area");
    auto handler = edge->createAccessibilityHandler();
    auto* value = handler->getValueInterface();
    expect(value && !value->isReadOnly());
    if (!value) return;
    value->setValue(420);
    expectEquals(root.places().inspector.getWidth(), 420);
    value->setValue(5000);
    expectEquals(root.places().inspector.getWidth(), workspace::kInspector.most);
    services.panels.setWidth(Panels::Id::inspector, 5000);
    expectEquals(root.places().inspector.getWidth(), workspace::kInspector.most);
    host.setSize(840, 600);
    const int squeezed = root.places().inspector.getWidth();
    expect(squeezed < workspace::kInspector.most);
    expect(edge->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    expectEquals(root.places().inspector.getWidth(), squeezed - Divider::kStep);
    services.panels.resetWidth(Panels::Id::inspector);

    beginTest("a narrow window floats the panel over the bench, and Escape puts it away");
    host.setSize(workspace::kMinWidth, 600);
    expect(root.places().inspectorFloats);
    expectEquals(bench->getWidth(), workspace::kMinWidth);
    expect(root.closeFrontScreen());
    drive::wait(50);
    expect(!root.inspectorShown());

    beginTest("both panels, folded console, and every screen that covers them at the least size");
    services.panels.setOpen(Panels::Id::library, true);
    services.panels.toggle(Panels::Id::console);
    expect(root.browserShown());
    expectEquals(findView<Faceplate>(root)->getHeight(), workspace::kConsoleFolded);
    services.panels.toggle(Panels::Id::console);
    services.panels.setOpen(Panels::Id::library, false);
    root.setTunerShown(true);
    host.setSize(workspace::kMinWidth, workspace::kMinHeight);
    expect(root.tunerShown());
    root.setTunerShown(false);
  }
};

WorkspaceTests workspaceTests;
ZoomTests zoomTests;
WindowTests windowTests;

}  // namespace

}  // namespace t3k::ui::testbed
