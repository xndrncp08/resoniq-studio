#include "ChainView.h"

#include <algorithm>
#include <cmath>

#include "Cable.h"
#include "GalleryGeometry.h"
#include "core/Equipment.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "views/rig/GearRun.h"
#include "widgets/Popover.h"

namespace t3k::ui {

namespace {
template <typename T>
void arrayMove(std::vector<T>& v, int from, int to) {
  if (from == to || from < 0 || to < 0 || from >= static_cast<int>(v.size()) ||
      to >= static_cast<int>(v.size()))
    return;
  T item = std::move(v[static_cast<size_t>(from)]);
  v.erase(v.begin() + from);
  v.insert(v.begin() + to, std::move(item));
}

constexpr int kRailPad = 16;  // the pan rail's left margin
// A drag this near the bench's edge scrolls it, at most this far a repeat.
constexpr int kScrollEdge = 44, kScrollSpeed = 14, kScrollRepeatMs = 16;

std::vector<std::string> idsOf(const std::vector<ChainItem>& items) {
  std::vector<std::string> ids;
  ids.reserve(items.size());
  for (const auto& item : items) ids.push_back(item.blockId);
  return ids;
}
}  // namespace

// The tile travelling with the pointer: a snapshot of the tile at the drag
// ghost opacity, on the overlay layer so it rides above both lanes. Taken at
// the display's own pixels, so it stays as sharp as the tile was.
class ChainView::Ghost : public juce::Component {
public:
  explicit Ghost(juce::Component& tile) {
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(tile.getScreenBounds());
    const double density = display != nullptr ? display->scale : 1.0;
    image_ = tile.createComponentSnapshot(tile.getLocalBounds(), true,
                                          static_cast<float>(density) * juce::Component::getApproximateScaleFactorForComponent(&tile));
    setInterceptsMouseClicks(false, false);
    setAlpha(gallery::kDragGhostOpacity);
    setSize(tile.getWidth(), tile.getHeight());
  }
  void paint(juce::Graphics& g) override { g.drawImage(image_, getLocalBounds().toFloat()); }

private:
  juce::Image image_;
};

// Gear in the hand: a pedal as it will stand, or a group's run of blocks.
class CarriedGear : public juce::Component {
public:
  CarriedGear(std::vector<ChainItem> gear, int tile) : gear_(std::move(gear)) {
    setInterceptsMouseClicks(false, false);
    const int count = static_cast<int>(gear_.size());
    setSize(juce::jlimit(1, 3, count) * tile, tile - gallery::kFoot);
  }
  void paint(juce::Graphics& g) override {
    if (gear_.empty()) gallery::drawSocket(g, getLocalBounds().toFloat().withSizeKeepingCentre(48.0f, 48.0f), true);
    gear_run::draw(g, gear_, getLocalBounds().toFloat().reduced(6.0f, 0), true);
  }

private:
  const std::vector<ChainItem> gear_;
};

// What the scroller holds: the ledges, the lanes on them, and the cables that
// meet at the branch and merge points, drawn with the same lines as the lanes'
// own. On a single row (mono) the rows coincide and a point is a straight
// rail.
class ChainView::Column : public juce::Component {
public:
  std::array<const Junction*, 2> points{};
  float topRow = 0, bottomRow = 0;  // the rows' centre y
  struct Ledge {
    int left, right, foot;  // foot: the lip's lower edge
    bool operator==(const Ledge&) const = default;
  };
  std::vector<Ledge> ledges;
  bool split = false;   // the chains part by frequency
  int promptAbove = 0;  // the top of the sockets of a rig with nothing in it, else 0
  juce::Rectangle<int> marked;  // the marked run's tiles
  std::function<void()> onBare;  // a click on the bench itself

  void mouseUp(const juce::MouseEvent& e) override {
    if (e.mouseWasClicked() && onBare) onBare();
  }

  explicit Column(MeterStore& meters) : meters_(meters) {}

  // The signals of the shared lane and of the two chains at a point.
  void setSignals(size_t point, const std::array<juce::String, 3>& ids) {
    for (size_t i = 0; i < ids.size(); ++i) {
      auto& [id, signal] = signals_[point][i];
      if (signal != nullptr && id == ids[i]) continue;
      id = ids[i];
      signal = std::make_unique<EnergyGlow>(meters_, id);
      signal->onChange = [this, point] {
        if (const auto* p = points[point]; p != nullptr && p->x)
          repaint(juce::Rectangle<int>(*p->x, 0, 0, getHeight()).expanded(gallery::kJunctionGap, 0));
      };
    }
  }

