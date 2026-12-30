#include "Deck.h"

#include <algorithm>
#include <cmath>

#include "Edits.h"
#include "Rigs.h"
#include "Tape.h"
#include "core/Paint.h"
#include "core/Wheel.h"

namespace t3k::ui::track {

namespace {
constexpr int kMostRow = 300, kFoot = 40;
constexpr int kClipTop = 3, kClipFoot = 4;
constexpr double kFallPerTick = 1.6;  // dB, of a meter with nothing under it
const juce::Colour kLaneFill{0xff0f0e0c};

bool sameKey(const juce::KeyPress& key, int code, juce::ModifierKeys mods = {}) {
  return key.getKeyCode() == code && key.getModifiers().withoutMouseButtons() == mods;
}
}  // namespace

// ---- the lanes under the clips ----

class Deck::Lanes : public juce::Component {
public:
  explicit Lanes(Deck& deck) : deck_(deck) {
    setHelpText(help::text(help::Key::trackLane));
    setTitle("Lanes");
  }

  void paint(juce::Graphics& g) override {
    const auto& t = deck_.desk_.timeline;
    const auto area = g.getClipBounds();
    // Below the last track the machine's plate, with the bars marked on it.
    const int foot = deck_.rows_.empty() ? 0 : deck_.rows_.back().bottom();
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff191714), static_cast<float>(foot), juce::Colour(0xff110f0e), static_cast<float>(getHeight())));
    g.fillRect(getLocalBounds().withTop(foot));
    drawGrid(g, t, getLocalBounds().withTop(foot).getIntersection(area).toFloat());
    for (const auto& row : deck_.rows_) {
      const juce::Rectangle<int> lane(0, row.y, getWidth(), row.bottom() - row.y);
      if (!lane.intersects(area)) continue;
      g.setColour(kLaneFill);
      g.fillRect(lane);
      g.setGradientFill(juce::ColourGradient::vertical(theme::kBlack.withAlpha(0.6f), static_cast<float>(row.y), theme::kBlack.withAlpha(0.0f),
                                                       static_cast<float>(row.y + 8)));
      g.fillRect(lane.withHeight(8));
      drawGrid(g, t, lane.getIntersection(area).toFloat());
      g.setColour(theme::kWhite.withAlpha(0.06f));
      g.fillRect(lane.withTop(lane.getBottom() - 1));
    }
    if (const auto* d = deck_.desk_.data(); d != nullptr && d->loop.on) {
      for (const auto at : {d->loop.start, d->loop.end}) {
        g.setColour(theme::kAmber.withAlpha(0.28f));
        g.fillRect(juce::Rectangle<float>(static_cast<float>(t.x(static_cast<double>(at))) - 0.5f, 0.0f, 1.0f,
                                          static_cast<float>(deck_.rows_.empty() ? 0 : deck_.rows_.back().bottom())));
      }
    }
  }

  void mouseDown(const juce::MouseEvent& e) override {
    last_ = e.x;
    panned_ = false;
  }
  // The scroller pans up and down, this sideways.
  void mouseDrag(const juce::MouseEvent& e) override {
    if (!panned_ && std::abs(e.getDistanceFromDragStartX()) < 6) return;
    panned_ = true;
    deck_.desk_.moveTimeline([&](Timeline& t) { t.scrollBy(last_ - e.x); });
    last_ = e.x;
  }
  void mouseUp(const juce::MouseEvent& e) override {
    if (panned_ || DragScroller::panning(*this) || e.mods.isRightButtonDown()) return;
    deck_.desk_.select({});
    deck_.desk_.studio.workstation().seek(deck_.desk_.snap(deck_.desk_.timeline.at(e.x), e.mods.isCommandDown()));
  }
  void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) {
      deck_.desk_.moveTimeline([&](Timeline& t) { t.zoomBy(std::exp(w.deltaY * 1.6), e.position.x); });
      return;
    }
    const bool overflows = deck_.scroller_.getViewedComponent()->getHeight() > deck_.scroller_.getHeight();
    const bool sideways = std::abs(w.deltaX) > std::abs(w.deltaY) || e.mods.isShiftDown() || !overflows;
    if (!sideways) {
      juce::Component::mouseWheelMove(e, w);
      return;
    }
    const float delta = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
    deck_.desk_.moveTimeline([&](Timeline& t) { t.scrollBy(-delta * wheel::kPixelsPerUnit * 0.5f); });
  }
  void mouseMagnify(const juce::MouseEvent& e, float factor) override {
    deck_.desk_.moveTimeline([&](Timeline& t) { t.zoomBy(factor, e.position.x); });
  }

