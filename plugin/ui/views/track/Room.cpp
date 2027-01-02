#include "Room.h"

#include "Rigs.h"
#include "Tape.h"
#include "core/Equipment.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "widgets/Accessible.h"
#include "widgets/ContextMenu.h"

namespace t3k::ui::track {

namespace {
constexpr int kShelf = 208, kLeastStand = 168, kMostStand = 260, kRowHeight = 27;
}

// ---- one rig ----

class Room::Stand : public Clickable {
public:
  Stand(Room& room, int id, const juce::var& rig, const juce::String& name)
      : room_(room), id_(id), rig_(rig), gear_(gearOf(rig)), name_(name),
        keep_("Keep", "Keep " + name, help::Key::roomKeep),
        use_("Load", "Load " + name, help::Key::trackUseRig),
        drop_(Icon::X, "Remove " + name, help::Key::roomDrop) {
    setHelpText(help::text(help::Key::roomHear));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    onClick = [this] { room_.hear(id_); };
    keep_.onClick = [this] { room_.keep(id_); };
    use_.onClick = [this] {
      auto& services = room_.desk_.services;
      const auto r = services.studio.backend().applyRig(rig_);
      services.toast.show(r.failed() ? r.getErrorMessage() : name_ + " is loaded.");
    };
    // Posted: this goes with it.
    drop_.onClick = [this] {
      juce::MessageManager::callAsync([room = juce::Component::SafePointer<Room>(&room_), id = id_] {
        if (room != nullptr) room->drop(id);
      });
    };
    for (auto* k : {&keep_, &use_, &drop_}) addChildComponent(k);
  }

  int id() const { return id_; }

  void sync() {
    const auto* run = room_.reamps_.run(id_);
    const bool good = run != nullptr && run->isGood(), heard = room_.heard_ == id_;
    const bool busy = run != nullptr && !run->isDone();
    failed_ = run != nullptr && run->isDone() && !run->isGood();
    error_ = failed_ ? run->result.result.getErrorMessage() : juce::String();
    kept_ = run != nullptr && run->kept;
    keep_.setVisible(good);
    keep_.setWord(kept_ ? "Kept" : "Keep");
    keep_.setLit(kept_);
    keep_.setEnabled(!kept_);
    use_.setVisible(rig_.isObject() && !busy && !failed_);
    drop_.setVisible(run != nullptr && (isMouseOver(true) || hasKeyboardFocus(true)));
    setTitle(name_ + (busy ? ", rendering" : failed_ ? ", failed" : heard ? ", heard" : ""));
    setToggleState(heard, juce::dontSendNotification);
    resized();
    repaint();
  }

  void mouseEnter(const juce::MouseEvent& e) override { Clickable::mouseEnter(e), sync(); }
  void mouseExit(const juce::MouseEvent& e) override { Clickable::mouseExit(e), sync(); }
  void focusOfChildComponentChanged(FocusChangeType) override { sync(); }

  void step() {
    const auto* run = room_.reamps_.run(id_);
    const float now = run != nullptr && !run->isDone() ? run->progress.load() : 0.0f;
    if (std::exchange(progress_, now) != now) repaint(well());
  }

  void resized() override {
    auto keys = getLocalBounds().withTrimmedBottom(12).removeFromBottom(22);
    const int gap = 6;
    int width = 0;
    for (auto* k : {&keep_, &use_})
      if (k->isVisible()) width += k->bestWidth() + (width > 0 ? gap : 0);
    keys = keys.withSizeKeepingCentre(width, 22);
    for (auto* k : {&keep_, &use_})
      if (k->isVisible()) {
        k->setBounds(keys.removeFromLeft(k->bestWidth()));
        keys.removeFromLeft(gap);
      }
    drop_.setBounds(getWidth() - 30, 8, 20, 18);
  }

