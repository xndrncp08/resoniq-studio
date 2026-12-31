// The Track view: captures and tests, over the real workstation.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"
#include "views/AppMenu.h"
#include "studio/recording/RigTimeline.h"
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

// Press at `from` and let go at `to`, both in the window's points: what is
// dragged moves under the pointer.
void pull(PluginRoot& root, juce::Component& c, juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier, bool release = true) {
  const juce::Component::SafePointer<juce::Component> alive(&c);
  const auto now = juce::Time::getCurrentTime();
  const auto event = [&](juce::Point<float> at) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), c.getLocalPoint(&root, at), mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now,
                            c.getLocalPoint(&root, from), now, 1, at != from);
  };
  c.mouseDown(event(from));
  if (from != to)
    for (const float part : {0.3f, 0.7f, 1.0f})
      if (alive != nullptr) c.mouseDrag(event(from + (to - from) * part));
  if (release && alive != nullptr) c.mouseUp(event(to));
}

template <typename T>
std::vector<T*> all(juce::Component& root) {
  std::vector<T*> found;
  find(root, [&](juce::Component& c) {
    if (auto* t = dynamic_cast<T*>(&c)) found.push_back(t);
    return false;
  });
  return found;
}

juce::File soundFile(const juce::File& folder, const juce::String& name, double rate, double seconds) {
  const auto file = folder.getChildFile(name);
  juce::AudioBuffer<float> audio(1, static_cast<int>(rate * seconds));
  for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample(0, i, 0.5f * std::sin(static_cast<float>(i) * 0.05f));
  juce::WavAudioFormat format;
  std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
  const auto writer = format.createWriterFor(out, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(1).withBitsPerSample(24));
  if (writer != nullptr) writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
  return file;
}

std::int64_t length(const juce::File& file) {
  juce::AudioFormatManager formats;
  formats.registerBasicFormats();
  const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
  return reader != nullptr ? static_cast<std::int64_t>(reader->lengthInSamples) : -1;
}

struct TrackTests : juce::UnitTest {
  TrackTests() : juce::UnitTest("Track", "ui") {}

  static constexpr std::int64_t kBar = 96000;  // 120 BPM at 48 kHz

  struct Bench {
    PluginRoot& root;
    MockBackend& backend;
    ScaledHost& host;
    Studio& studio;
    TrackView& view;
    Desk& desk;

    const resoniq::SessionData& data() const { return *studio.data(); }
    const resoniq::Clip& clip(std::size_t i = 0) const { return data().tracks[0].clips[i]; }
    // Of a place on a track, in the window.
    juce::Point<float> at(std::int64_t position, juce::Component& on, float y) const {
      auto& deck = view.deck();
      const auto x = static_cast<float>(deck.lanesX() + desk.timeline.x(static_cast<double>(position)));
      return {root.getLocalPoint(&deck, juce::Point<float>(x, 0.0f)).x, root.getLocalPoint(&on, juce::Point<float>(0.0f, y)).y};
    }
  };

  void with(const std::function<void(Bench&)>& check, int width = 1280, int height = 800) {
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto* scenario = fixtures.find("track-empty");
    expect(scenario != nullptr);
    if (scenario == nullptr) return;
    MockBackend backend(scenario->data);
    ScaledHost host(backend, *scenario, fixtures.root);
    host.setSize(width, height);
    auto& root = host.pluginRoot();
    root.showView(StudioView::track);
    wait(80);
    auto* view = trackOf(root);
    expect(view != nullptr);
    if (view == nullptr) return;
    Bench b{root, backend, host, root.services().studio, *view, view->desk()};
    check(b);
  }

  // From the menu bar.
  void menu(Bench& b, juce::CommandID command) {
    AppMenu bar(b.root);
    expect(bar.perform({command}));
  }

  void runTest() override {
    timeline();
    edits();
    licences();
    clips();
    takes();
    lanes();
    room();
    exports();
    outside();
    sessions();
    sizes();
  }