private:
  static void drawGrid(juce::Graphics& g, const Timeline& t, juce::Rectangle<float> area) {
    const double step = t.step(14.0), bar = t.bar();
    for (double p = std::max(0.0, std::floor(static_cast<double>(t.at(area.getX() - 1.0f)) / step) * step);; p += step) {
      const auto x = static_cast<float>(t.x(p));
      if (x > area.getRight() + 1.0f) break;
      const double bars = p / bar;
      g.setColour(theme::kWhite.withAlpha(std::abs(bars - std::round(bars)) < 1.0e-4 ? 0.085f : 0.035f));
      g.fillRect(juce::Rectangle<float>(std::round(x), area.getY(), 1.0f, area.getHeight()));
    }
  }

  Deck& deck_;
  int last_ = 0;
  bool panned_ = false;
};

class Deck::Sheet : public juce::Component {
public:
  Sheet() { setInterceptsMouseClicks(false, true); }
};

// A recording as it is made, over whatever was on the track.
class Deck::Growing : public juce::Component {
public:
  Growing(Deck& deck, const resoniq::RecordingSoFar::Entry& entry) : deck_(deck), entry_(entry) { setInterceptsMouseClicks(false, false); }
  const juce::String& trackId() const { return entry_.trackId; }

  void advance(const std::vector<resoniq::RecordingSoFar::Pass>& passes) {
    const auto& t = deck_.desk_.timeline;
    const auto now = deck_.desk_.studio.position();
    const bool more = passes.size() != passes_.size();
    passes_ = passes;
    if (more) repaint();
    desk().shape({entry_.di, 0}, true);
    desk().shape({entry_.wet, 0}, true);
    const int from = juce::roundToInt(t.x(static_cast<double>(std::min(drawn_, now)))) - 8, to = juce::roundToInt(t.x(static_cast<double>(now))) + 8;
    repaint(from, 0, std::max(16, to - from), getHeight());
    drawn_ = now;
  }

  void paint(juce::Graphics& g) override {
    auto& desk = deck_.desk_;
    const auto& t = desk.timeline;
    // What is under a pass is the one before it, until this one has covered it.
    for (std::size_t i = passes_.size() > 2 ? passes_.size() - 2 : 0; i < passes_.size(); ++i) {
      const auto& p = passes_[i];
      const auto length = p.length >= 0 ? p.length : std::max<std::int64_t>(0, desk.studio.position() - p.position);
      if (length <= 0) continue;
      const auto x = static_cast<float>(t.x(static_cast<double>(p.position)));
      const juce::Rectangle<float> box(x, 0.0f, static_cast<float>(static_cast<double>(length) / t.samplesPerPoint()), static_cast<float>(getHeight()));
      tape::Look look;
      look.recording = true;
      tape::drawBody(g, box, look);
      resoniq::Clip clip;
      clip.position = p.position;
      clip.length = length;
      resoniq::Take take;
      take.di = {entry_.di, p.file};
      take.wet = {entry_.wet, p.file};
      take.length = length;
      const auto dry = desk.shape(take.di, true), wet = desk.shape(take.wet, true);
      juce::Graphics::ScopedSaveState state(g);
      g.reduceClipRegion(tape::outline(box));
      tape::drawTake(g, t, clip, take, dry.get(), wet.get(), 0.0f, box.withTrimmedTop(static_cast<float>(tape::kTitle)).withTrimmedBottom(2.0f), 1.0f);
      if (box.getWidth() > 60.0f)
        paint::text(g, passes_.size() > 1 ? "Take " + juce::String(static_cast<int>(i) + 1) : juce::String("Recording"),
                    juce::Rectangle<float>(std::max(0.0f, x) + 9.0f, 0.0f, 90.0f, static_cast<float>(tape::kTitle)).toNearestInt(), Fonts::sans(10.5f, true),
                    theme::kWhite);
    }
  }

private:
  Desk& desk() { return deck_.desk_; }

