// The Track view: where an idea is recorded dry and through the rig at once,
// arranged, and played again through other rigs.
#include "Bridge.h"
#include "Deck.h"
#include "Exchange.h"
#include "ExportDeck.h"
#include "Room.h"
#include "studio/recording/RigTimeline.h"
#include "Ruler.h"
#include "Sessions.h"
#include "Task.h"
#include "TrackView.h"
#include "core/Paint.h"
#include "core/Tween.h"

namespace t3k::ui {

namespace track {

namespace {
constexpr int kNarrowPage = 860;   // the track modules give up width
constexpr int kLeastForBridge = 400;
constexpr int kLeastAbove = 180;   // of the tracks, over what slides up
constexpr int kRiseMs = 200;
constexpr int kBackupsShown = 10;
}  // namespace

struct TrackView::Parts {
  explicit Parts(TrackView& view, Services& services)
      : desk(services), bridge(desk), session(services.studio), ruler(desk), deck(desk), head(desk), welcome(services.studio), rise(view, [&view](float) { view.resized(); }) {}

  Desk desk;
  Bridge bridge;
  SessionKey session;
  Ruler ruler;
  Deck deck;
  PlayHead head;
  Welcome welcome;
  // One of them at most slides up from below.
  std::unique_ptr<Room> room;
  std::unique_ptr<ExportDeck> exports;
  Tween rise;
  std::unique_ptr<ContextMenu> menu;
  std::unique_ptr<juce::FileChooser> chooser;
  Task task;  // reads files in
};

TrackView::TrackView(Services& services) : services_(services), parts_(std::make_unique<Parts>(*this, services)) {
  auto& p = *parts_;
  setTitle("Track");
  setOpaque(true);
  for (auto* c : std::initializer_list<juce::Component*>{&p.bridge, &p.deck, &p.ruler, &p.session, &p.head, &p.welcome}) addChildComponent(c);
  p.session.onClick = [this] { openSessionMenu(); };
  p.welcome.onOpen = [this] { sessionCommand(Session::open); };
  p.deck.onRoom = [this](const juce::String& clipId) { openRoom(clipId); };
  p.deck.onImport = [this](const juce::String& trackId) { chooseAudio(trackId); };
  p.desk.addListener(this);
  sessionShown();
}

TrackView::~TrackView() { parts_->desk.removeListener(this); }

Desk& TrackView::desk() { return parts_->desk; }
Deck& TrackView::deck() { return parts_->deck; }
Room* TrackView::room() const { return parts_->room.get(); }
ExportDeck* TrackView::exports() const { return parts_->exports.get(); }
bool TrackView::isReadingFiles() const { return parts_->task.isRunning(); }
bool TrackView::isOpen() const { return parts_->desk.data() != nullptr; }

DragScroller* TrackView::scroller() { return isOpen() ? &parts_->deck.scroller() : nullptr; }

bool TrackView::pageKey(const juce::KeyPress& key) {
  if (lower() != nullptr && key.isKeyCode(juce::KeyPress::escapeKey)) return closeLower(), true;
  return isOpen() && parts_->deck.clipKey(key);
}

void TrackView::paint(juce::Graphics& g) { g.fillAll(theme::kPanelBg); }

juce::Component* TrackView::lower() const {
  if (parts_->room != nullptr) return parts_->room.get();
  return parts_->exports.get();
}

void TrackView::resized() {
  if (getWidth() <= 0) return;
  auto& p = *parts_;
  auto area = getLocalBounds();
  p.welcome.setBounds(area);
  p.deck.setHeadWidth(getWidth() < kNarrowPage ? TrackHead::kNarrow : TrackHead::kWide);
  const int lanes = p.deck.lanesX();
  p.desk.timeline.setWidth(getWidth() - lanes);
  p.bridge.setVisible(isOpen() && getHeight() >= kLeastForBridge);
  if (p.bridge.isVisible()) p.bridge.setBounds(area.removeFromTop(Bridge::kHeight));
  const auto top = area.removeFromTop(Ruler::kHeight);
  p.session.setBounds(top.withWidth(lanes));
  p.ruler.setBounds(top.withTrimmedLeft(lanes));
  if (auto* below = lower()) {
    // On a low page it has all of it, rather than leave a sliver of a track.
    int height = p.exports != nullptr ? p.exports->heightFor(getWidth()) : Room::kBest;
    if (getHeight() < height + (p.exports != nullptr ? Ruler::kHeight + 50 : kLeastAbove)) height = getHeight();
    if (height < getHeight()) area.removeFromBottom(std::min(area.getHeight(), height));
    below->setBounds(0, getHeight() - juce::roundToInt(p.rise.value() * static_cast<float>(height)), getWidth(), height);
  }
  p.deck.setBounds(area);
  p.head.setBounds(0, top.getY(), PlayHead::kGlow + PlayHead::kRight, top.getHeight() + area.getHeight());
  p.head.place(lanes);
}

void TrackView::sessionShown() {
  auto& p = *parts_;
  const bool open = isOpen();
  if ((p.room != nullptr && !p.room->isStanding()) || (p.exports != nullptr && !open)) closeLower();
  if (open != p.session.isVisible() || open == p.welcome.isVisible()) {
    p.welcome.setVisible(!open);
    if (!open) p.welcome.sync();
    for (auto* c : std::initializer_list<juce::Component*>{&p.deck, &p.ruler, &p.session}) c->setVisible(open);
    resized();
  }
  p.session.sync();
  if (p.exports != nullptr) p.exports->sync();
  p.head.place(p.deck.lanesX());
  p.head.repaint();
}

void TrackView::timelineMoved() { parts_->head.place(parts_->deck.lanesX()); }

void TrackView::transportMoved() {
  auto& desk = parts_->desk;
  // The page turns under a play head that has run off it, unless something is
  // being held.
  if (desk.studio.isPlaying() && !desk.isDragging() && !isMouseButtonDown(true) &&
      desk.timeline.x(static_cast<double>(desk.studio.position())) >= desk.timeline.width())
    desk.moveTimeline([&](Timeline& t) { t.follow(desk.studio.position()); });
  parts_->head.place(parts_->deck.lanesX());
}

// ---- what slides up ----

void TrackView::raise(juce::Component& c, bool fromBelow) {
  addAndMakeVisible(c);
  if (fromBelow) parts_->rise.snap(0.0f);
  resized();
  parts_->rise.animateTo(1.0f, kRiseMs);
}

void TrackView::closeLower() {
  // Taken out first: leaving the room gives the player the session again,
  // which comes back here.
  const auto room = std::move(parts_->room);
  const auto exports = std::move(parts_->exports);
  resized();
}

void TrackView::closeLowerSoon() {
  // Posted: the key that closes it is in it.
  juce::MessageManager::callAsync([self = juce::Component::SafePointer<TrackView>(this)] {
    if (self != nullptr) self->closeLower();
  });
}

void TrackView::openRoom(const juce::String& clipId) {
  auto& p = *parts_;
  const auto* d = p.desk.data();
  const auto* clip = d != nullptr ? resoniq::findClip(*d, clipId).second : nullptr;
  if (clip == nullptr || clip->take() == nullptr || clip->take()->di.file.isEmpty() || p.desk.studio.isRecording()) return;
  if (p.room != nullptr && p.room->clipId() == clipId) return;
  const bool wasUp = lower() != nullptr;
  closeLower();
  p.desk.select({clipId});
  p.room = std::make_unique<Room>(p.desk, clipId);
  p.room->onClose = [this] { closeLowerSoon(); };
  raise(*p.room, !wasUp);
}

void TrackView::openExports() {
  if (!isOpen() || parts_->exports != nullptr) return;
  const bool wasUp = lower() != nullptr;
  closeLower();
  parts_->exports = std::make_unique<ExportDeck>(services_);
  parts_->exports->onClose = [this] { closeLowerSoon(); };
  parts_->exports->onResize = [this] { resized(); };
  raise(*parts_->exports, !wasUp);
}

// ---- the session ----

void TrackView::sessionCommand(Session command) {
  if (command == Session::exportIt) return openExports();
  if (command == Session::open) return chooseSession();
  if (services_.studio.create(juce::Time::getCurrentTime().formatted("%Y-%m-%d Session"))) parts_->session.rename();
}

void TrackView::openSessionMenu() {
  std::vector<ContextMenu::Item> items;
  items.push_back({"New", std::nullopt, help::Key::sessionNew, [this] { sessionCommand(Session::create); }});
  items.push_back({juce::String::fromUTF8("Open\xe2\x80\xa6"), std::nullopt, help::Key::sessionOpen, [this] { chooseSession(); }});
  items.push_back({"Rename", std::nullopt, help::Key::sessionRename, [this] { parts_->session.rename(); }});
  items.push_back({"Rig Timeline", std::nullopt, help::Key::rigTimeline, [this] {
                     juce::MessageManager::callAsync([self = juce::Component::SafePointer<TrackView>(this)] {
                       if (self != nullptr) self->openRigTimeline();
                     });
                   }});
  items.push_back({"Export", std::nullopt, help::Key::sessionExport, [this] { openExports(); }});
  if (!resoniq::Session::backups(services_.studio.workstation().session()->folder()).isEmpty())
    items.push_back({"Backups", std::nullopt, help::Key::sessionBackups, [this] {
                       juce::MessageManager::callAsync([self = juce::Component::SafePointer<TrackView>(this)] {
                         if (self != nullptr) self->openBackups();
                       });
                     }});
  items.push_back({"Close", std::nullopt, help::Key::sessionClose, [this] { services_.studio.close(); }});
  parts_->menu = std::make_unique<ContextMenu>(std::move(items));
  parts_->menu->openAtPoint(parts_->session, {4, parts_->session.getHeight() - 4});
}

void TrackView::openRigTimeline(int offset) {
  auto* session = services_.studio.workstation().session();
  if (session == nullptr) return;
  const auto file = session->folder().getChildFile("rig-history.json");
  std::unique_ptr<resoniq::RigTimeline> history;
  if (auto r = resoniq::RigTimeline::open(file, history); r.failed()) return services_.toast.show(r.getErrorMessage());

  std::vector<ContextMenu::Item> items;
  items.push_back({"Save current rig", std::nullopt, help::Key::rigCheckpoint, [this, file] { saveOrRestoreRig(file, {}); }});
  const auto& versions = history->versions();
  const int count = static_cast<int>(versions.size());
  constexpr int page = 6;
  for (int i = offset; i < std::min(count, offset + page); ++i) {
    const auto& v = versions[static_cast<size_t>(count - 1 - i)];
    auto label = v.label.isNotEmpty() ? v.label : v.rig["activePresetName"].toString();
    if (label.isEmpty()) label = "Untitled";
    items.push_back({"Restore " + juce::String(count - i) + "    " + label + "    " + v.time.formatted("%d %b %H:%M:%S"),
                     std::nullopt, help::Key::rigRestore, [this, file, id = v.id] { saveOrRestoreRig(file, id); },
                     services_.studio.isRecording() || services_.studio.isStarting()});
  }
  const auto more = [&](const char* label, int start) {
    items.push_back({label, std::nullopt, help::Key::rigTimeline, [this, start] {
                       juce::MessageManager::callAsync([self = juce::Component::SafePointer<TrackView>(this), start] {
                         if (self != nullptr) self->openRigTimeline(start);
                       });
                     }});
  };
  if (offset > 0) more("Newer", offset - page);
  if (offset + page < count) more("Older", offset + page);
  parts_->menu = std::make_unique<ContextMenu>(std::move(items));
  parts_->menu->setSize(368, parts_->menu->getHeight());
  parts_->menu->openAtPoint(parts_->session, {4, parts_->session.getHeight() - 4});
}

void TrackView::saveOrRestoreRig(const juce::File& file, const juce::String& id) {
  auto& studio = services_.studio;
  auto* session = studio.workstation().session();
  if (session == nullptr || session->folder() != file.getParentDirectory()) return;
  if (id.isNotEmpty() && (studio.isRecording() || studio.isStarting())) return services_.toast.show("Stop recording to restore a rig.");
  std::unique_ptr<resoniq::RigTimeline> history;
  if (auto r = resoniq::RigTimeline::open(file, history); r.failed()) return services_.toast.show(r.getErrorMessage());
  juce::String error;
  const auto current = studio.backend().captureRig(error);
  if (!current.isObject()) return services_.toast.show(error);
  juce::var chosen;
  if (id.isEmpty()) {
    const auto name = current["activePresetName"].toString();
    history->add(current, name.isEmpty() ? juce::String("Rig") : name);
  } else {
    chosen = history->restore(id, current);
    if (!chosen.isObject()) return services_.toast.show("This rig is no longer available.");
  }
  if (auto r = history->save(); r.failed()) return services_.toast.show(r.getErrorMessage());
  if (id.isEmpty()) return services_.toast.show("Rig saved to the timeline.");
  if (auto r = studio.backend().applyRig(chosen); r.failed()) return services_.toast.show(r.getErrorMessage());
  services_.toast.show("Rig restored. The previous rig is on the timeline.");
}

void TrackView::openBackups() {
  auto* session = services_.studio.workstation().session();
  if (session == nullptr) return;
  std::vector<ContextMenu::Item> items;
  for (const auto& file : resoniq::Session::backups(session->folder())) {
    if (static_cast<int>(items.size()) == kBackupsShown) break;
    const auto when = whenText(file.getLastModificationTime());
    items.push_back({when, std::nullopt, help::Key::sessionBackup, [this, file, when] {
                       if (services_.studio.restore(file)) services_.toast.show("The session is as it was: " + when + ".");
                     }});
  }
  parts_->menu = std::make_unique<ContextMenu>(std::move(items));
  parts_->menu->openAtPoint(parts_->session, {4, parts_->session.getHeight() - 4});
}

void TrackView::choose(const juce::String& title, const juce::File& at, const juce::String& kinds, int flags, std::function<void(const juce::Array<juce::File>&)> then) {
  if (parts_->chooser != nullptr) return;
  parts_->chooser = std::make_unique<juce::FileChooser>(title, at, kinds);
  parts_->chooser->launchAsync(juce::FileBrowserComponent::openMode | flags, [self = juce::Component::SafePointer<TrackView>(this), then](const juce::FileChooser& chooser) {
    // Posted: it is let go once this has unwound.
    juce::MessageManager::callAsync([self, then, picked = chooser.getResults()] {
      if (self == nullptr) return;
      self->parts_->chooser.reset();
      if (!picked.isEmpty()) then(picked);
    });
  });
}

void TrackView::chooseSession() {
  choose("Open Session", services_.backend.sessionsFolder(), juce::String("*") + kCapsuleExtension + ";session.json",
         juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories, [this](const auto& picked) { openPath(picked[0]); });
}

void TrackView::openPath(const juce::File& path) {
  auto& studio = services_.studio;
  if (!path.hasFileExtension(kCapsuleExtension)) {
    studio.open(path.isDirectory() ? path : path.getParentDirectory());
    return;
  }
  const auto home = services_.backend.sessionsFolder();
  const auto folder = home.getNonexistentChildFile(path.getFileNameWithoutExtension(), {});
  const bool started = parts_->task.start([this, path, home, folder, &backend = services_.backend](const resoniq::Progress& progress) -> std::function<void()> {
    resoniq::CapsuleReport report;
    auto r = home.createDirectory();
    if (r.wasOk()) r = resoniq::importCapsule(path, folder, report, progress);
    int refused = 0;
    if (r.wasOk())
      for (const auto& a : report.assets) refused += backend.keepRigFile(a.file) ? 0 : 1;
    return [this, r, report, refused, folder] {
      services_.toast.clear();
      if (r.failed()) return services_.toast.show(r.getErrorMessage());
      if (!services_.studio.open(folder)) return;
      if (!report.leftOut.empty()) services_.toast.show("Not in the file: " + listOf(report.leftOut) + ". Load them again to reamp through them.");
      else if (refused > 0) services_.toast.show("Some of its captures were damaged.");
    };
  });
  if (started) services_.toast.pin("Opening " + path.getFileNameWithoutExtension());
}

// ---- audio from outside ----

void TrackView::chooseAudio(const juce::String& trackId) {
  choose("Import Audio", juce::File::getSpecialLocation(juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.caf",
         juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
         [this, trackId](const auto& picked) { importFiles(picked, trackId, services_.studio.position()); });
}

void TrackView::importFiles(const juce::Array<juce::File>& files, const juce::String& trackId, std::int64_t at) {
  auto& studio = services_.studio;
  if (studio.isRecording()) return;
  if (!isOpen() && !studio.create(files[0].getFileNameWithoutExtension())) return;
  auto* session = studio.workstation().session();
  const auto folder = session->audioFolder();
  const bool started = parts_->task.start([this, files, trackId, at, folder, rate = session->data()->sampleRate](const resoniq::Progress& progress) -> std::function<void()> {
    std::vector<resoniq::Take> takes;
    juce::String wrong;
    bool stopped = false;
    for (int i = 0; i < files.size() && !stopped; ++i) {
      resoniq::Take take;
      const auto r = importAudio(files[i], folder, rate, take, [&](double part) { return !(stopped = !progress((i + part) / files.size())); });
      if (r.wasOk()) takes.push_back(std::move(take));
      else if (!stopped) wrong = r.getErrorMessage();
    }
    if (stopped)
      for (const auto& t : takes) folder.getChildFile(t.wet.file).deleteFile();
    return [this, takes, wrong, trackId, at, folder] {
      services_.toast.clear();
      if (wrong.isNotEmpty()) services_.toast.show(wrong);
      // The session may be another one by now.
      if (parts_->desk.audioFolder() != folder) {
        for (const auto& t : takes) folder.getChildFile(t.wet.file).deleteFile();
        return;
      }
      parts_->desk.edit("Import", [&](resoniq::SessionData& d) {
        bool any = false;
        for (const auto& t : takes) any |= placeAudio(d, t, takes.size() == 1 ? trackId : juce::String(), at);
        return any;
      });
    };
  });
  if (started) services_.toast.pin(files.size() == 1 ? "Importing " + files[0].getFileName() : "Importing " + juce::String(files.size()) + " files");
}

bool TrackView::isInterestedInFileDrag(const juce::StringArray& paths) {
  return std::any_of(paths.begin(), paths.end(), [](const auto& p) {
    const juce::File file(p);
    return isAudio(file) || file.hasFileExtension(kCapsuleExtension) || file.getChildFile("session.json").existsAsFile();
  });
}

void TrackView::fileDragMove(const juce::StringArray&, int x, int y) { parts_->deck.showDrop(parts_->deck.getLocalPoint(this, juce::Point<int>(x, y))); }
void TrackView::fileDragExit(const juce::StringArray&) { parts_->deck.showDrop(std::nullopt); }

void TrackView::filesDropped(const juce::StringArray& paths, int x, int y) {
  parts_->deck.showDrop(std::nullopt);
  juce::Array<juce::File> audio;
  for (const auto& p : paths) {
    if (const juce::File file(p); isAudio(file)) audio.add(file);
    else return openPath(file);
  }
  const auto drop = parts_->deck.dropAt(parts_->deck.getLocalPoint(this, juce::Point<int>(x, y)));
  importFiles(audio, drop.trackId, isOpen() ? drop.position : 0);
}

}  // namespace track

std::unique_ptr<Page> makeTrackView(Services& services) { return std::make_unique<track::TrackView>(services); }

}  // namespace t3k::ui