  void timeline() {
    beginTest("the timeline zooms round the pointer, snaps to what is drawn, and turns its page");
    Timeline t;
    t.setWidth(1000);
    t.setTempo({}, 48000.0);
    t.setEnd(40 * kBar);
    expectEquals(t.bar(), static_cast<double>(kBar));
    t.show(4 * kBar, 12 * kBar);
    const auto held = t.at(300.0);
    t.zoomBy(3.0, 300.0);
    expect(std::abs(t.at(300.0) - held) <= 1);
    for (int i = 0; i < 60; ++i) t.zoomBy(2.0, 300.0);
    expect(t.samplesPerPoint() >= Timeline::kClosest);
    for (int i = 0; i < 60; ++i) t.zoomBy(0.5, 300.0);
    expect(t.left() <= 0 && std::isfinite(t.samplesPerPoint()));
    t.showAll();
    expect(t.x(0.0) >= 0.0 && t.x(40.0 * kBar) <= 1000.0);
    expectEquals(t.snapped(kBar + 11) % static_cast<std::int64_t>(t.snapStep()), std::int64_t{0});
    expectEquals(t.snapped(-500), std::int64_t{0});
    expectEquals(t.label(2.0 * kBar), juce::String("3"));
    expectEquals(t.label(2.25 * kBar), juce::String("3.2"));
    t.show(0, 4 * kBar);
    expect(!t.follow(kBar));
    expect(t.follow(20 * kBar));
    expect(t.x(20.0 * kBar) >= 0.0 && t.x(20.0 * kBar) < 1000.0);
  }

  void edits() {
    beginTest("clips move together no further than the start, and takes heal where the cuts go");
    resoniq::SessionData d;
    const auto track = resoniq::addTrack(d, resoniq::TrackKind::guitar, "Guitar");
    const auto take = [](const char* name) {
      resoniq::Take t;
      t.id = resoniq::newId();
      t.name = name;
      t.di = t.wet = {juce::String(name) + ".wav", 0};
      t.length = 4 * kBar;
      return t;
    };
    const auto one = take("One"), two = take("Two");
    const auto id = resoniq::placeTakes(d, track, kBar, 5 * kBar, {one, two}, 0);
    const auto other = resoniq::duplicateClip(d, id, 6 * kBar);
    expect(moveClips(d, {id, other}, -3 * kBar));
    expectEquals(resoniq::findClip(d, id).second->position, std::int64_t{0});
    expectEquals(resoniq::findClip(d, other).second->position, 5 * kBar);

    const auto heard = resoniq::findClip(d, id).second->takeId;
    const auto silent = heard == one.id ? two.id : one.id;
    expect(compPieces(d, id, silent, kBar, 2 * kBar));
    expectEquals(static_cast<int>(piecesOf(d, id).size()), 3);
    expect(compPieces(d, id, heard, kBar, 2 * kBar));
    expectEquals(static_cast<int>(piecesOf(d, id).size()), 1);
    expectEquals(resoniq::findClip(d, id).second->length, 4 * kBar);
    expect(choosePieces(d, id, silent));
    expectEquals(resoniq::findClip(d, id).second->takeId, silent);
    expect(removeTakeOfPieces(d, id, silent));
    expect(!removeTakeOfPieces(d, id, heard), "the last take stays");

    auto cut = d;
    expect(!crossfadeWithNext(cut, id), "there is a gap after it");
    const auto right = resoniq::splitClip(cut, id, kBar);
    expect(crossfadeWithNext(cut, id));
    const auto *a = resoniq::findClip(cut, id).second, *b = resoniq::findClip(cut, right).second;
    expect(a->end() > b->position && a->fadeOut.length == a->end() - b->position && b->fadeIn.length == a->fadeOut.length);

    juce::StringArray made;
    expect(duplicateClips(d, {id, other}, made));
    expectEquals(made.size(), 2);
    expectEquals(static_cast<int>(resoniq::findTrack(d, track)->clips.size()), 4);
    expect(!duplicateClips(d, {"gone"}, made));

    expect(putPoint(d, track, "level", -1, {kBar, -6.0f}));
    expect(putPoint(d, track, "level", -1, {kBar, -3.0f}));
    expectEquals(static_cast<int>(resoniq::findTrack(d, track)->lane("level")->points.size()), 1);
    expect(!removePoint(d, track, "level", 4));
    expect(removePoint(d, track, "level", 0));
    expect(resoniq::findTrack(d, track)->lane("level") == nullptr);
  }