  Deck& deck_;
  const resoniq::RecordingSoFar::Entry entry_;
  std::vector<resoniq::RecordingSoFar::Pass> passes_;
  std::int64_t drawn_ = 0;
};

// ---- the deck ----

Deck::Deck(Desk& desk) : desk_(desk) {
  sheet_ = std::make_unique<Sheet>();
  lanes_ = std::make_unique<Lanes>(*this);
  sheet_->addAndMakeVisible(*lanes_);
  add_ = std::make_unique<TinyKey>(Icon::Plus, "Add track", help::Key::trackAdd);
  add_->onClick = [this] { openAddMenu(); };
  sheet_->addAndMakeVisible(*add_);
  scroller_.setViewedComponent(sheet_.get(), false);
  addAndMakeVisible(scroller_);
  scroller_.onScroll = [this] { repaint(); };
  desk_.addListener(this);
  desk_.services.clock.addListener(this);
}

Deck::~Deck() {
  desk_.services.clock.removeListener(this);
  desk_.removeListener(this);
  scroller_.setViewedComponent(nullptr, false);
}

void Deck::setHeadWidth(int width) {
  headWidth_ = width;
  lanesX_ = width - static_cast<int>(tape::kSlant);
}

void Deck::paint(juce::Graphics& g) {
  g.fillAll(kLaneFill.darker(0.4f));
  g.setColour(theme::kSurface);
  g.fillRect(0, 0, lanesX_, getHeight());
}

void Deck::paintOverChildren(juce::Graphics& g) {
  const auto view = scroller_.getViewArea();
  paint::scrollFades(g, scroller_.getBounds().toFloat(), 14.0f, view.getY() > 0, view.getBottom() < sheet_->getHeight(), theme::kBlack);
  if (!drop_) return;
  const auto x = static_cast<float>(lanesX_ + desk_.timeline.x(static_cast<double>(drop_->position)));
  auto on = getLocalBounds().toFloat();
  for (const auto& r : rows_)
    if (r.trackId == drop_->trackId) on = on.withY(static_cast<float>(r.y - view.getY())).withHeight(static_cast<float>(r.height));
    else if (drop_->trackId.isEmpty()) on = on.withTop(static_cast<float>(std::min(getHeight() - 24, r.bottom() - view.getY())));
  g.setColour(theme::kWhite.withAlpha(0.10f));
  g.fillRect(on.withLeft(x));
  g.setColour(theme::kWhite);
  g.fillRect(on.withLeft(x).withWidth(1.5f));
}

Deck::Drop Deck::dropAt(juce::Point<int> p) const {
  return {trackAt(p.y + scroller_.getViewPositionY()), p.x < lanesX_ ? 0 : desk_.snap(desk_.timeline.at(p.x - lanesX_), false)};
}

void Deck::showDrop(std::optional<juce::Point<int>> at) {
  drop_ = at ? std::optional(dropAt(*at)) : std::nullopt;
  repaint();
}

void Deck::resized() {
  scroller_.setBounds(getLocalBounds());
  layOut();
}

void Deck::sessionShown() { layOut(); }

void Deck::timelineMoved() {
  placeClips();
  for (auto& t : takes_) t->repaint();
  for (auto& a : automation_) a->repaint();
  lanes_->repaint();
}

void Deck::waveformsRead() {
  for (auto& c : clips_) c->repaint();
  for (auto& r : growing_) r->repaint();
  for (auto& t : takes_) t->repaint();
}

