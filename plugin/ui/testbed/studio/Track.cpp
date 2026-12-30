// The Track view: captures and tests, over the real workstation.

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"
#include "views/track/ClipView.h"
#include "views/track/Deck.h"
#include "views/track/Edits.h"
#include "views/track/ExportDeck.h"
#include "views/track/Room.h"
#include "views/track/Sessions.h"
#include "views/track/TrackView.h"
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
  // No faster than the disk's thread can follow.
  for (; seconds > 0.0; seconds -= 2.0) {
    backend.playAudio(std::min(2.0, seconds));
    wait(40);
  }
  studio.toggleRecord();
  wait(400);
}

// The first take cut, moved, faded and doubled on a second track: enough of an
// arrangement to look at.
void song(PluginRoot& root) {
  root.services().studio.edit("Arrange", [](resoniq::SessionData& d) {
    const auto bar = static_cast<std::int64_t>(d.tempo.samplesPerBeat(d.sampleRate) * d.tempo.beatsPerBar);
    d.tracks[0].name = "Rhythm";
    const auto first = d.tracks[0].clips[0].id;
    const auto second = resoniq::splitClip(d, first, 2 * bar);
    resoniq::moveClip(d, second, 2 * bar + bar / 2);
    resoniq::setFades(d, second, {bar / 4}, {bar / 2, resoniq::FadeCurve::equalPower});
    const auto lead = resoniq::addTrack(d, resoniq::TrackKind::guitar, "Lead");
    const auto copy = resoniq::duplicateClip(d, first, 5 * bar);
    resoniq::moveClip(d, copy, 5 * bar, lead);
    const auto low = resoniq::addTrack(d, resoniq::TrackKind::guitar, "Low octave");
    const auto deep = resoniq::duplicateClip(d, first, 0);
    resoniq::moveClip(d, deep, bar, low);
    resoniq::findTrack(d, lead)->pan = 0.35;
    resoniq::findTrack(d, low)->pan = -0.4;
    resoniq::findTrack(d, low)->levelDb = -4.5;
    resoniq::findTrack(d, low)->mute = true;
    resoniq::findTrack(d, d.tracks[0].id)->arm = false;
    return true;
  });
  root.services().studio.workstation().setLoop({true, 96000, 4 * 96000});
}

// Two and a half times round a loop of two bars.
void loopTakes(PluginRoot& root, MockBackend& backend) {
  auto& studio = root.services().studio;
  studio.create("Loop");
  studio.workstation().setLoop({true, 0, 192000});
  record(root, backend, 10.0);
}

// Through the menus, as a user would.
void pick(PluginRoot& root, juce::Component& target, const juce::String& row) {
  click(root, target, true);
  wait(50);
  if (auto* item = find(root, [&](juce::Component& c) { return dynamic_cast<MenuRow*>(&c) != nullptr && c.getName() == row; })) click(root, *item);
  wait(50);
}

ClipView* clipView(PluginRoot& root, const juce::String& id = {}) {
  return dynamic_cast<ClipView*>(find(root, [&](juce::Component& c) {
    auto* v = dynamic_cast<ClipView*>(&c);
    return v != nullptr && (id.isEmpty() || v->id() == id);
  }));
}

void unfoldFirst(PluginRoot& root) {
  if (auto* v = clipView(root)) pick(root, *v, "Takes");
  if (auto* head = find(root, [](juce::Component& c) { return dynamic_cast<TrackHead*>(&c) != nullptr; })) pick(root, *head, "Automate");
}

Room* roomOf(PluginRoot& root) {
  return dynamic_cast<Room*>(find(root, [](juce::Component& c) { return dynamic_cast<Room*>(&c) != nullptr; }));
}

bool waitFor(const std::function<bool()>& done, int ms = 5000) {
  for (int waited = 0; !done() && waited < ms; waited += 20) wait(20);
  return done();
}

// Three more rigs in the room, one of them heard.
void reampRoom(PluginRoot& root, MockBackend& backend) {
  root.showView(StudioView::track);
  record(root, backend, 6.0);
  if (auto* v = clipView(root)) pick(root, *v, "Reamp");
  auto* room = roomOf(root);
  if (room == nullptr) return;
  room->addSnapshot(1);
  const auto& presets = root.services().presets.presets();
  for (std::size_t i = 1; i < std::min<std::size_t>(3, presets.size()); ++i) room->addPreset(presets[i].id, presets[i].name);
  waitFor([&] { return std::all_of(room->reamps().runs().begin(), room->reamps().runs().end(), [](const auto& r) { return r->isDone(); }); });
  room->hear(2);
  wait(300);
}