  // The chains' cables turn from their rows into the shared one.
  void paint(juce::Graphics& g) override {
    constexpr float kTall = gallery::kLip / gallery::kLipShare;
    for (const auto& ledge : ledges) {
      const auto board = juce::Rectangle<float>::leftTopRightBottom(
          static_cast<float>(ledge.left), static_cast<float>(ledge.foot) - kTall, static_cast<float>(ledge.right), static_cast<float>(ledge.foot));
      // Its shadow on the wall below.
      const auto under = board.withY(board.getBottom()).withHeight(26.0f);
      g.setGradientFill(juce::ColourGradient::vertical(theme::kBlack.withAlpha(0.7f), under.getY(), theme::kBlack.withAlpha(0.0f), under.getBottom()));
      g.fillRect(under);
      equipment::tile(g, "ledge", board, kTall);
    }
    if (!marked.isEmpty()) {
      // A bracket under the ledge, from the first block to the last.
      const auto under = marked.toFloat().withTop(static_cast<float>(marked.getBottom())).withHeight(6.0f).reduced(8.0f, 0);
      juce::Path bracket;
      bracket.startNewSubPath(under.getTopLeft());
      bracket.lineTo(under.getBottomLeft());
      bracket.lineTo(under.getBottomRight());
      bracket.lineTo(under.getTopRight());
      g.setColour(theme::kWhite);
      g.strokePath(bracket, juce::PathStrokeType(1.5f));
    }
    if (promptAbove > 0) {
      const auto prompt = juce::Rectangle<int>(0, promptAbove - 74, getWidth(), 56);
      paint::text(g, "Nothing plugged in yet", prompt.withHeight(30), Fonts::panel(19.0f), theme::kWhite, juce::Justification::centred);
      paint::text(g, "Pick a socket to add a tone or a pedal, or drop a NAM or IR file on one.", prompt.withTrimmedTop(34), Fonts::sans(13.0f), theme::kGray,
                  juce::Justification::centred);
    }
    const float middle = (topRow + bottomRow) / 2;
    for (size_t p = 0; p < points.size(); ++p) {
      const auto* point = points[p];
      if (point == nullptr || !point->x || signals_[p][0].second == nullptr) continue;
      const auto x = static_cast<float>(*point->x), shared = static_cast<float>(point->sharedEdge);
      const auto turn = [&](int edge, float row, const EnergyGlow& signal) {
        const float r = std::min(18.0f, std::abs(row - middle));
        const float out = static_cast<float>(edge) > x ? 1.0f : -1.0f, down = row > middle ? 1.0f : -1.0f;
        juce::Path path;
        path.startNewSubPath(static_cast<float>(edge), row);
        path.lineTo(x + out * r, row);
        path.quadraticTo(x, row, x, row - down * r);
        path.lineTo(x, middle);
        gallery::drawCable(g, path, signal.glow());
      };
      turn(point->leftEdge, topRow, *signals_[p][1].second);
      turn(point->rightEdge, bottomRow, *signals_[p][2].second);
      juce::Path path;
      path.startNewSubPath(shared, middle);
      path.lineTo(x, middle);
      gallery::drawCable(g, path, signals_[p][0].second->glow());
      if (p == 0 && split)
        for (const bool low : {true, false})
          paint::text(g, low ? "LOW" : "HIGH", juce::Rectangle<float>(x - 74.0f, (low ? topRow : bottomRow) - 10.0f, 60.0f, 20.0f).toNearestInt(),
                      Fonts::panel(10.0f), theme::kMuted, juce::Justification::centredRight);
      g.setColour(theme::kTitanium);
      g.fillEllipse(juce::Rectangle<float>(11, 11).withCentre({x, middle}));
      g.setColour(theme::kBlack);
      g.fillEllipse(juce::Rectangle<float>(4, 4).withCentre({x, middle}));
    }
  }

private:
  MeterStore& meters_;
  std::array<std::array<std::pair<juce::String, std::unique_ptr<EnergyGlow>>, 3>, 2> signals_;
};

ChainView::ChainView(Services& services)
    : services_(services),
      rail_(services),
      scroller_(std::make_unique<DragScroller>(DragScroller::Axis::both)),
      column_(std::make_unique<Column>(services.meters)),
      split_(services.chain) {
  a11y::makeGroup(*this, "Signal chain");
  setOpaque(true);
  scroller_->setViewedComponent(column_.get(), false);
  scroller_->setFocusMargin(gallery::kBenchEnd);
  scroller_->onScroll = [this] {
    saveScroll();
    placeRail();
  };
  addAndMakeVisible(*scroller_);
  addChildComponent(rail_);

  for (const auto side : kChainSides) {
    auto& l = *(laneViews_[static_cast<size_t>(side)] = std::make_unique<GalleryLane>(services_, side));
    column_->addChildComponent(l);
    l.onOpen = [this](const std::string& id) {
      mark({}, {});
      if (onOpenBlock) onOpenBlock(id);
    };
    l.onSwap = [this, side](const std::string& id) { if (onSelectTone) onSelectTone(side, id); };
    l.onAdd = [this, side](const std::string& id) { if (onSelectTone) onSelectTone(side, id); };
    l.onPaste = [this, side](int index) { services_.chain.pasteBlock(side, index); };
    l.onSetBranch = [this, side](const std::string& after) {
      const bool keyboard = routingFocused();
      if (services_.chain.setBranch(side, after) && keyboard) focusRouting(branchPoint_, {});
    };
    l.onSetMerge = [this, side](const std::string& after) {
      const bool keyboard = routingFocused();
      if (services_.chain.setMerge(side, after) && keyboard) focusRouting(mergePoint_, {});
    };
  }
  // A removed routing leaves the focus on the dot of the gap it was at: the
  // one after the block that was last ahead of the point.
  const auto lastTone = [this](ChainSide side) {
    const auto& items = native_.of(side);
    const auto at = std::find_if(items.rbegin(), items.rend(), [](const ChainItem& i) { return i.isTone(); });
    return at == items.rend() ? std::string() : at->blockId;
  };
  branchPoint_.dot = GalleryLane::makeJunction(services_, help::Key::branchJunction, "Remove branch", [this, lastTone] {
    const bool keyboard = routingFocused();
    const std::vector<std::string> ahead{lastTone(ChainSide::head)};
    if (services_.chain.clearBranch() && keyboard) focusRouting(branchPoint_, ahead);
  });
  mergePoint_.dot = GalleryLane::makeJunction(services_, help::Key::mergeJunction, "Remove merge", [this, lastTone] {
    const bool keyboard = routingFocused();
    const std::vector<std::string> ahead{lastTone(ChainSide::left), lastTone(ChainSide::right)};
    if (services_.chain.clearMerge() && keyboard) focusRouting(mergePoint_, ahead);
  });
  column_->addChildComponent(*branchPoint_.dot);
  column_->addChildComponent(*mergePoint_.dot);
  column_->addChildComponent(split_);
  column_->points = {&branchPoint_, &mergePoint_};
  column_->addChildComponent(saveRun_);
  column_->onBare = [this] { mark({}, {}); };
  saveRun_.setTitle("Save group");
  saveRun_.onClick = [this] { openGroupDeck(); };
  // Tab walks the column in signal order.
  int order = 0;
  for (juce::Component* c : std::initializer_list<juce::Component*>{
           &lane(ChainSide::head), branchPoint_.dot.get(), &split_, &lane(ChainSide::left), &lane(ChainSide::right),
           mergePoint_.dot.get(), &lane(ChainSide::tail), &saveRun_})
    c->setExplicitFocusOrder(++order);

  services_.chain.addListener(this);
  syncFromNative();
}

ChainView::~ChainView() { services_.chain.removeListener(this); }

// State
void ChainView::chainChanged(const ChainState&) { syncFromNative(); }

// Resync the optimistic lanes only when native reports new state and no
// drag is in flight.
void ChainView::syncFromNative() {
  const auto& state = services_.chain.state();
  for (const auto side : kChainSides) native_.of(side) = state.lane(side);
  if (rail_.isVisible() != stereo()) {
    // The rail takes (or frees) its column, so the scroller has to move too.
    rail_.setVisible(stereo());
    resized();
  }
  // The chains reach the output as one mono signal: a mono rig, or a merge
  // an amp follows. Any other merge keeps the pans: they place the chains
  // on the bus the shared blocks process.
  const bool mergedMono = state.stereoEnabled && state.stereoOutput && state.merge && state.merge->mono;
  rail_.setMonoSum(state.stereoEnabled && (!state.stereoOutput || mergedMono), mergedMono);
  if (!dragging_) {
    lanes_ = native_;
    applyLanes();
  }
}

void ChainView::applyLanes() {
  const auto& state = services_.chain.state();
  fitTile();
  // Reparenting a tile across lanes clears JUCE focus, including when a
  // keyboard move is committed or cancelled. Restore the same block.
  std::string focusedId;
  if (auto* focused = dynamic_cast<GalleryTile*>(juce::Component::getCurrentlyFocusedComponent()))
    if (isParentOf(focused)) focusedId = focused->blockId();
  // A block that changed lanes keeps its tile. Mid-drag this is what keeps
  // the gesture alive: the tile under the pointer is the component JUCE
  // delivers the drag to, and rebuilding the lane it left would destroy it
  // (the pointer's events would then go nowhere, the ghost stuck where it
  // crossed). Off-drag it just saves rebuilding a tile the resync moved.
  for (const auto to : kChainSides)
    for (const auto from : kChainSides) {
      if (from == to) continue;
      for (const auto& item : lanes_.of(to))
        if (lane(from).tileFor(item.blockId) != nullptr && lane(to).tileFor(item.blockId) == nullptr)
          lane(to).adoptTile(lane(from).releaseTile(item.blockId));
    }
  for (const auto side : kChainSides) {
    lane(side).setItems(lanes_.of(side), tile_);
    lane(side).setVisible(live(side));
    lane(side).setCanPaste(state.canPasteBlock);
  }
  applyRouting(!dragging_);
  describeTiles();
  setSelected(selected_);
  layoutColumn();
  if (!focusedId.empty())
    if (const auto side = lanes_.sideOf(focusedId))
      if (auto* moved = lane(*side).tileFor(focusedId))
        if (moved->isShowing() && !moved->hasKeyboardFocus(false)) moved->grabKeyboardFocus();
}

std::optional<ChainSide> ChainView::laneBefore(ChainSide side, ChainSide home) const {
  if (side == ChainSide::tail) return home;
  if (isChain(side) && live(ChainSide::head)) return ChainSide::head;
  return std::nullopt;
}

std::optional<ChainSide> ChainView::laneAfter(ChainSide side, ChainSide home) const {
  if (side == ChainSide::head) return home;
  if (isChain(side) && live(ChainSide::tail)) return ChainSide::tail;
  return std::nullopt;
}

// Routing is made and removed in stereo mode, and there is one branch and
// one merge: a chain's gaps offer what the rig does not have yet, and a
// routing that is set shows the dot that removes it.
void ChainView::applyRouting(bool interactive) {
  const bool on = stereo() && interactive;
  const bool branched = live(ChainSide::head), merged = live(ChainSide::tail);
  for (const auto side : kChainSides) lane(side).setRouting(stereo(), on && !branched, on && !merged);
  branchPoint_.dot->setVisible(on && branched);
  const auto& branch = services_.chain.state().branch;
  split_.setVisible(stereo() && branched);
  split_.setBranch(branch);
  column_->split = stereo() && branch && branch->split;
  mergePoint_.dot->setVisible(on && merged);
}

bool ChainView::routingFocused() const {
  return branchPoint_.dot->hasKeyboardFocus(false) || mergePoint_.dot->hasKeyboardFocus(false) ||
         std::any_of(laneViews_.begin(), laneViews_.end(), [](const auto& l) { return l->gapFocused(); });
}

// A routing edit made from the keyboard keeps the focus on the routing
// controls: the point's own dot once it is set; once it is removed, the
// chain dot after one of `ahead`, else the first there is.
void ChainView::focusRouting(const Junction& point, const std::vector<std::string>& ahead) {
  if (point.dot->isShowing()) return point.dot->grabKeyboardFocus();
  for (const auto& id : ahead)
    if (!id.empty())
      for (const auto side : {ChainSide::left, ChainSide::right})
        if (lane(side).focusGap(id)) return;
  if (!lane(ChainSide::left).focusGap({}) && !lane(ChainSide::right).focusGap({})) a11y::focusFirst(*this);
}

void ChainView::focusTile(const std::string& blockId) {
  GalleryTile* tile = nullptr;
  if (const auto side = lanes_.sideOf(blockId)) tile = lane(*side).tileFor(blockId);
  if (tile != nullptr && tile->isShowing()) tile->grabKeyboardFocus();
  else a11y::focusFirst(*this);
}

// What a screen reader reads after a tile's name, on every visit: its lane
// (the lane group's own title), position and state, then the keys. The move
// keys are spoken when a move starts ("Moving ...").
void ChainView::describeTiles() {
  for (const auto side : kChainSides) {
    if (!live(side)) continue;
    const auto& items = lanes_.of(side);
    for (size_t i = 0; i < items.size(); ++i) {
      const auto& item = items[i];
      auto* tile = lane(side).tileFor(item.blockId);
      if (tile == nullptr) continue;
      juce::String text = lane(side).getTitle() + ", position " + juce::String(static_cast<int>(i) + 1) + " of " +
                          juce::String(static_cast<int>(items.size()));
      if (item.isTone()) {
        text << (item.params.enabled ? ", enabled" : ", bypassed")
             << (item.loadFailed ? ", load failed" : item.switchedOff() ? ", switched off by the engine" : item.modelLoading || !item.loaded ? ", loading" : ", loaded");
      } else {
        text << ", free slot";
      }
      tile->setDescription(text + ". Enter opens, Space moves, Shift with left or right marks a run, Shift+F10 for more.");
    }
  }
}

std::optional<ChainSide> ChainView::Lanes::sideOf(const std::string& id) const {
  for (const auto side : kChainSides)
    if (find(side, id) != nullptr) return side;
  return std::nullopt;
}

const ChainItem* ChainView::Lanes::find(ChainSide side, const std::string& id) const {
  const auto& lane = of(side);
  const auto at = std::find_if(lane.begin(), lane.end(), [&](const ChainItem& i) { return i.blockId == id; });
  return at == lane.end() ? nullptr : &*at;
}

void ChainView::setSelected(const std::string& blockId) {
  selected_ = blockId;
  for (const auto side : kChainSides)
    for (const auto& item : lane(side).items())
      if (auto* tile = dynamic_cast<ToneTile*>(lane(side).tileFor(item.blockId))) tile->setSelected(item.blockId == blockId);
}

// Layout
void ChainView::resized() {
  auto area = getLocalBounds();
  if (stereo()) area.removeFromLeft(kRailPad + StereoPanRail::kWidth);
  scroller_->setBounds(area);
  if (dragging_) return layoutColumn();
  const int before = tile_;
  fitTile();
  if (tile_ != before)
    for (const auto side : kChainSides) lane(side).setTileSize(tile_);
  layoutColumn();
}

void ChainView::fitTile() {
  if (dragging_ && tile_ > 0) return;
  // Each lane in tile widths, and what its gaps take.
  struct Run {
    float slots = 0;
    int gaps = 0;
  };
  const auto run = [this](ChainSide side) {
    Run r;
    if (!live(side)) return r;
    for (const auto& item : lanes_.of(side)) r.slots += item.isInsert ? gallery::kSpotShare : 1.0f;
    r.gaps = std::max(0, static_cast<int>(lanes_.of(side).size()) - 1);
    return r;
  };
  const auto head = run(ChainSide::head), left = run(ChainSide::left), right = run(ChainSide::right), tail = run(ChainSide::tail);
  const auto& chains = left.slots >= right.slots ? left : right;
  const int gaps = head.gaps + chains.gaps + tail.gaps;
  const int junctions = (live(ChainSide::head) ? 1 : 0) + (live(ChainSide::tail) ? 1 : 0);
  tile_ = gallery::tileFor({scroller_->getWidth(), scroller_->getHeight()}, stereo() ? 2 : 1, head.slots + chains.slots + tail.slots,
                           2 * gallery::kBenchEnd + gaps * gallery::kTileGap + junctions * gallery::kJunctionGap);
}

// The pan rail stays at the left while the bench scrolls sideways, and goes
// with its two lanes when it scrolls up and down.
void ChainView::placeRail() {
  if (!stereo()) return;
  const int height = 2 * tile_ + gallery::kLaneGap;
  const int top = juce::roundToInt(column_->topRow - static_cast<float>(tile_) / 2);
  rail_.setBounds(kRailPad, top - scroller_->getViewPositionY(), StereoPanRail::kWidth, height);
}

// The lanes left to right in signal order: head, chains, tail. The chains
// are the rows (one in mono, two in stereo); a shared lane sits on the
// middle line between them. A branch or merge point is the junction gap
// between a shared lane and the chains, where their rails meet.
void ChainView::layoutColumn() {
  const int tile = tile_;
  const int gap = gallery::kTileGap;
  const int junction = gallery::kJunctionGap;
  const bool twoRows = stereo();
  const bool branched = live(ChainSide::head), merged = live(ChainSide::tail);
  const int lanesHeight = twoRows ? tile * 2 + gallery::kLaneGap : tile;
  const int height = std::max(scroller_->getHeight(), lanesHeight + 2 * gallery::kBenchPad);
  // A little under the middle: the gear stands low in its tile and the wall
  // is above it.
  const int top = juce::jmin((height - lanesHeight) * 3 / 5, height - lanesHeight - gallery::kBenchPad);
  const int bottom = top + lanesHeight - tile;
  const int middle = (top + bottom) / 2;

  auto& head = lane(ChainSide::head);
  auto& left = lane(ChainSide::left);
  auto& right = lane(ChainSide::right);
  auto& tail = lane(ChainSide::tail);
  column_->topRow = top + tile / 2.0f;
  column_->bottomRow = bottom + tile / 2.0f;
  const auto place = [&](Junction& point, int x, int sharedEdge, int leftEdge, int rightEdge) {
    point.x = x;
    point.sharedEdge = sharedEdge;
    point.leftEdge = leftEdge;
    point.rightEdge = rightEdge;
    point.dot->setBounds(x - gap / 2, middle, gap, tile);
  };

  // Each lane's rail runs on to the edge a branch or merge point meets.
  head.setRailEnds(false, branched);
  left.setRailEnds(branched, merged);
  right.setRailEnds(branched, merged);
  tail.setRailEnds(merged, false);

  // Each cable is lit by the signal it carries, across the lanes too.
  const auto input = MeterStore::mainId(/*input=*/true);
  head.setLead(input);
  const auto chainsLead = branched ? head.endMeter() : input;
  left.setLead(chainsLead);
  right.setLead(chainsLead);
  tail.setLead(left.endMeter());
  column_->setSignals(0, {chainsLead, chainsLead, chainsLead});
  column_->setSignals(1, {left.endMeter(), left.endMeter(), right.endMeter()});

  int x = gallery::kBenchEnd;
  branchPoint_.x.reset();
  if (branched) {
    head.setTopLeftPosition(x, middle);
    x += head.getWidth();
    place(branchPoint_, x + junction / 2, x, x + junction, x + junction);
    split_.setTopLeftPosition(x + (junction - SplitKey::kWidth) / 2, middle + tile / 2 + 13);
    x += junction;
  }
  left.setTopLeftPosition(x, top);
  right.setTopLeftPosition(x, bottom);
  const int leftEnd = x + left.getWidth();
  const int rightEnd = twoRows ? x + right.getWidth() : leftEnd;
  x = std::max(leftEnd, rightEnd);
  mergePoint_.x.reset();
  if (merged) {
    place(mergePoint_, x + junction / 2, x + junction, leftEnd, rightEnd);
    x += junction;
    tail.setTopLeftPosition(x, middle);
    x += tail.getWidth();
  }

  column_->setSize(std::max(scroller_->getWidth(), x + gallery::kBenchEnd), height);

  // A ledge under each lane, from one end of the bench to the other; a
  // shared lane's stops where its cable parts.
  const int width = column_->getWidth();
  const int from = branchPoint_.x.value_or(0), to = mergePoint_.x.value_or(width);
  auto& ledges = column_->ledges;
  ledges.clear();
  if (branched) ledges.push_back({0, from - gap / 2, middle + tile});
  ledges.push_back({branched ? from + gap / 2 : 0, merged ? to - gap / 2 : width, top + tile});
  if (twoRows) ledges.push_back({branched ? from + gap / 2 : 0, merged ? to - gap / 2 : width, bottom + tile});
  if (merged) ledges.push_back({to + gap / 2, width, middle + tile});
  const auto isEmpty = [this](ChainSide side) {
    return !live(side) || std::none_of(lanes_.of(side).begin(), lanes_.of(side).end(), [](const ChainItem& item) { return item.isTone(); });
  };
  const int sockets = top + (tile - juce::roundToInt(gallery::socketSize(tile))) / 2;
  column_->promptAbove = std::all_of(std::begin(kChainSides), std::end(kChainSides), isEmpty) && sockets > 74 ? sockets : 0;
  column_->repaint();
  placeRail();
  placeRun();

  // Restore the persisted offset once the scroller has its size (an offset
  // past the end, the chain shrank, clamps on assignment).
  if (restorePending_ && scroller_->getWidth() > 0 && !lanes_.of(ChainSide::left).empty()) {
    restorePending_ = false;
    const int saved = services_.prefs.session[UiPrefs::kChainScroll].getIntValue();
    if (saved > 0) scroller_->setViewPosition(saved, 0);
  }
}

// Marking a run to save as a group
std::optional<ChainView::Run> ChainView::markedRun() const {
  const auto side = lanes_.sideOf(runFrom_);
  if (runFrom_.empty() || !side || lanes_.sideOf(runTo_) != side) return std::nullopt;
  const auto ids = idsOf(lanes_.of(*side));
  const auto at = [&](const std::string& id) { return static_cast<int>(std::find(ids.begin(), ids.end(), id) - ids.begin()); };
  return Run{*side, std::min(at(runFrom_), at(runTo_)), std::max(at(runFrom_), at(runTo_))};
}

void ChainView::mark(const std::string& from, const std::string& to) {
  if (from == runFrom_ && to == runTo_) return;
  runFrom_ = from;
  runTo_ = to;
  placeRun();
  if (const auto run = markedRun()) {
    const auto& items = lanes_.of(run->side);
    const auto count = std::count_if(items.begin() + run->first, items.begin() + run->last + 1, [](const ChainItem& i) { return i.isTone(); });
    help::announce(juce::String(static_cast<int>(count)) + (count == 1 ? " block marked" : " blocks marked"));
  }
}

void ChainView::placeRun() {
  const auto run = dragging_ ? std::nullopt : markedRun();
  if (!run && !dragging_) runFrom_ = runTo_ = {};
  juce::Rectangle<int> marked;
  if (run) {
    auto& l = lane(run->side);
    marked = juce::Rectangle<int>::leftTopRightBottom(l.getX() + l.slotSpan(run->first).getStart(), l.getY(),
                                                      l.getX() + l.slotSpan(run->last).getEnd(), l.getBottom());
    const int height = 22, width = saveRun_.widthFor();
    saveRun_.setBounds(marked.getCentreX() - width / 2, juce::jmin(marked.getBottom() + 10, column_->getHeight() - height), width, height);
  }
  saveRun_.setVisible(run.has_value());
  if (std::exchange(column_->marked, marked) != marked) column_->repaint();
}

void ChainView::tileExtend(GalleryTile& tile) {
  const auto& id = tile.blockId();
  const auto side = lanes_.sideOf(id);
  if (dragging_ || !side || lanes_.find(*side, id)->isInsert) return;
  // From where the marking began, else from the block the inspector is on.
  const auto& from = !runFrom_.empty() ? runFrom_ : selected_;
  mark(lanes_.sideOf(from) == side ? from : id, id);
}

void ChainView::tileSaveGroup(GalleryTile& tile) {
  const auto side = lanes_.sideOf(tile.blockId());
  const auto run = markedRun();
  const int at = side ? lane(*side).indexOf(tile.blockId()) : -1;
  if (!run || run->side != side || at < run->first || at > run->last) mark(tile.blockId(), tile.blockId());
  // Once the menu that asked has gone.
  juce::MessageManager::callAsync([self = juce::Component::SafePointer<ChainView>(this)] {
    if (self != nullptr) self->openGroupDeck();
  });
}

void ChainView::openGroupDeck() {
  const auto run = markedRun();
  if (!run) return;
  std::vector<const ChainItem*> blocks;
  for (int i = run->first; i <= run->last; ++i)
    if (const auto& item = lanes_.of(run->side)[static_cast<size_t>(i)]; item.isTone()) blocks.push_back(&item);
  const auto title = [this](const ChainItem* item) { return services_.identity.shown(*item).tone.title; };
  const auto name = blocks.size() == 1 ? title(blocks.front()) : title(blocks.front()) + " to " + title(blocks.back());
  scroller_->reveal(saveRun_, gallery::kBenchEnd);
  deck_ = std::make_unique<GroupDeck>(services_, name, blocks.front()->blockId, blocks.back()->blockId);
  deck_->onSaved = [this] { mark({}, {}); };
  auto* window = getTopLevelComponent();
  const bool right = window->getLocalPoint(&saveRun_, juce::Point<int>()).x + GroupDeck::kWidth > window->getWidth();
  deck_->open(saveRun_, right ? Popover::Align::right : Popover::Align::left, 6);
  deck_->focusName();
}

void ChainView::saveScroll() {
  if (restorePending_) return;  // layout clamps before the restore, not the user
  services_.prefs.session[UiPrefs::kChainScroll] = juce::String(scroller_->getViewPositionX());
}

void ChainView::returnToGallery() {
  services_.prefs.session.erase(UiPrefs::kChainScroll);
  scroller_->setViewPosition(0, 0);
}

// The wall: cloth in a pool of warm light.
void ChainView::paint(juce::Graphics& g) {
  const auto box = getLocalBounds().toFloat();
  g.fillAll(theme::kBlack);
  equipment::tile(g, "wall", box, 288.0f);
  juce::ColourGradient light(theme::kBlack.withAlpha(0.30f), box.getCentreX(), box.getHeight() * 0.36f, theme::kBlack.withAlpha(0.86f),
                             box.getCentreX() + std::max(box.getWidth(), box.getHeight()) * 0.62f, box.getHeight() * 0.36f, true);
  g.setGradientFill(light);
  g.fillRect(box);
}

// Sorting: pointer + keyboard
void ChainView::beginSort(GalleryTile& tile, bool pointer) {
  dragging_ = true;
  keyboardSort_ = !pointer;
  activeId_ = tile.blockId();
  originSide_ = native_.sideOf(activeId_).value_or(ChainSide::left);
  lanes_ = native_;
  duplicating_ = false;
  applyRouting(false);
}

void ChainView::tileDragStart(GalleryTile& tile, const juce::MouseEvent& e) {
  if (dragging_) finishSort();
  beginSort(tile, /*pointer=*/true);

  // The tile itself travels with the pointer; a hidden placeholder holds its
  // slot, which reveals the ghost rail behind it.
  auto* host = findParentComponentOfClass<OverlayHost>();
  if (host != nullptr) {
    auto& overlay = host->overlayLayer();
    ghost_ = std::make_unique<Ghost>(tile);
    const auto tileInOverlay = overlay.getLocalArea(&tile, tile.getLocalBounds());
    grabOffset_ = overlay.getLocalPoint(e.eventComponent, e.getPosition()) - tileInOverlay.getPosition();
    ghost_->setTopLeftPosition(tileInOverlay.getPosition());
    overlay.addAndMakeVisible(*ghost_);
  }
  beginDragAutoRepeat(kScrollRepeatMs);
  markActive();
  if (tile.isShowing()) tile.grabKeyboardFocus();  // Escape cancels
  if (e.mods.isAltDown()) setDuplicateStandIn(true);
}

void ChainView::markActive() {
  const auto side = lanes_.sideOf(activeId_);
  if (!side) return;
  if (keyboardSort_) {
    if (auto* tile = lane(*side).tileFor(activeId_)) {
      tile->setTravelling(true);
      if (tile->isShowing()) tile->grabKeyboardFocus();
    }
  } else {
    lane(*side).setPlaceholder(activeId_);
  }
}

// Insert (or remove) the ⌥-duplicate stand-in: an inert copy of the dragged
// block pinned at its home slot. With the home slot visibly occupied the
// same gesture reads as pulling a *copy* out. Rebuilt from native state so
// toggling ⌥ mid-drag also undoes any optimistic cross-lane reflow.
void ChainView::setDuplicateStandIn(bool on) {
  const auto* item = native_.find(originSide_, activeId_);
  if (item == nullptr || item->isInsert) return;  // inserts have nothing to duplicate
  duplicating_ = on;
  lanes_ = native_;
  if (on) {
    auto& home = lanes_.of(originSide_);
    const int index = static_cast<int>(std::find_if(home.begin(), home.end(), [&](const ChainItem& i) {
                                         return i.blockId == activeId_;
                                       }) - home.begin());
    ChainItem standIn = *item;
    standIn.blockId = kStandInId;
    home.insert(home.begin() + index, standIn);
  }
  applyLanes();
  markActive();
}

// Move the active item to `index` in `side` (same-lane sort, or the live
// cross-lane reflow: the target lane parts to make room). On an unrouted
// rig empty slots are lane anchors and never change lanes; on a routed rig
// an empty slot is carried across like a block (that is how room is made in
// a lane that ends on a block at a branch or merge point).
void ChainView::moveActiveTo(ChainSide side, int index) {
  const auto from = lanes_.sideOf(activeId_);
  if (!from) return;
  auto& source = lanes_.of(*from);
  const int oldIndex = static_cast<int>(std::find_if(source.begin(), source.end(), [&](const ChainItem& i) {
                                          return i.blockId == activeId_;
                                        }) - source.begin());
  if (*from == side) {
    const int clamped = juce::jlimit(0, static_cast<int>(source.size()) - 1, index);
    if (clamped == oldIndex) return;
    arrayMove(source, oldIndex, clamped);
  } else {
    const bool routed = live(ChainSide::head) || live(ChainSide::tail);
    if (!live(side) || (source[static_cast<size_t>(oldIndex)].isInsert && !routed)) return;
    ChainItem item = source[static_cast<size_t>(oldIndex)];
    source.erase(source.begin() + oldIndex);
    auto& target = lanes_.of(side);
    const int clamped = juce::jlimit(0, static_cast<int>(target.size()), index);
    target.insert(target.begin() + clamped, item);
    lane(*from).setPlaceholder({});
  }
  applyLanes();
  markActive();
}

void ChainView::tileDragMove(const juce::MouseEvent& e) {
  if (!dragging_ || ghost_ == nullptr) return;
  if (e.mods.isAltDown() != duplicating_) setDuplicateStandIn(e.mods.isAltDown());

  auto& overlay = *ghost_->getParentComponent();
  const auto pointer = overlay.getLocalPoint(e.eventComponent, e.getPosition());
  ghost_->setTopLeftPosition(pointer - grabOffset_);
  scrollUnder(pointer);

  // Target by the dragged tile's centre: ahead of the branch point it is
  // over the head, past the merge point over the tail, between them over
  // the chain whose band it is in. Then the slot under it, landing past the
  // hovered one once the centre has passed its centre.
  const auto centre = column_->getLocalPoint(&overlay, ghost_->getBounds().getCentre());
  const auto side = sideAt(centre);
  auto& target = lane(side);
  const int count = static_cast<int>(target.items().size());
  if (count == 0) {
    moveActiveTo(side, 0);  // a lane the drag itself emptied
    return;
  }
  const int localX = centre.x - target.getX();
  const int slot = target.slotAt(localX);
  const auto span = target.slotSpan(slot);
  const int middle = span.getStart() + span.getLength() / 2;
  const auto from = lanes_.sideOf(activeId_);
  if (from && *from == side) {
    // Its neighbours differ in width: until the hovered one's centre is
    // passed they stay put, or they would trade places under a still pointer.
    const int own = target.indexOf(activeId_);
    moveActiveTo(side, slot > own && localX < middle ? slot - 1 : slot < own && localX > middle ? slot + 1 : slot);
  } else {
    moveActiveTo(side, slot + (localX > middle ? 1 : 0));
  }
}

void ChainView::scrollUnder(juce::Point<int> overlayPos) {
  const auto at = scroller_->getLocalPoint(ghost_->getParentComponent(), overlayPos);
  if (scroller_->getLocalBounds().contains(at)) scroller_->autoScroll(at.x, at.y, kScrollEdge, kScrollSpeed);
}

ChainSide ChainView::sideAt(juce::Point<int> at) {
  if (branchPoint_.x && at.x < *branchPoint_.x) return ChainSide::head;
  if (mergePoint_.x && at.x >= *mergePoint_.x) return ChainSide::tail;
  const int seam = lane(ChainSide::left).getBottom() + gallery::kLaneGap / 2;
  return stereo() && at.y >= seam ? ChainSide::right : ChainSide::left;
}

// Carrying a pedal in. The engine puts it in a free slot, or parts two blocks
// for it, by the index alone, so the lanes are shown by the same rule.
ChainView::Spot ChainView::spotAt(juce::Point<int> at) {
  const auto side = sideAt(at);
  auto& target = lane(side);
  if (target.items().empty()) return {side, 0};
  const int x = at.x - target.getX(), slot = target.slotAt(x);
  const auto& hovered = target.items()[static_cast<size_t>(slot)];
  if (hovered.blockId == kCarriedId && spot_) return *spot_;
  const auto ids = idsOf(native_.of(side));
  const int index = static_cast<int>(std::find(ids.begin(), ids.end(), hovered.blockId) - ids.begin());
  const auto span = target.slotSpan(slot);
  return {side, hovered.isInsert || x < span.getStart() + span.getLength() / 2 ? index : index + 1};
}

void ChainView::carry(const std::vector<ChainItem>& gear, const juce::MouseEvent& e, bool over) {
  auto* host = findParentComponentOfClass<OverlayHost>();
  if (host == nullptr) return;
  auto& overlay = host->overlayLayer();
  ChainItem item = gear.empty() ? ChainItem{} : gear.front();
  item.isInsert = false;
  item.blockId = kCarriedId;
  if (activeId_ != kCarriedId) {
    if (dragging_) finishSort();
    dragging_ = true;
    activeId_ = kCarriedId;
    lanes_ = native_;
    applyRouting(false);
    if (gear.size() == 1) {
      auto image = std::make_unique<HardwareImage>();
      image->setBlock(item);
      image->setSize(tile_, tile_ - gallery::kFoot);
      ghost_ = std::move(image);
    } else {
      ghost_ = std::make_unique<CarriedGear>(gear, tile_);
    }
    overlay.addAndMakeVisible(*ghost_);
    beginDragAutoRepeat(kScrollRepeatMs);
  }
  const auto pointer = overlay.getLocalPoint(e.eventComponent, e.getPosition());
  ghost_->setCentrePosition(pointer);
  if (over) scrollUnder(pointer);

  const auto spot = over ? std::optional(spotAt(column_->getLocalPoint(&overlay, pointer))) : std::nullopt;
  if (spot == spot_) return;
  spot_ = spot;
  lanes_ = native_;
  if (spot) {
    auto& items = lanes_.of(spot->side);
    const auto at = items.begin() + std::min(spot->index, static_cast<int>(items.size()));
    if (at != items.end() && at->isInsert) *at = item;
    else items.insert(at, item);
  }
  for (auto& l : laneViews_) l->setPlaceholder({});
  applyLanes();
  markActive();
}

std::optional<ChainView::Spot> ChainView::letGo() {
  if (activeId_ != kCarriedId) return std::nullopt;
  const auto spot = spot_;
  finishSort();
  return spot;
}

void ChainView::tileDragEnd(const juce::MouseEvent&) {
  if (!dragging_) return;
  commitSort();
}

// Commit to native: ⌥-drop clones instead of moving; a lane change is one
// moveBlock (exact final index); a same-lane shuffle is one reorder. The
// chainChanged resync converges the optimistic state.
void ChainView::commitSort() {
  const auto side = lanes_.sideOf(activeId_);
  const std::string id = activeId_;
  const bool duplicating = duplicating_;
  const auto origin = originSide_;
  Lanes lanes = lanes_;
  finishSort();
  if (!side) return;

  const auto& items = lanes.of(*side);
  const int finalIndex = static_cast<int>(std::find_if(items.begin(), items.end(), [&](const ChainItem& i) {
                                            return i.blockId == id;
                                          }) - items.begin());
  if (finalIndex >= static_cast<int>(items.size())) return;

  if (duplicating && !items[static_cast<size_t>(finalIndex)].isInsert) {
    services_.chain.duplicateBlock(id, *side, finalIndex);
    return;
  }
  if (origin != *side) {
    services_.chain.moveBlockToChain(id, *side, finalIndex);
    return;
  }
  if (idsOf(native_.of(*side)) != idsOf(items)) services_.chain.reorderBlocks(idsOf(items));
}

void ChainView::finishSort() {
  dragging_ = false;
  keyboardSort_ = false;
  duplicating_ = false;
  spot_.reset();
  ghost_.reset();
  for (const auto side : kChainSides) {
    lane(side).setPlaceholder({});
    // The tile follows the item across lanes, so look for it in each.
    if (auto* tile = lane(side).tileFor(activeId_)) tile->setTravelling(false);
  }
  activeId_.clear();
  lanes_ = native_;
  applyLanes();
}

// Keyboard sorting: Space on a focused tile picks it up (Enter opens),
// arrows snap it one slot per press, Space/Enter drops, Escape cancels.
// Left and right step off a lane's end into the next lane in signal order;
// up and down cross between the chains, and leave a shared lane for the
// Left or the Right chain.
bool ChainView::tileKey(GalleryTile& tile, const juce::KeyPress& key) {
  const bool pick = key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey;
  if (dragging_ && key == juce::KeyPress::escapeKey) {
    finishSort();
    help::announce("Move cancelled");
    return true;
  }
  if (!dragging_) {
    if (const int step = key == juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier, 0)    ? -1
                         : key == juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0) ? 1
                                                                                                                 : 0;
        step != 0) {
      const auto from = markedRun() ? runFrom_ : tile.blockId();
      const auto side = lanes_.sideOf(from);
      if (!side || lanes_.find(*side, from)->isInsert) return true;
      const auto& items = lanes_.of(*side);
      for (int at = lane(*side).indexOf(markedRun() ? runTo_ : from) + step; juce::isPositiveAndBelow(at, static_cast<int>(items.size())); at += step)
        if (items[static_cast<size_t>(at)].isTone()) {
          mark(from, items[static_cast<size_t>(at)].blockId);
          break;
        }
      return true;
    }
    if (!pick) return false;
    beginSort(tile, /*pointer=*/false);
    markActive();
    help::announce("Moving " + tile.getTitle() + ". Use arrow keys to move, Space to drop, Escape to cancel.");
    return true;
  }
  if (!keyboardSort_ || tile.blockId() != activeId_) return false;
  if (pick) {
    commitSort();
    help::announce("Move complete");
    return true;
  }
  const auto side = lanes_.sideOf(activeId_);
  if (!side) return false;
  const int index = lane(*side).indexOf(activeId_);
  const bool left = key == juce::KeyPress::leftKey, up = key == juce::KeyPress::upKey;
  const int count = static_cast<int>(lanes_.of(*side).size());
  // Into a lane at its near end: its start coming from a lane ahead of it,
  // its end otherwise.
  const auto enter = [&](ChainSide to, bool atStart) {
    moveActiveTo(to, atStart ? 0 : static_cast<int>(lanes_.of(to).size()));
  };
  // Where two chains are next: the one the block came from.
  const auto home = isChain(originSide_) ? originSide_ : ChainSide::left;
  if (left || key == juce::KeyPress::rightKey) {
    const auto next = left ? laneBefore(*side, home) : laneAfter(*side, home);
    if (next && index == (left ? 0 : count - 1)) enter(*next, !left);
    else moveActiveTo(*side, index + (left ? -1 : 1));
  } else if (up || key == juce::KeyPress::downKey) {
    if (!stereo()) return false;
    const auto chain = up ? ChainSide::left : ChainSide::right;
    if (!isChain(*side)) enter(chain, *side == ChainSide::head);
    else if (*side != chain) moveActiveTo(chain, index);
  } else {
    return false;
  }
  // The travelling tile stays in view, as it would under a finger.
  if (const auto now = lanes_.sideOf(activeId_))
    if (auto* moved = lane(*now).tileFor(activeId_)) {
      scroller_->reveal(*moved, gallery::kBenchEnd);
      // A lane is only worth naming while there is more than one.
      const auto where = services_.chain.state().severalLanes() ? lane(*now).getTitle().toLowerCase() + ", " : juce::String();
      help::announce(moved->getTitle() + ", " + where + "position " + juce::String(lane(*now).indexOf(activeId_) + 1));
    }
  return true;
}

bool ChainView::keyPressed(const juce::KeyPress& key) {
  if (!dragging_ && markedRun() && key == juce::KeyPress::escapeKey) {
    mark({}, {});
    return true;
  }
  if (dragging_ && key == juce::KeyPress::escapeKey) {
    finishSort();
    return true;
  }
  return false;
}

}  // namespace t3k::ui