void Deck::layOut() {
  const auto* d = desk_.data();
  if (d == nullptr || getWidth() <= 0) {
    rows_.clear();
    heads_.clear();
    clips_.clear();
    growing_.clear();
    takes_.clear();
    automation_.clear();
    return;
  }
  // The tracks share the height there is.
  const int count = std::max(1, static_cast<int>(d->tracks.size()));
  // What is unfolded takes its room from all of them.
  int more = 0;
  for (const auto& t : d->tracks) {
    if (desk_.lane(t.id).isNotEmpty()) more += AutomationView::kHeight;
    for (const auto& c : t.clips)
      if (c.id == desk_.unfolded() && c.takes.size() > 1) more += static_cast<int>(c.takes.size()) * TakeLane::kHeight + 6;
  }
  const int each = juce::jlimit(TrackHead::kLeast, kMostRow, (getHeight() - kFoot - more) / count);
  rows_.clear();
  int y = 0;
  for (const auto& t : d->tracks) {
    Row row;
    row.trackId = t.id;
    row.y = y;
    row.height = each;
    if (desk_.lane(t.id).isNotEmpty()) row.laneHeight = AutomationView::kHeight;
    for (const auto& c : t.clips)
      if (c.id == desk_.unfolded() && c.takes.size() > 1) row.takesHeight = static_cast<int>(c.takes.size()) * TakeLane::kHeight + 6;
    y = row.bottom();
    rows_.push_back(row);
  }
  sheet_->setSize(scroller_.getWidth(), std::max(y + kFoot, scroller_.getHeight()));
  lanes_->setBounds(lanesX_, 0, std::max(0, getWidth() - lanesX_), sheet_->getHeight());

  // Kept by id, so that what is in the hand or has the focus stays.
  std::erase_if(heads_, [&](const auto& h) { return resoniq::findTrack(*d, h->id()) == nullptr; });
  for (std::size_t i = 0; i < rows_.size(); ++i) {
    const auto& row = rows_[i];
    auto it = std::find_if(heads_.begin(), heads_.end(), [&](const auto& h) { return h->id() == row.trackId; });
    if (it == heads_.end()) {
      auto head = std::make_unique<TrackHead>(desk_, row.trackId);
      head->onMenu = [this, h = head.get()](juce::Component&, juce::Point<int> at) { openTrackMenu(*h, at); };
      sheet_->addAndMakeVisible(*head);
      heads_.push_back(std::move(head));
      it = std::prev(heads_.end());
    }
    (*it)->setBounds(0, row.y, headWidth_, row.height);
    (*it)->sync(d->tracks[i]);
  }
  add_->setBounds(12, y + 9, 26, 22);
  placeClips();
  placeAutomation();
  placeTakes();
  syncRecording();
  lanes_->repaint();
}

void Deck::placeClips() {
  const auto* d = desk_.data();
  if (d == nullptr) return;
  const auto& t = desk_.timeline;
  std::erase_if(clips_, [&](const auto& c) { return resoniq::findClip(*d, c->id()).second == nullptr; });
  bool anySolo = false;
  for (const auto& track : d->tracks) anySolo |= track.solo;
  for (std::size_t i = 0; i < d->tracks.size() && i < rows_.size(); ++i) {
    const auto& track = d->tracks[i];
    const bool muted = track.mute || (anySolo && !track.solo);
    for (const auto& c : track.clips) {
      auto it = std::find_if(clips_.begin(), clips_.end(), [&](const auto& v) { return v->id() == c.id; });
      if (it == clips_.end()) {
        clips_.push_back(std::make_unique<ClipView>(desk_, *this, c.id));
        lanes_->addAndMakeVisible(*clips_.back());
        it = std::prev(clips_.end());
      }
      const int x = juce::roundToInt(t.x(static_cast<double>(c.position))), right = juce::roundToInt(t.x(static_cast<double>(c.end())));
      (*it)->setBounds(x - tape::kOver, rows_[i].y + kClipTop, std::max(2, right - x) + 2 * tape::kOver, rows_[i].height - kClipTop - kClipFoot);
      (*it)->sync(muted);
    }
  }
  for (auto& r : growing_) r->repaint();
}