  void licences() {
    beginTest("only a licence that allows it lets a tone file travel, and no path of this computer does");
    for (const auto* yes : {"cc0", "cco", "CC BY 4.0", "cc-by-sa", "Public Domain"}) expect(mayBeShared(yes), yes);
    for (const auto* no : {"", "cc-by-nc", "cc-by-nd", "cc-by-nc-sa", "all rights reserved", "t3k", "unknown"}) expect(!mayBeShared(no), no);

    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("resoniq-ui-parcel", {});
    folder.createDirectory();
    for (const auto* name : {"free", "closed", "mine"}) folder.getChildFile(name).replaceWithText(name);
    const auto block = [](const juce::String& tone, const juce::String& file) {
      auto* o = new juce::DynamicObject();
      o->setProperty("toneJson", tone);
      auto* f = new juce::DynamicObject();
      f->setProperty("file", file);
      o->setProperty("model", juce::var(f));
      o->setProperty("source", "/Users/someone/Tones/a.nam");
      return juce::var(o);
    };
    resoniq::SessionData d;
    const auto track = resoniq::addTrack(d, resoniq::TrackKind::guitar, "Guitar");
    resoniq::Take t;
    t.id = resoniq::newId();
    t.wet = {"a.wav", 0};
    t.length = kBar;
    t.rig = juce::var(juce::Array<juce::var>{block(R"({"title": "Free amp", "id": 5, "license": "cc0"})", "free"),
                                             block(R"({"title": "Closed amp", "id": 6, "license": "cc-by-nc"})", "closed"),
                                             block(R"({"title": "My own", "id": 0, "local": true, "license": "cc0", "url": "/Users/someone/Tones/b.nam"})", "mine")});
    resoniq::placeTakes(d, track, 0, kBar, {t}, 0);
    auto* rig = new juce::DynamicObject();
    rig->setProperty("parts", t.rig);
    d.tracks[0].clips[0].takes[0].rig = juce::var(rig);
    const auto parcel = parcelOf(d, folder);
    expectEquals(static_cast<int>(parcel.assets.size()), 3);
    for (const auto& a : parcel.assets) expect(a.redistributable == (a.name == "Free amp"), a.name);
    expect(!juce::JSON::toString(resoniq::toVar(parcel.data)).contains("/Users/"));
    expect(juce::JSON::toString(resoniq::toVar(d)).contains("/Users/"), "the session itself keeps what it has");
    expectEquals(listOf(parcel.assets), juce::String("Closed amp, Free amp and My own"));
    folder.deleteRecursively();
  }