  void paintButton(juce::Graphics& g, bool over, bool) override {
    const auto b = getLocalBounds().toFloat();
    const auto* run = room_.reamps_.run(id_);
    const bool heard = getToggleState(), playing = heard && room_.desk_.studio.isPlaying(), busy = run != nullptr && !run->isDone();
    auto area = b;
    area.removeFromBottom(12.0f + 22.0f + 8.0f);
    const auto strip = well().toFloat();
    area.setBottom(strip.getY() - 6.0f);
    const auto title = area.removeFromBottom(18.0f);
    const auto stage = area.withTrimmedTop(12.0f).reduced(10.0f, 0.0f);

    // Light on the wall behind the one that is heard, and on the floor.
    const auto light = [&](juce::Colour c, float strength) {
      const juce::Point<float> at(stage.getCentreX(), stage.getBottom() - stage.getHeight() * 0.45f);
      g.setGradientFill(juce::ColourGradient(c.withAlpha(strength), at, c.withAlpha(0.0f), at.translated(0.0f, b.getWidth() * 0.5f), true));
      g.fillRect(b.withBottom(strip.getY() - 2.0f));
    };
    if (heard) light(theme::kAmber, playing ? 0.20f : 0.13f);
    else if (over) light(theme::kWhite, 0.06f);
    drawRig(g, gear_, stage, busy || failed_ ? 0.35f : heard || over ? 1.0f : 0.72f);

    paint::text(g, name_, title.reduced(10.0f, 0.0f).toNearestInt(), Fonts::sans(13.0f, true), heard ? theme::kWhite : theme::kTitanium, juce::Justification::centred);

    // The recording it gave.
    paint::well(g, strip, 4.0f);
    if (failed_) {
      g.setColour(theme::kAlert);
      g.setFont(Fonts::sans(10.5f));
      g.drawFittedText(error_, strip.toNearestInt().reduced(6, 2), juce::Justification::centred, 2, 0.9f);
      return;
    }
    if (busy) {
      const auto inner = strip.reduced(2.0f);
      paint::fill(g, inner.withWidth(inner.getWidth() * progress_), 3.0f, tape::kWet.withAlpha(0.45f));
      paint::text(g, progress_ > 0.0f ? juce::String(juce::roundToInt(100.0f * progress_)) + "%" : juce::String("Loading"), strip.toNearestInt(), Fonts::mono(10.0f), theme::kTitanium,
                  juce::Justification::centred);
      return;
    }
    const auto* clip = room_.clip();
    const auto* take = run != nullptr ? &run->result.take : nullptr;
    if (clip == nullptr) return;
    if (take == nullptr)
      for (const auto& t : clip->takes)
        if (t.id == room_.takeId_) take = &t;
    if (take == nullptr) return;
    const auto shape = room_.desk_.shape(take->wet);
    if (shape == nullptr || clip->length <= 0) return;
    const auto inner = strip.reduced(4.0f, 3.0f);
    const auto start = take->wet.start + clip->offset - take->at;
    const auto gain = static_cast<float>(std::min(4.0, juce::Decibels::decibelsToGain(take->gainDb)));
    const float middle = inner.getCentreY(), reach = inner.getHeight() / 2.0f;
    juce::RectangleList<float> bars;
    for (float x = 0.0f; x < inner.getWidth(); x += 2.0f) {
      const auto from = start + static_cast<std::int64_t>(x / inner.getWidth() * static_cast<double>(clip->length));
      const auto to = start + static_cast<std::int64_t>((x + 2.0f) / inner.getWidth() * static_cast<double>(clip->length));
      const float h = std::max(0.5f, std::min(1.0f, gain * shape->peak(from, to)) * reach);
      bars.addWithoutMerging({inner.getX() + x, middle - h, 1.3f, 2.0f * h});
    }
    g.setColour(heard ? tape::kWet.brighter(0.2f) : tape::kWet.withAlpha(0.6f));
    g.fillRectList(bars);
    if (heard) {
      const auto at = static_cast<double>(room_.desk_.studio.position() - clip->position) / static_cast<double>(clip->length);
      if (at >= 0.0 && at <= 1.0) {
        g.setColour(theme::kWhite);
        g.fillRect(juce::Rectangle<float>(inner.getX() + static_cast<float>(at) * inner.getWidth(), strip.getY() + 1.0f, 1.5f, strip.getHeight() - 2.0f));
      }
    }
    if (hasKeyboardFocus(false)) paint::border(g, b.reduced(2.0f), 6.0f, theme::kAmber.withAlpha(0.65f));
  }