void Deck::placeTakes() {
  const auto& id = desk_.unfolded();
  const auto* clip = id.isNotEmpty() ? resoniq::findClip(*desk_.data(), id).second : nullptr;
  const auto count = clip != nullptr && clip->takes.size() > 1 ? clip->takes.size() : 0;
  takes_.resize(std::min(takes_.size(), count));
  for (std::size_t i = 0; i < count; ++i) {
    const auto& take = clip->takes[i].id;
    if (i == takes_.size()) takes_.emplace_back();
    auto& lane = takes_[i];
    if (lane == nullptr || lane->clipId() != id || lane->takeId() != take) {
      lane = std::make_unique<TakeLane>(desk_, id, take);
      lane->onMenu = [this](TakeLane& l, juce::Point<int> at) { openTakeMenu(l, at); };
      sheet_->addAndMakeVisible(*lane);
    }
    for (const auto& row : rows_)
      if (row.takesHeight > 0)
        lane->setBounds(0, row.y + row.height + row.laneHeight + 2 + static_cast<int>(i) * TakeLane::kHeight, sheet_->getWidth(), TakeLane::kHeight);
    lane->sync(lanesX_);
  }
}

void Deck::placeAutomation() {
  std::erase_if(automation_, [&](const auto& a) {
    return std::none_of(rows_.begin(), rows_.end(), [&](const auto& r) { return r.trackId == a->trackId() && r.laneHeight > 0; });
  });
  for (const auto& row : rows_) {
    if (row.laneHeight == 0) continue;
    auto it = std::find_if(automation_.begin(), automation_.end(), [&](const auto& a) { return a->trackId() == row.trackId; });
    if (it == automation_.end()) {
      automation_.push_back(std::make_unique<AutomationView>(desk_, row.trackId));
      sheet_->addAndMakeVisible(*automation_.back());
      it = std::prev(automation_.end());
    }
    (*it)->setBounds(0, row.y + row.height, sheet_->getWidth(), row.laneHeight);
    (*it)->sync(lanesX_);
  }
}

void Deck::syncRecording() {
  const bool on = desk_.studio.isRecording();
  if (!on) {
    growing_.clear();
    return;
  }
  const auto far = desk_.studio.workstation().recordingSoFar();
  for (const auto& e : far.tracks) {
    const auto row = std::find_if(rows_.begin(), rows_.end(), [&](const auto& r) { return r.trackId == e.trackId; });
    if (row == rows_.end()) continue;
    auto it = std::find_if(growing_.begin(), growing_.end(), [&](const auto& g) { return g->trackId() == e.trackId; });
    if (it == growing_.end()) {
      growing_.push_back(std::make_unique<Growing>(*this, e));
      it = std::prev(growing_.end());
      lanes_->addAndMakeVisible(**it);
    }
    (*it)->toFront(false);
    (*it)->setBounds(0, row->y + kClipTop, lanes_->getWidth(), row->height - kClipTop - kClipFoot);
    (*it)->advance(far.passes);
  }
}

void Deck::transportMoved() {
  if (desk_.studio.isRecording()) syncRecording();
}

void Deck::tick() {
  const bool playing = desk_.studio.isPlaying();
  if (!playing && levels_.empty()) return;
  const auto* d = desk_.data();
  if (d == nullptr) return;
  for (auto& head : heads_) {
    float db = -100.0f;
    if (playing) {
      const auto [left, right] = desk_.studio.workstation().takeTrackPeak(head->id());
      db = juce::Decibels::gainToDecibels(std::max(left, right));
      // What is being recorded is heard through the rig, not from the track.
      if (const auto* t = resoniq::findTrack(*d, head->id()); t != nullptr && t->arm && desk_.studio.isRecording())
        db = std::max(db, desk_.services.meters.level(MeterStore::mainId(false)));
    }
    const auto it = levels_.find(head->id());
    if (it != levels_.end()) db = std::max(db, it->second - static_cast<float>(kFallPerTick));
    head->setMeter(db);
    if (db > static_cast<float>(Slide::kLeast)) levels_[head->id()] = db;
    else if (it != levels_.end()) levels_.erase(it);
  }
}

juce::String Deck::trackAt(int y) const {
  const auto* d = desk_.data();
  if (d == nullptr) return {};
  for (std::size_t i = 0; i < rows_.size() && i < d->tracks.size(); ++i)
    if (y >= rows_[i].y && y < rows_[i].bottom() && d->tracks[i].kind != resoniq::TrackKind::bus) return rows_[i].trackId;
  return {};
}

// ---- what is done to the clips ----