TrackView* trackOf(PluginRoot& root) {
  return dynamic_cast<TrackView*>(find(root, [](juce::Component& c) { return dynamic_cast<TrackView*>(&c) != nullptr; }));
}

void exportDeck(PluginRoot& root, MockBackend& backend, ExportDeck::What what) {
  root.showView(StudioView::track);
  record(root, backend, 6.0);
  auto* view = trackOf(root);
  view->openExports();
  auto* deck = view->exports();
  deck->choose(what);
  if (what == ExportDeck::What::mix) {
    deck->exportTo(backend.sessionsFolder().getChildFile("Slow blues.wav"));
    waitFor([&] { return !deck->isRunning(); });
  }
  wait(300);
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
    {"track-small", "main-mono", R"({"hints": true, "width": 720, "height": 440})",
     [](PluginRoot& root, MockBackend& backend) {
       root.showView(StudioView::track);
       record(root, backend, 9.0);
     }},
    {"track-small-empty", "main-mono", R"({"hints": true, "width": 720, "height": 440})",
     [](PluginRoot& root, MockBackend&) {
       root.showView(StudioView::track);
       wait(100);
     }},
    {"track-song", "main-mono", R"({"hints": true, "width": 1920, "height": 1080})",
     [](PluginRoot& root, MockBackend& backend) {
       root.showView(StudioView::track);
       record(root, backend, 9.0);
       song(root);
       wait(300);
     }},
    {"track-recent", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend&) {
       auto& studio = root.services().studio;
       for (const auto* name : {"Slow blues in A", "Verse idea", "Drop D riff", "2026-12-29 Session"}) studio.create(name);
       studio.close();
       root.showView(StudioView::track);
       wait(100);
     }},
    {"track-takes", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend& backend) {
       root.showView(StudioView::track);
       loopTakes(root, backend);
       auto& studio = root.services().studio;
       const auto clip = studio.data()->tracks[0].clips[0];
       studio.edit("Comp", [&](resoniq::SessionData& d) {
         compPieces(d, clip.id, clip.takes[0].id, 96000, 144000);
         return true;
       });
       studio.edit("Lane", [&](resoniq::SessionData& d) {
         const auto id = d.tracks[0].id;
         putPoint(d, id, "level", -1, {24000, 0.0f});
         putPoint(d, id, "level", -1, {120000, -9.0f});
         return putPoint(d, id, "level", -1, {230000, 3.0f});
       });
       unfoldFirst(root);
       wait(300);
     }},
    {"track-room", "main-mono", R"({"hints": true})", [](PluginRoot& root, MockBackend& backend) { reampRoom(root, backend); }},
    {"track-room-small", "main-mono", R"({"hints": true, "width": 720, "height": 440})", [](PluginRoot& root, MockBackend& backend) { reampRoom(root, backend); }},
    {"track-export", "main-mono", R"({"hints": true})", [](PluginRoot& root, MockBackend& backend) { exportDeck(root, backend, ExportDeck::What::mix); }},
    {"track-export-session", "main-mono", R"({"hints": true, "width": 720, "height": 440})",
     [](PluginRoot& root, MockBackend& backend) { exportDeck(root, backend, ExportDeck::What::session); }},
    {"track-menu", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend& backend) {
       root.showView(StudioView::track);
       record(root, backend, 3.0);
       if (auto* key = find(root, [](juce::Component& c) { return dynamic_cast<SessionKey*>(&c) != nullptr; })) click(root, *key);
       wait(100);
     }},
    {"track-recording", "main-mono", R"({"hints": true})",
     [](PluginRoot& root, MockBackend& backend) {
       root.showView(StudioView::track);
       auto& studio = root.services().studio;
       studio.workstation().metronome.setCountInBars(0);
       studio.toggleRecord();
       for (int i = 0; i < 4; ++i) {
         backend.playAudio(1.7);
         wait(40);
       }
       wait(1000);
       backend.playAudio(0.3);
       wait(100);
     }},
}};

}  // namespace

}  // namespace t3k::ui::testbed