  juce::Rectangle<int> well() const {
    return getLocalBounds().withTrimmedBottom(12 + 22 + 8).removeFromBottom(getHeight() < 220 ? 26 : 38).reduced(16, 0);
  }

private:
  Room& room_;
  const int id_;
  const juce::var rig_;
  const std::vector<Gear> gear_;
  const juce::String name_;
  juce::String error_;
  float progress_ = 0.0f;
  bool failed_ = false, kept_ = false;
  TinyKey keep_, use_, drop_;
};

// ---- the rigs there are to add ----

class Room::Shelf : public juce::Component {
public:
  explicit Shelf(Room& room) : room_(room) {
    setTitle("Rigs");
    auto& services = room.desk_.services;
    const auto row = [this](const juce::String& name, help::Key help, std::function<void()> add) {
      auto r = std::make_unique<Row>(name, help);
      r->onClick = std::move(add);
      rows_.addAndMakeVisible(*r);
      all_.push_back(std::move(r));
    };
    row("Rig as it is", help::Key::roomLive, [&room] { room.addLive(); });
    for (int i = 0; i < kNumSnapshots; ++i) {
      const auto letter = juce::String::charToString(static_cast<juce::juce_wchar>('A' + i));
      const auto& named = services.chain.state().snapshotNames[static_cast<std::size_t>(i)];
      auto key = std::make_unique<TinyKey>(letter, "Snapshot " + letter + (named.isEmpty() ? "" : ", " + named), help::Key::roomSnapshot);
      key->onClick = [&room, i] { room.addSnapshot(i); };
      addAndMakeVisible(*key);
      snapshots_.push_back(std::move(key));
    }
    for (const auto& p : services.presets.presets()) row(p.name, help::Key::roomPreset, [&room, p] { room.addPreset(p.id, p.name); });
    scroller_.setViewedComponent(&rows_, false);
    addAndMakeVisible(scroller_);
  }
  ~Shelf() override { scroller_.setViewedComponent(nullptr, false); }

  void resized() override {
    auto b = getLocalBounds().withTrimmedLeft(16).withTrimmedRight(10).withTrimmedTop(8);
    auto keys = b.removeFromTop(24);
    const int each = (keys.getWidth() - 3 * 4) / kNumSnapshots;
    for (auto& k : snapshots_) {
      k->setBounds(keys.removeFromLeft(each));
      keys.removeFromLeft(4);
    }
    b.removeFromTop(6);
    scroller_.setBounds(b);
    rows_.setSize(b.getWidth(), static_cast<int>(all_.size()) * kRowHeight);
    for (std::size_t i = 0; i < all_.size(); ++i) all_[i]->setBounds(0, static_cast<int>(i) * kRowHeight, rows_.getWidth(), kRowHeight);
  }

  void paint(juce::Graphics& g) override {
    // Cut at the console's slant from the rigs that stand there.
    const auto b = getLocalBounds().toFloat();
    juce::Path seam;
    seam.addQuadrilateral(tape::kSlant, 0.0f, b.getRight(), 0.0f, b.getRight(), b.getBottom(), 0.0f, b.getBottom());
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff262420), 0.0f, juce::Colour(0xff1a1815), b.getBottom()));
    g.fillPath(seam);
    g.setColour(theme::kBlack);
    g.drawLine(tape::kSlant, 0.0f, 0.0f, b.getBottom(), 1.5f);
    g.setColour(theme::kWhite.withAlpha(0.10f));
    g.drawLine(tape::kSlant + 1.5f, 0.0f, 1.5f, b.getBottom(), 1.0f);
  }

private:
  class Row : public Clickable {
  public:
    Row(const juce::String& name, help::Key help) : name_(name) {
      setTitle("Add " + name);
      setHelpText(help::text(help));
      setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
      auto b = getLocalBounds();
      if (over || hasKeyboardFocus(false)) paint::fill(g, b.toFloat(), 4.0f, theme::kHighlight);
      paint::hairlineH(g, 0.0f, static_cast<float>(b.getRight()), static_cast<float>(b.getBottom() - 1), theme::kWhite.withAlpha(0.06f));
      b = b.reduced(8, 0).translated(0, down ? 1 : 0);
      Icons::draw(g, Icon::Plus, b.removeFromRight(12).toFloat().withSizeKeepingCentre(11.0f, 11.0f), over ? theme::kWhite : theme::kGray);
      paint::text(g, name_, b.withTrimmedRight(6), Fonts::sans(12.0f, true), over ? theme::kWhite : theme::kTitanium);
    }

  private:
    const juce::String name_;
  };

  Room& room_;
  DragScroller scroller_{DragScroller::Axis::vertical};
  juce::Component rows_;
  std::vector<std::unique_ptr<TinyKey>> snapshots_;
  std::vector<std::unique_ptr<Row>> all_;
};

// ---- the room ----

Room::Room(Desk& desk, const juce::String& clipId)
    : desk_(desk), clipId_(clipId), takeId_(clip() != nullptr ? clip()->takeId : juce::String()), reamps_(desk.studio, clipId), close_(Icon::X, "Close", help::Key::roomClose) {
  setTitle("Reamp room");
  setOpaque(true);
  close_.onClick = [this] {
    if (onClose) onClose();
  };
  scroller_.setViewedComponent(&floor_, false);
  addAndMakeVisible(scroller_);
  shelf_ = std::make_unique<Shelf>(*this);
  addAndMakeVisible(*shelf_);
  addAndMakeVisible(close_);
  reamps_.onDone = [this] {
    for (const auto& r : reamps_.runs())
      if (r->isGood()) desk_.shape(r->result.take.wet);
    sync();
    // The level all of them share may have changed.
    if (handed_ != nullptr) play();
  };
  desk_.addListener(this);
  desk_.services.clock.addListener(this);
  sync();
}