bool Deck::headInside(const resoniq::Clip& c) const {
  const auto at = desk_.studio.position();
  return at > c.position && at < c.end();
}

bool Deck::split() {
  const auto at = desk_.studio.position();
  return desk_.edit("Split", [&](resoniq::SessionData& d) {
    bool any = false;
    for (const auto& id : desk_.selection()) any |= resoniq::splitClip(d, id, at).isNotEmpty();
    return any;
  });
}

bool Deck::duplicate() {
  juce::StringArray made;
  const auto ids = desk_.selection();
  if (!desk_.edit("Duplicate", [&](resoniq::SessionData& d) { return duplicateClips(d, ids, made); })) return false;
  desk_.select(made);
  return true;
}

bool Deck::remove() {
  const auto ids = desk_.selection();
  return !ids.isEmpty() && desk_.edit("Delete clip", [&](resoniq::SessionData& d) { return removeClips(d, ids); });
}

bool Deck::nudge(int steps) {
  const auto ids = desk_.selection();
  const auto by = static_cast<std::int64_t>(steps * desk_.timeline.snapStep());
  return desk_.edit("Move clip", [&](resoniq::SessionData& d) { return moveClips(d, ids, by); });
}

bool Deck::trimToHead(bool start) {
  const auto at = desk_.studio.position();
  return desk_.edit("Trim clip", [&](resoniq::SessionData& d) {
    bool any = false;
    for (const auto& id : desk_.selection())
      if (const auto* c = resoniq::findClip(d, id).second; c != nullptr && (start ? at < c->end() : at > c->position))
        any |= resoniq::trimClip(d, id, start ? at : c->position, start ? c->end() : at);
    return any;
  });
}

bool Deck::fadeToHead(bool in) {
  const auto at = desk_.studio.position();
  return desk_.edit(in ? "Fade in" : "Fade out", [&](resoniq::SessionData& d) {
    bool any = false;
    for (const auto& id : desk_.selection()) {
      const auto* c = resoniq::findClip(d, id).second;
      if (c == nullptr || at < c->position || at > c->end()) continue;
      auto first = c->fadeIn, last = c->fadeOut;
      if (in) first.length = std::min(at - c->position, c->length - last.length);
      else last.length = std::min(c->end() - at, c->length - first.length);
      any |= resoniq::setFades(d, id, first, last);
    }
    return any;
  });
}

bool Deck::turn(double db) {
  return desk_.edit("Clip level", [&](resoniq::SessionData& d) {
    bool any = false;
    for (const auto& id : desk_.selection())
      if (auto* c = resoniq::findClip(d, id).second; c != nullptr) {
        c->gainDb = juce::jlimit(-40.0, 24.0, c->gainDb + db);
        any = true;
      }
    return any;
  }, "clip level " + desk_.selection().joinIntoString(","));
}

bool Deck::crossfade() {
  return desk_.edit("Crossfade", [&](resoniq::SessionData& d) {
    bool any = false;
    for (const auto& id : desk_.selection()) any |= crossfadeWithNext(d, id);
    return any;
  });
}

void Deck::loopSelection() {
  const auto* d = desk_.data();
  if (d == nullptr) return;
  std::int64_t start = std::numeric_limits<std::int64_t>::max(), end = 0;
  for (const auto& id : desk_.selection())
    if (const auto* c = resoniq::findClip(*d, id).second; c != nullptr) {
      start = std::min(start, c->position);
      end = std::max(end, c->end());
    }
  if (end > start) desk_.studio.workstation().setLoop({true, start, end});
}

void Deck::takeUpRig(const juce::var& rig) {
  if (const auto r = desk_.studio.backend().applyRig(rig); r.failed()) desk_.services.toast.show(r.getErrorMessage());
  else desk_.services.toast.show("The rig of this take is loaded.");
}