  void clips() {
    beginTest("a take is recorded dry and through the rig, and lies where it was played");
    with([&](Bench& b) {
      expect(b.studio.data() == nullptr);
      expect(!b.view.exports());
      record(b.root, b.backend, 8.0);
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 1);
      const auto& take = *b.clip().take();
      expect(take.di.file.isNotEmpty() && take.wet.file.isNotEmpty() && take.di.file != take.wet.file);
      expect(waitFor([&] { return b.desk.shape(take.di) != nullptr && b.desk.shape(take.wet) != nullptr; }), "the waveforms are read");

      beginTest("one drag of a clip is one step to undo, and Escape gives it up");
      const auto id = b.clip().id;
      const auto length = b.clip().length;
      auto* v = clipView(b.root, id);
      expect(v != nullptr);
      if (v == nullptr) return;
      const auto middle = b.clip().position + length / 2;
      const auto from = b.at(middle, *v, 60.0f);
      pull(b.root, *v, from, b.at(middle + kBar, *v, 60.0f));
      expectEquals(b.clip().position, kBar);
      expect(b.studio.undo());
      expectEquals(b.clip().position, std::int64_t{0});
      expect(b.studio.redo());
      expectEquals(b.clip().position, kBar);
      expect(b.studio.undo());

      pull(b.root, *v, from, b.at(middle + kBar, *v, 60.0f), juce::ModifierKeys::leftButtonModifier, false);
      expect(b.desk.isDragging());
      expectEquals(resoniq::findClip(*b.desk.data(), id).second->position, kBar);
      expect(b.view.pageKey(juce::KeyPress(juce::KeyPress::escapeKey)));
      expect(!b.desk.isDragging());
      expectEquals(b.clip().position, std::int64_t{0});

      beginTest("ends trim, corners fade, the figure turns, and undo takes each back");
      const auto end = b.clip().end();
      pull(b.root, *v, b.at(end, *v, 80.0f) - juce::Point<float>(2.0f, 0.0f), b.at(2 * kBar, *v, 80.0f) - juce::Point<float>(2.0f, 0.0f));
      expect(std::abs(b.clip().length - 2 * kBar) <= kBar / 16, "trimmed to " + juce::String(b.clip().length));
      expect(b.studio.undo());
      expectEquals(b.clip().length, length);
      pull(b.root, *v, b.at(0, *v, 80.0f) + juce::Point<float>(2.0f, 0.0f), b.at(kBar, *v, 80.0f) + juce::Point<float>(2.0f, 0.0f));
      expect(std::abs(b.clip().position - kBar) <= kBar / 16);
      expectEquals(b.clip().end(), end);
      expect(b.studio.undo());
      const auto cut = b.clip().fadeIn.length;
      const auto corner = b.at(0, *v, 4.0f) + juce::Point<float>(7.0f, 0.0f);
      pull(b.root, *v, corner, b.at(kBar / 2, *v, 4.0f) + juce::Point<float>(7.0f, 0.0f));
      expect(std::abs(b.clip().fadeIn.length - cut - kBar / 2) < kBar / 32, "fades in over " + juce::String(b.clip().fadeIn.length));
      expectEquals(b.clip().position, std::int64_t{0});
      expect(b.studio.undo());
      expectEquals(b.clip().fadeIn.length, cut);

      beginTest("the keys split, duplicate, turn, nudge and delete what is selected");
      b.desk.select({id});
      b.studio.workstation().seek(kBar);
      wait(40);
      expect(b.view.deck().split());
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 2);
      expect(!b.view.deck().split(), "there is nothing left to cut there");
      expect(b.studio.undo());
      b.desk.select({id});
      expect(b.view.pageKey(juce::KeyPress('d', juce::ModifierKeys::commandModifier, 0)));
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 2);
      const auto copy = b.desk.current();
      expect(copy != id, "the copy is in hand");
      expect(b.view.deck().turn(1.0) && b.view.deck().turn(1.0));
      expectEquals(resoniq::findClip(b.data(), copy).second->gainDb, 2.0);
      expect(b.studio.undo());
      expectEquals(resoniq::findClip(b.data(), copy).second->gainDb, 0.0);
      expect(b.view.deck().nudge(1));
      expect(b.view.pageKey(juce::KeyPress(juce::KeyPress::deleteKey)));
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 1);
      expect(!b.view.pageKey(juce::KeyPress(juce::KeyPress::deleteKey)), "nothing is in hand");
      b.desk.select({id});
      b.studio.workstation().seek(kBar);
      expect(b.view.deck().trimToHead(true));
      expectEquals(b.clip().position, kBar);
      expect(b.studio.undo());
      expect(b.view.deck().fadeToHead(true));
      expectEquals(b.clip().fadeIn.length, kBar);
      expect(b.studio.undo());

      beginTest("a clip goes to another track by its menu's keys and by a drag");
      const auto lead = b.view.deck().addTrack(resoniq::TrackKind::guitar);
      wait(60);
      auto* here = clipView(b.root, id);
      const auto down = b.at(middle, *here, 60.0f);
      TrackHead* second = nullptr;
      for (auto* h : all<TrackHead>(b.root)) second = h;
      pull(b.root, *here, down, {down.x, b.root.getLocalPoint(second, juce::Point<float>(0.0f, 30.0f)).y});
      expect(resoniq::findClip(b.data(), id).first->id == lead);
      expect(b.studio.undo());
      expect(resoniq::findClip(b.data(), id).first->id != lead);

      beginTest("a clip's context menu does the same");
      if (auto* c = clipView(b.root, id)) pick(b.root, *c, "Duplicate");
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 2);
      if (auto* c = clipView(b.root, id)) pick(b.root, *c, "Delete");
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 1);
      expect(unnamedFocusables(b.root).isEmpty(), unnamedFocusables(b.root).joinIntoString(", "));
    });
  }

  void takes() {
    beginTest("a loop makes takes; they unfold, are chosen with a click and comped with a drag");
    with([&](Bench& b) {
      loopTakes(b.root, b.backend);
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 1);
      expectEquals(static_cast<int>(b.clip().takes.size()), 3);
      if (auto* v = clipView(b.root)) pick(b.root, *v, "Takes");
      auto lanes = all<TakeLane>(b.root);
      expectEquals(static_cast<int>(lanes.size()), 3);
      if (lanes.size() != 3) return;
      const auto first = lanes[0]->takeId(), heard = b.clip().takeId;
      expect(first != heard);
      click(b.root, *lanes[0]);
      expectEquals(b.clip().takeId, first);
      expect(b.studio.undo());
      expectEquals(b.clip().takeId, heard);

      pull(b.root, *lanes[0], b.at(kBar / 2, *lanes[0], 20.0f), b.at(kBar, *lanes[0], 20.0f));
      wait(60);
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 3);
      const auto pieces = piecesOf(b.data(), b.clip().id);
      expect(pieces.size() == 3 && pieces[0]->takeId == heard && pieces[1]->takeId == first && pieces[2]->takeId == heard);
      expectEquals(static_cast<int>(all<TakeLane>(b.root).size()), 3, "one lane for each take, however it is cut");
      expect(b.studio.undo());
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 1, "one step");
      wait(60);

      lanes = all<TakeLane>(b.root);
      pull(b.root, *lanes[0], b.at(0, *lanes[0], 20.0f), b.at(kBar, *lanes[0], 20.0f), juce::ModifierKeys::leftButtonModifier, false);
      expect(b.view.pageKey(juce::KeyPress(juce::KeyPress::escapeKey)));
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 1);
      lanes = all<TakeLane>(b.root);
      expect(lanes[2]->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
      expectEquals(b.clip().takeId, lanes[2]->takeId());
      pick(b.root, *lanes[0], "Delete take");
      expectEquals(static_cast<int>(b.clip().takes.size()), 2);
      expect(b.studio.undo());
      wait(60);
      const auto applied = b.backend.appliedRigs().size();
      pick(b.root, *all<TakeLane>(b.root)[0], "Use this rig");
      expectEquals(static_cast<int>(b.backend.appliedRigs().size()), static_cast<int>(applied) + 1);
      expect(unnamedFocusables(b.root).isEmpty(), unnamedFocusables(b.root).joinIntoString(", "));
      expect(b.view.pageKey(juce::KeyPress(juce::KeyPress::escapeKey)));
      expect(b.desk.unfolded().isEmpty());
    });
  }

  void lanes() {
    beginTest("a lane takes over the fader: a click adds a point, a drag moves it, a double-click takes it away");
    with([&](Bench& b) {
      record(b.root, b.backend, 6.0);
      if (auto* head = find(b.root, [](juce::Component& c) { return dynamic_cast<TrackHead*>(&c) != nullptr; })) pick(b.root, *head, "Automate");
      auto found = all<AutomationView>(b.root);
      expectEquals(static_cast<int>(found.size()), 1);
      if (found.empty()) return;
      auto& lane = *found[0];
      const auto points = [&] {
        const auto* l = b.data().tracks[0].lane("level");
        return l != nullptr ? l->points : std::vector<resoniq::AutomationPoint>();
      };
      const auto spot = b.at(kBar, lane, 40.0f);
      pull(b.root, lane, spot, spot);
      expectEquals(static_cast<int>(points().size()), 1);
      if (points().empty()) return;
      expectEquals(points()[0].position, kBar);
      const float before = points()[0].value;
      pull(b.root, lane, spot, b.at(2 * kBar, lane, 60.0f));
      expectEquals(static_cast<int>(points().size()), 1);
      expectEquals(points()[0].position, 2 * kBar);
      expect(points()[0].value < before);
      expect(b.studio.undo());
      expectEquals(points()[0].position, kBar);
      const auto now = juce::Time::getCurrentTime();
      const auto local = lane.getLocalPoint(&b.root, spot);
      lane.mouseDoubleClick({juce::Desktop::getInstance().getMainMouseSource(), local, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &lane, &lane, now, local, now, 2, false});
      expect(points().empty());

      b.studio.workstation().seek(kBar);
      wait(40);
      expect(lane.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
      expect(lane.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
      expectEquals(static_cast<int>(points().size()), 1);
      expect(std::abs(points()[0].value - 1.0f) < 0.01f);
      expect(lane.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
      expect(points().empty());
    });
  }

  void room() {
    const auto audio = [](Bench& b) { return b.studio.workstation().session()->audioFolder().getNumberOfChildFiles(juce::File::findFiles); };
    beginTest("the reamp room plays a take through other rigs, and nothing is in the session until it is kept");
    with([&](Bench& b) {
      record(b.root, b.backend, 4.0);
      const auto version = b.studio.data();
      const int files = audio(b);
      if (auto* v = clipView(b.root)) pick(b.root, *v, "Reamp");
      auto* room = roomOf(b.root);
      expect(room != nullptr);
      if (room == nullptr) return;
      room->addLive();
      room->addSnapshot(2);
      room->addPreset(b.root.services().presets.presets()[1].id, b.root.services().presets.presets()[1].name);
      const auto& runs = room->reamps().runs();
      expectEquals(static_cast<int>(runs.size()), 3);
      expect(waitFor([&] { return std::all_of(runs.begin(), runs.end(), [](const auto& r) { return r->isGood(); }); }));
      expectEquals(audio(b), files + 3);
      const int one = runs[0]->id, two = runs[1]->id;
      room->hear(two);
      expect(waitFor([&] {
        b.studio.workstation().update();  // the app's own clock does this
        return b.studio.isPlaying();
      }));
      expectEquals(room->heard(), two);
      expect(b.studio.data() == version, "hearing it is not an edit");
      expect(unnamedFocusables(b.root).isEmpty(), unnamedFocusables(b.root).joinIntoString(", "));
      room->hear(two);
      expect(!b.studio.isPlaying(), "again stops it");
      expect(room->keep(two));
      expect(!room->keep(two), "once");
      expectEquals(static_cast<int>(b.clip().takes.size()), 2);
      expect(b.clip().take()->id == room->reamps().run(two)->result.take.id);
      expect(b.clip().takes[0].di.file == b.clip().take()->di.file, "the same dry take");
      room->drop(one);
      expectEquals(audio(b), files + 2);
      const auto kept = b.clip().take()->wet.file;
      expect(b.view.pageKey(juce::KeyPress(juce::KeyPress::escapeKey)));
      wait(60);
      expect(b.view.room() == nullptr);
      expectEquals(audio(b), files + 1, "only the kept one stays");
      expect(b.studio.workstation().session()->audioFolder().getChildFile(kept).existsAsFile());
      expect(b.studio.undo());
      expectEquals(static_cast<int>(b.clip().takes.size()), 1);
    });

    beginTest("the rig changes along the song: a clip is cut and its second half played through another");
    with([&](Bench& b) {
      record(b.root, b.backend, 4.0);
      b.studio.workstation().seek(kBar);
      wait(40);
      b.desk.select({b.clip().id});
      expect(b.view.deck().split());
      const auto pieces = piecesOf(b.data(), b.clip().id);
      expectEquals(static_cast<int>(pieces.size()), 2);
      if (pieces.size() != 2) return;
      const auto left = pieces[0]->id, right = pieces[1]->id;
      b.view.openRoom(right);
      auto* room = b.view.room();
      expect(room != nullptr);
      if (room == nullptr) return;
      room->addPreset(b.root.services().presets.presets()[1].id, "Other");
      const auto& runs = room->reamps().runs();
      expect(waitFor([&] { return !runs.empty() && runs[0]->isDone(); }));
      expect(room->keep(runs[0]->id));
      const auto rigOf = [&](const juce::String& id) { return resoniq::findClip(b.data(), id).second->take()->rig["activePresetName"].toString(); };
      expect(rigOf(left) != rigOf(right), rigOf(left) + " then " + rigOf(right));
      expect(resoniq::findClip(b.data(), left).second->end() >= resoniq::findClip(b.data(), right).second->position, "with no gap between them");
    });

    beginTest("the room, the session and the window can be closed while a rig is still loading");
    for (const int way : {0, 1, 2}) {
      const auto started = juce::Time::getMillisecondCounter();
      with([&](Bench& b) {
        record(b.root, b.backend, 2.0);
        const int files = audio(b);
        const auto folder = b.studio.workstation().session()->audioFolder();
        b.backend.slowRigs(4000);
        b.view.openRoom(b.clip().id);
        auto* room = b.view.room();
        expect(room != nullptr);
        if (room == nullptr) return;
        for (int i = 0; i < 3; ++i) room->addSnapshot(i);
        wait(60);
        if (way == 0) b.view.closeLower();
        if (way == 1) b.studio.close();
        if (way < 2) {
          expect(b.view.room() == nullptr);
          expectEquals(folder.getNumberOfChildFiles(juce::File::findFiles), files);
        }
      });
      expect(juce::Time::getMillisecondCounter() - started < 3500, "it was given up, not waited for");
    }

    beginTest("nothing renders while something is being recorded");
    with([&](Bench& b) {
      record(b.root, b.backend, 2.0);
      b.view.openRoom(b.clip().id);
      if (b.view.room() == nullptr) return expect(false, "no room");
      b.studio.toggleRecord();
      b.backend.playAudio(0.5);
      wait(60);
      b.view.room()->addLive();
      wait(400);
      expect(!b.view.room()->reamps().runs()[0]->isDone());
      b.studio.toggleRecord();
      expect(waitFor([&] { return b.view.room() != nullptr && !b.view.room()->reamps().runs().empty() && b.view.room()->reamps().runs()[0]->isDone(); }), "it goes on afterwards");
    });
  }

  void exports() {
    beginTest("the mix, the loop, the tracks and the whole session leave as files");
    with([&](Bench& b) {
      record(b.root, b.backend, 8.0);
      menu(b, AppMenu::exportSession);
      wait(260);
      auto* deck = b.view.exports();
      expect(deck != nullptr);
      if (deck == nullptr) return;
      expect(unnamedFocusables(b.root).isEmpty(), unnamedFocusables(b.root).joinIntoString(", "));
      const auto out = b.backend.sessionsFolder().getChildFile("Out");
      out.createDirectory();
      const auto go = [&](const juce::File& to) {
        deck->exportTo(to);
        expect(waitFor([&] { return !deck->isRunning(); }, 15000));
      };
      deck->choose(ExportDeck::What::mix);
      go(out.getChildFile("Mix.wav"));
      expect(length(out.getChildFile("Mix.wav")) >= b.data().end(), deck->message());

      b.studio.workstation().setLoop({true, 0, kBar});
      wait(40);
      const auto key = [&](const char* title) { return dynamic_cast<TinyKey*>(find(*deck, [&](juce::Component& c) { return c.getTitle() == title; })); };
      auto *loop = key("Loop range"), *flac = key("FLAC");
      expect(loop != nullptr && loop->isEnabled() && flac != nullptr);
      if (loop != nullptr && flac != nullptr) {
        click(b.root, *loop);
        click(b.root, *flac);
        go(out.getChildFile("Loop.flac"));
        expectEquals(length(out.getChildFile("Loop.flac")), kBar, deck->message());
      }
      deck->choose(ExportDeck::What::stems);
      go(out.getChildFile("Tracks"));
      expect(out.getChildFile("Tracks").getNumberOfChildFiles(juce::File::findFiles) >= 1, deck->message());

      deck->choose(ExportDeck::What::session);
      const auto parcel = out.getChildFile(juce::String("Sent") + kCapsuleExtension);
      go(parcel);
      expect(parcel.existsAsFile(), deck->message());

      beginTest("a session someone sent opens beside the others, and a damaged one leaves nothing behind");
      const auto name = b.studio.sessionName();
      const auto end = b.data().end();
      b.view.openPath(parcel);
      expect(waitFor([&] { return b.studio.sessionName() == "Sent"; }, 15000));
      expectEquals(b.data().end(), end);
      expect(b.backend.sessionsFolder().getChildFile(name).isDirectory());
      expect(b.view.exports() == nullptr || b.view.exports()->message().isEmpty() || b.studio.sessionName() == "Sent");
      const auto broken = out.getChildFile(juce::String("Broken") + kCapsuleExtension);
      broken.replaceWithText("not a session");
      b.view.openPath(broken);
      expect(waitFor([&] { return !b.view.isReadingFiles(); }));
      expect(!b.backend.sessionsFolder().getChildFile("Broken").exists());
      expectEquals(b.studio.sessionName(), juce::String("Sent"));
    });

    beginTest("the view can go while an export runs, and half a file does not stay");
    juce::File half;
    std::int64_t whole = 0;
    with([&](Bench& b) {
      record(b.root, b.backend, 20.0);
      whole = b.data().end();
      b.view.openExports();
      half = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("resoniq-ui-export", ".wav");
      b.view.exports()->exportTo(half);
      b.view.closeLower();
      expect(b.view.exports() == nullptr);
    });
    expect(!half.exists() || length(half) >= whole, "either all of it or nothing");
    half.deleteFile();
  }

  void outside() {
    beginTest("audio comes in at the session's rate, on the track it was dropped on or one of its own");
    with([&](Bench& b) {
      const auto file = soundFile(b.backend.sessionsFolder(), "Drums.wav", 44100.0, 2.0);
      expect(b.view.isInterestedInFileDrag({file.getFullPathName()}));
      expect(!b.view.isInterestedInFileDrag({b.backend.sessionsFolder().getChildFile("notes.txt").getFullPathName()}));
      b.view.filesDropped({file.getFullPathName()}, 700, 300);
      expect(waitFor([&] { return b.studio.data() != nullptr && !b.view.isReadingFiles() && !b.data().tracks.empty() && !b.data().tracks.back().clips.empty(); }));
      if (b.studio.data() == nullptr || b.data().tracks.empty() || b.data().tracks.back().clips.empty()) return;
      const auto& clip = b.data().tracks.back().clips[0];
      expectEquals(b.data().tracks.back().name, juce::String("Drums"));
      expect(std::abs(clip.length - kBar) <= 64, "two seconds, whatever its rate");
      expect(clip.take()->di.file.isEmpty());
      expect(file.existsAsFile());
      b.view.openRoom(clip.id);
      expect(b.view.room() == nullptr, "there is no dry take to reamp");
      const auto count = [&] {
        std::size_t n = 0;
        for (const auto& t : b.data().tracks) n += t.clips.size();
        return n;
      };
      const auto before = count();
      expect(b.studio.undo());
      expectEquals(static_cast<int>(count()), static_cast<int>(before) - 1);
      const auto bad = b.backend.sessionsFolder().getChildFile("Bad.wav");
      bad.replaceWithText("not audio");
      b.view.importFiles({bad}, {}, 0);
      expect(waitFor([&] { return !b.view.isReadingFiles(); }));
      wait(40);
      expectEquals(static_cast<int>(count()), static_cast<int>(before) - 1);
    });
  }

  void sessions() {
    beginTest("Rig Timeline saves the outgoing rig before restoring an earlier version");
    with([&](Bench& b) {
      expect(b.studio.create("History"));
      wait(60);
      if (!b.studio.data()) return;
      const auto file = b.studio.workstation().session()->folder().getChildFile("rig-history.json");
      const auto choose = [&](const juce::String& action) {
        for (const auto& label : {juce::String("Session"), juce::String("Rig Timeline"), action}) {
          auto* control = find(b.root, [&](juce::Component& c) {
            return label == "Session" ? dynamic_cast<SessionKey*>(&c) != nullptr
                                      : dynamic_cast<MenuRow*>(&c) != nullptr && c.getName().startsWith(label);
          });
          expect(control != nullptr, label);
          if (control == nullptr) return;
          click(b.root, *control);
          wait(60);
        }
      };
      b.backend.selectSnapshot(0);
      choose("Save current rig");
      expect(file.existsAsFile());
      b.backend.selectSnapshot(1);
      choose("Restore 1");
      expectEquals(static_cast<int>(b.backend.appliedRigs().size()), 1);
      if (!b.backend.appliedRigs().empty()) expectEquals(static_cast<int>(b.backend.appliedRigs().back()["scene"]), 0);
      std::unique_ptr<resoniq::RigTimeline> history;
      expect(resoniq::RigTimeline::open(file, history).wasOk());
      if (!history) return;
      expectEquals(static_cast<int>(history->versions().size()), 2);
      if (!history->versions().empty()) expectEquals(static_cast<int>(history->versions().back().rig["scene"]), 1);
    });
    beginTest("with no session there is one thing to press; sessions are made, named, closed and gone back to");
    with([&](Bench& b) {
      expect(find(b.root, [](juce::Component& c) { return dynamic_cast<Welcome*>(&c) != nullptr && c.isVisible(); }) != nullptr);
      expect(unnamedFocusables(b.root).isEmpty(), unnamedFocusables(b.root).joinIntoString(", "));
      expect(!b.view.pageKey(juce::KeyPress(juce::KeyPress::deleteKey)));
      menu(b, AppMenu::newSession);
      wait(60);
      expect(b.studio.data() != nullptr);
      if (b.studio.data() == nullptr) return;
      expect(renameSession(b.studio, "Verse idea"));
      expectEquals(b.studio.sessionName(), juce::String("Verse idea"));
      expect(!renameSession(b.studio, "   "));
      record(b.root, b.backend, 2.0);
      const auto folder = b.studio.workstation().session()->folder();
      expect(b.studio.close());
      wait(60);
      expect(b.studio.data() == nullptr);
      expect(folder.isDirectory(), "closing keeps it");
      b.view.openPath(folder);
      expectEquals(static_cast<int>(b.data().tracks[0].clips.size()), 1);
      expect(b.studio.create("Second"));
      expect(!renameSession(b.studio, "Verse idea"), "another one has that name");
      expectEquals(b.studio.sessionName(), juce::String("Second"));

      beginTest("a backup brings back what was there, and can itself be left again");
      b.view.openPath(folder);
      const auto backups = resoniq::Session::backups(folder);
      expect(!backups.isEmpty(), "saving left one");
      if (backups.isEmpty()) return;
      expect(b.studio.restore(backups[0]));
      expect(b.studio.data() != nullptr);
      expect(resoniq::Session::backups(folder).size() >= backups.size(), "what was replaced is kept too");
    });
  }

  void sizes() {
    beginTest("nothing is cut off or unnamed at any size, with a song, takes, a lane, the room and the export open");
    with([&](Bench& b) {
      loopTakes(b.root, b.backend);
      unfoldFirst(b.root);
      for (const int lower : {0, 1, 2}) {
        if (lower == 1) b.view.openRoom(b.clip().id);
        if (lower == 2) b.view.openExports();
        for (const auto size : {juce::Point<int>(720, 440), juce::Point<int>(960, 600), juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080), juce::Point<int>(3840, 2100)}) {
          b.host.setSize(size.x, size.y);
          wait(260);
          const auto where = " at " + juce::String(size.x) + " with " + juce::String(lower);
          for (auto* child : b.view.getChildren())
            if (child->isVisible() && dynamic_cast<PlayHead*>(child) == nullptr) expect(b.view.getLocalBounds().contains(child->getBounds()), child->getTitle() + where);
          for (auto* key : all<TinyKey>(b.view)) {
            if (!key->isVisible() || !key->getParentComponent()->isVisible()) continue;
            expect(key->getParentComponent()->getLocalBounds().contains(key->getBounds()), key->getTitle() + where);
            for (auto* other : key->getParentComponent()->getChildren())
              if (auto* k = dynamic_cast<TinyKey*>(other); k != nullptr && k != key && k->isVisible())
                expect(!k->getBounds().intersects(key->getBounds()), k->getTitle() + " on " + key->getTitle() + where);
          }
          expect(unnamedFocusables(b.root).isEmpty(), unnamedFocusables(b.root).joinIntoString(", ") + where);
        }
      }
    });
  }
};

TrackTests trackTests;

}  // namespace

}  // namespace t3k::ui::testbed