Room::~Room() {
  desk_.services.clock.removeListener(this);
  desk_.removeListener(this);
  scroller_.setViewedComponent(nullptr, false);
  if (handed_ != nullptr && desk_.studio.workstation().session() != nullptr) desk_.studio.workstation().audition(nullptr);
}

const resoniq::Clip* Room::clip() const {
  const auto* d = desk_.data();
  return d != nullptr ? resoniq::findClip(*d, clipId_).second : nullptr;
}

void Room::add(const juce::var& rig, const juce::String& name, const juce::String& error) {
  if (!rig.isObject()) {
    desk_.services.toast.show(error.isNotEmpty() ? error : juce::String("This rig could not be read."));
    return;
  }
  reamps_.add({name, rig});
  sync();
  scroller_.setViewPosition(std::max(0, floor_.getWidth() - scroller_.getWidth()), 0);
}

void Room::addLive() {
  juce::String error;
  const auto rig = desk_.studio.backend().captureRig(error);
  const auto name = rigName(rig);
  add(rig, name.isEmpty() ? juce::String("Rig") : name, error);
}

void Room::addSnapshot(int index) {
  juce::String error;
  const auto rig = desk_.studio.backend().captureSnapshotRig(index, error);
  const auto& named = desk_.services.chain.state().snapshotNames[static_cast<std::size_t>(index)];
  const auto letter = juce::String::charToString(static_cast<juce::juce_wchar>('A' + index));
  add(rig, named.isNotEmpty() ? named : (rigName(rig) + " " + letter).trim(), error);
}

void Room::addPreset(const juce::String& presetId, const juce::String& name) {
  juce::String error;
  const auto rig = desk_.studio.backend().capturePresetRig(presetId, error);
  add(rig, name, error);
}

double Room::common() const {
  double level = std::numeric_limits<double>::max();
  for (const auto& r : reamps_.runs()) {
    if (!r->isGood() || !r->result.lufs) continue;
    level = std::min(level, *r->result.lufs + r->result.take.gainDb);
    if (r->heard) level = std::min(level, *r->heard);
  }
  return level;
}

void Room::play() {
  const auto now = desk_.studio.data();
  if (now == nullptr || clip() == nullptr || desk_.studio.isRecording()) return;
  auto d = std::make_shared<resoniq::SessionData>(*now);
  const double level = common();
  const auto setGain = [&](const juce::String& takeId, const std::function<double(double)>& gain) {
    for (auto& t : resoniq::findClip(*d, clipId_).second->takes)
      if (t.id == takeId) t.gainDb = gain(t.gainDb);
  };
  if (const auto* run = reamps_.run(heard_); run != nullptr && run->isGood()) {
    auto result = run->result;
    if (result.lufs) result.take.gainDb = level - *result.lufs;
    if (!resoniq::chooseTake(*d, clipId_, result.take.id)) resoniq::addReamped(*d, clipId_, result);
    else setGain(result.take.id, [&](double) { return result.take.gainDb; });
  } else {
    resoniq::chooseTake(*d, clipId_, takeId_);
    const auto& runs = reamps_.runs();
    const auto measured = std::find_if(runs.begin(), runs.end(), [](const auto& r) { return r->isGood() && r->heard; });
    if (measured != runs.end()) setGain(takeId_, [&](double gain) { return gain + level - *(*measured)->heard; });
  }
  if (const auto* c = clip()) d->loop = {true, c->position, c->end()};
  handed_ = now;
  desk_.studio.workstation().audition(std::move(d));
}

void Room::hear(int id) {
  auto& studio = desk_.studio;
  const auto* run = reamps_.run(id);
  if (studio.isRecording() || (id != 0 && (run == nullptr || !run->isGood()))) return;
  const bool same = heard_ == id;
  if (same && studio.isPlaying()) {
    studio.togglePlay();
    return;
  }
  heard_ = id;
  play();
  const auto* c = clip();
  if (c != nullptr && (studio.position() < c->position || studio.position() >= c->end())) studio.workstation().seek(c->position);
  if (!studio.isPlaying() && !studio.isStarting()) studio.togglePlay();
  sync();
}

bool Room::keep(int id) {
  auto* run = reamps_.run(id);
  if (run == nullptr || !run->isGood() || run->kept) return false;
  // Before the edit: hearing of it puts the room in order again.
  run->kept = true;
  heard_ = id;
  if (!desk_.edit("Reamp", [&](resoniq::SessionData& d) { return resoniq::addReamped(d, clipId_, run->result); })) run->kept = false;
  return run->kept;
}