bool Deck::clipKey(const juce::KeyPress& key) {
  using K = juce::KeyPress;
  const auto shift = juce::ModifierKeys(juce::ModifierKeys::shiftModifier);
  if (desk_.data() == nullptr) return false;
  const bool any = !desk_.selection().isEmpty();
  const auto c = key.getTextCharacter();
  if (sameKey(key, K::escapeKey)) {
    if (desk_.isDragging()) desk_.cancel();
    else if (desk_.unfolded().isNotEmpty()) desk_.unfold({});
    else if (any) desk_.select({});
    else return false;
    return true;
  }
  if (key == K('d', juce::ModifierKeys::commandModifier, 0)) return any && duplicate();
  if (key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown() || key.getModifiers().isAltDown()) return false;
  if (c == '+' || c == '=' || c == '-') {
    const double x = juce::jlimit(0.0, static_cast<double>(desk_.timeline.width()), desk_.timeline.x(static_cast<double>(desk_.studio.position())));
    desk_.moveTimeline([&](Timeline& t) { t.zoomBy(c == '-' ? 1.0 / 1.4 : 1.4, x); });
    return true;
  }
  if (c == 'f' || c == 'F') {
    desk_.moveTimeline([](Timeline& t) { t.showAll(); });
    return true;
  }
  if (!any) {
    // Without a clip in hand the arrows move the play head.
    const int by = sameKey(key, K::rightKey) ? 1 : sameKey(key, K::leftKey) ? -1 : 0;
    if (by == 0) return false;
    const auto at = static_cast<double>(desk_.studio.position()) + by * desk_.timeline.snapStep();
    desk_.studio.workstation().seek(desk_.timeline.snapped(static_cast<std::int64_t>(at)));
    return true;
  }
  if (sameKey(key, K::deleteKey) || sameKey(key, K::backspaceKey)) return remove();
  if (sameKey(key, K::leftKey)) return nudge(-1);
  if (sameKey(key, K::rightKey)) return nudge(1);
  if (sameKey(key, K::upKey, shift)) return turn(1.0);
  if (sameKey(key, K::downKey, shift)) return turn(-1.0);
  switch (c) {
    case 's': return split(), true;
    case '[': return trimToHead(true), true;
    case ']': return trimToHead(false), true;
    case '{': return fadeToHead(true), true;
    case '}': return fadeToHead(false), true;
    case 'x': return crossfade(), true;
    case 't': return desk_.unfold(desk_.unfolded() == desk_.current() ? juce::String() : desk_.current()), true;
    case 'a': return openRoom(desk_.current()), true;
    default: return false;
  }
}

// ---- menus ----

void Deck::open(std::vector<ContextMenu::Item> items, juce::Component& from, juce::Point<int> at) {
  menu_ = std::make_unique<ContextMenu>(std::move(items));
  menu_->openAtPoint(from, at);
}

void Deck::openClipMenu(juce::Component& from, juce::Point<int> at) {
  const auto* d = desk_.data();
  const auto id = desk_.current();
  const auto* c = d != nullptr ? resoniq::findClip(*d, id).second : nullptr;
  if (c == nullptr) return;
  const auto* take = c->take();
  const bool inside = headInside(*c);
  std::vector<ContextMenu::Item> items;
  if (take != nullptr && take->di.file.isNotEmpty())
    items.push_back({"Reamp", std::nullopt, help::Key::trackReamp, [this, id] { openRoom(id); }});
  if (take != nullptr && take->rig.isObject())
    items.push_back({"Use this rig", std::nullopt, help::Key::trackUseRig, [this, rig = take->rig] { takeUpRig(rig); }});
  if (c->takes.size() > 1) items.push_back({"Takes", std::nullopt, help::Key::trackTakes, [this, id] { desk_.unfold(id); }});
  if (inside) {
    items.push_back({"Split", std::nullopt, help::Key::trackSplit, [this] { split(); }});
    items.push_back({"Fade in", std::nullopt, help::Key::trackFadeIn, [this] { fadeToHead(true); }});
    items.push_back({"Fade out", std::nullopt, help::Key::trackFadeOut, [this] { fadeToHead(false); }});
  }
  auto test = *d;
  if (crossfadeWithNext(test, id)) items.push_back({"Crossfade", std::nullopt, help::Key::trackCrossfade, [this] { crossfade(); }});
  items.push_back({"Loop", std::nullopt, help::Key::trackLoopClip, [this] { loopSelection(); }});
  items.push_back({"Duplicate", std::nullopt, help::Key::trackDuplicate, [this] { duplicate(); }});
  items.push_back({"Delete", std::nullopt, help::Key::trackDelete, [this] { remove(); }});
  open(std::move(items), from, at);
}

void Deck::openTrackMenu(TrackHead& head, juce::Point<int> at) {
  const auto* d = desk_.data();
  const auto* t = d != nullptr ? resoniq::findTrack(*d, head.id()) : nullptr;
  if (t == nullptr) return;
  const auto id = head.id();
  std::vector<ContextMenu::Item> items;
  items.push_back({"Rename", std::nullopt, help::Key::trackRename, [h = juce::Component::SafePointer<TrackHead>(&head)] {
                     if (h != nullptr) h->rename();
                   }});
  const bool shown = desk_.lane(id).isNotEmpty();
  items.push_back({shown ? "Close lane" : "Automate", std::nullopt, shown ? help::Key::trackLaneClose : help::Key::trackAutomate,
                   [this, id, shown] { desk_.showLane(id, shown ? "" : resoniq::AutomationLane::kLevel); }});
  if (t->kind != resoniq::TrackKind::bus)
    items.push_back({juce::String::fromUTF8("Import\xe2\x80\xa6"), std::nullopt, help::Key::trackImport, [this, id] {
                       if (onImport) onImport(id);
                     }});
  items.push_back({"Remove", std::nullopt, help::Key::trackRemove, [this, id] {
                     desk_.edit("Remove track", [&](resoniq::SessionData& s) { return resoniq::removeTrack(s, id); });
                   }});
  open(std::move(items), head, at);
}

void Deck::openTakeMenu(TakeLane& lane, juce::Point<int> at) {
  const auto* d = desk_.data();
  const auto* c = d != nullptr ? resoniq::findClip(*d, lane.clipId()).second : nullptr;
  if (c == nullptr) return;
  const auto clip = lane.clipId(), take = lane.takeId();
  const juce::Component::SafePointer<TakeLane> safe(&lane);
  std::vector<ContextMenu::Item> items;
  items.push_back({"Choose", std::nullopt, help::Key::trackTakeChoose, [safe] {
                     if (safe != nullptr) safe->chooseAll();
                   }});
  if (lane.loopIsOver())
    items.push_back({"Choose in loop", std::nullopt, help::Key::trackTakeLoop, [safe] {
                       if (safe != nullptr) safe->chooseInLoop();
                     }});
  for (const auto& t : c->takes)
    if (t.id == take && t.rig.isObject())
      items.push_back({"Use this rig", std::nullopt, help::Key::trackUseRig, [this, rig = t.rig] { takeUpRig(rig); }});
  items.push_back({"Delete take", std::nullopt, help::Key::trackTakeDelete, [this, clip, take] {
                     desk_.edit("Delete take", [&](resoniq::SessionData& s) { return removeTakeOfPieces(s, clip, take); });
                   }});
  open(std::move(items), lane, at);
}

void Deck::openAddMenu() {
  using resoniq::TrackKind;
  open({{"Guitar", std::nullopt, help::Key::trackAddGuitar, [this] { addTrack(TrackKind::guitar); }},
        {"Audio", std::nullopt, help::Key::trackAddAudio, [this] { addTrack(TrackKind::audio); }},
        {"Bus", std::nullopt, help::Key::trackAddBus, [this] { addTrack(TrackKind::bus); }},
        {juce::String::fromUTF8("Import\xe2\x80\xa6"), std::nullopt, help::Key::trackImport, [this] {
           if (onImport) onImport({});
         }}},
       *add_, {0, -150});
}

juce::String Deck::addTrack(resoniq::TrackKind kind) {
  juce::String id;
  desk_.edit("New track", [&](resoniq::SessionData& d) {
    const char* names[]{"Guitar", "Audio", "Bus"};
    const juce::String name = names[static_cast<int>(kind)];
    int same = 0;
    for (const auto& t : d.tracks) same += t.kind == kind;
    id = resoniq::addTrack(d, kind, same > 0 ? name + " " + juce::String(same + 1) : name);
    return id.isNotEmpty();
  });
  return id;
}

}  // namespace t3k::ui::track