void Room::drop(int id) {
  if (heard_ == id) {
    heard_ = 0;
    reamps_.drop(id);
    play();
  } else {
    reamps_.drop(id);
  }
  sync();
}

void Room::sync() {
  const auto& runs = reamps_.runs();
  std::erase_if(stands_, [&](const auto& s) { return s->id() != 0 && reamps_.run(s->id()) == nullptr; });
  if (stands_.empty()) {
    const auto* c = clip();
    const auto* take = c != nullptr ? c->take() : nullptr;
    const auto name = take != nullptr ? rigName(take->rig) : juce::String();
    stands_.push_back(std::make_unique<Stand>(*this, 0, take != nullptr ? take->rig : juce::var(), name.isEmpty() ? juce::String("As recorded") : name));
    floor_.addAndMakeVisible(*stands_.back());
  }
  for (const auto& r : runs)
    if (std::none_of(stands_.begin(), stands_.end(), [&](const auto& s) { return s->id() == r->id; })) {
      stands_.push_back(std::make_unique<Stand>(*this, r->id, r->rig.rig, r->rig.name));
      floor_.addAndMakeVisible(*stands_.back());
    }
  for (auto& s : stands_) s->sync();
  resized();
}

void Room::sessionShown() {
  if (!isStanding()) return;
  reamps_.go();
  // An edit gave the player the session itself again.
  if (handed_ != nullptr && handed_ != desk_.studio.data()) play();
  for (auto& s : stands_) s->sync();
}

void Room::waveformsRead() {
  for (auto& s : stands_) s->repaint();
}

void Room::transportMoved() {
  for (auto& s : stands_)
    if (s->id() == heard_) s->repaint(s->well());
}

void Room::tick() {
  for (auto& s : stands_) s->step();
}

void Room::resized() {
  auto b = getLocalBounds().withTrimmedTop(kHeading);
  close_.setBounds(getWidth() - 32, (kHeading - 20) / 2, 22, 20);
  shelf_->setBounds(b.removeFromRight(getWidth() < 860 ? kShelf - 24 : kShelf));
  scroller_.setBounds(b);
  const int count = std::max(1, static_cast<int>(stands_.size()));
  const int each = juce::jlimit(kLeastStand, kMostStand, b.getWidth() / count);
  floor_.setSize(std::max(b.getWidth(), each * count), b.getHeight());
  int x = std::max(0, (floor_.getWidth() - each * count) / 2);
  for (auto& s : stands_) {
    s->setBounds(x, 0, each, floor_.getHeight());
    x += each;
  }
}

void Room::paint(juce::Graphics& g) {
  const auto b = getLocalBounds().toFloat();
  g.fillAll(juce::Colour(0xff0f0d0c));
  // A wall and a floor for the rigs to stand on.
  const auto room = b.withTrimmedTop(static_cast<float>(kHeading));
  const float floor = room.getBottom() - (getHeight() - kHeading < 220 ? 98.0f : 112.0f);
  {
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(room.withBottom(floor).toNearestInt());
    equipment::tile(g, "wall", room, 288.0f);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::black.withAlpha(0.55f), room.getY(), juce::Colours::black.withAlpha(0.35f), floor));
    g.fillRect(room);
  }
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff1b1815), floor, juce::Colour(0xff0e0c0b), room.getBottom()));
  g.fillRect(room.withTop(floor));
  // Its edge: the seam of the deck that slid up.
  const auto top = b.withHeight(static_cast<float>(kHeading));
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff2b2823), 0.0f, juce::Colour(0xff201e1a), top.getBottom()));
  g.fillRect(top);
  paint::hairlineH(g, 0.0f, b.getRight(), 0.0f, theme::kWhite.withAlpha(0.16f));
  paint::hairlineH(g, 0.0f, b.getRight(), top.getBottom() - 1.0f, theme::kBlack);
  auto words = top.toNearestInt().withTrimmedLeft(12);
  const auto heading = Fonts::width(Fonts::panel(10.0f), "REAMP ROOM");
  paint::text(g, "REAMP ROOM", words.removeFromLeft(static_cast<int>(heading) + 6), Fonts::panel(10.0f), theme::kTitanium);
  words.removeFromLeft(12);
  if (const auto* c = clip())
    for (const auto& t : c->takes)
      if (t.id == takeId_) paint::text(g, t.name, words, Fonts::sans(12.0f, true), theme::kWhite);
}

}  // namespace t3k::ui::track
