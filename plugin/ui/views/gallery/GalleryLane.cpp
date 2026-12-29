#include "GalleryLane.h"

#include <algorithm>

#include "Cable.h"
#include "GalleryGeometry.h"
#include "core/CustomIcons.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Theme.h"
#include "widgets/Clickable.h"

namespace t3k::ui {

namespace {
// Diameter of the routing dots: half the power-button chrome footprint.
constexpr int kRoutingDot = theme::kIconBoxSize / 2;
// How far a lit cable or its plug paints outside its path.
constexpr float kCableReach = 12.0f;
}  // namespace

// Full-gap hover zone wrapping a routing dot: the whole 24px connector run is
// the hit/hover area; the filled white disc stays hidden until then (always
// shown while the pointer is a finger, which can't hover a 24px gap). Its
// owner decides what a press does: open the routing menu holding `rows`
// (a chain's gap), or remove a routing (a branch or merge point).
class GalleryLane::RoutingGap : public Clickable, private Pointer::Listener {
public:
  // What a chain's gap is and offers: the lane keeps its dots while this
  // holds, so a resync leaves an open menu and the keyboard focus alone.
  struct Spec {
    std::string afterBlockId;
    juce::String title;
    int x = 0, tile = 0;
    bool canBranch = false, canMerge = false;
    bool operator==(const Spec&) const = default;
  };

  RoutingGap(Pointer& pointer, Spec spec, std::vector<ContextMenu::Item> rows)
      : Clickable({}), spec_(std::move(spec)), rows_(std::move(rows)), pointer_(pointer) {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    pointer_.addListener(this);
    pointerChanged();
  }
  ~RoutingGap() override { pointer_.removeListener(this); }

  const Spec& spec() const { return spec_; }
  const std::vector<ContextMenu::Item>& rows() const { return rows_; }
  // Held lit while its menu is up (the pointer has left for the rows).
  void setMenuOpen(bool open) {
    if (menuOpen_ && !open) closedMs_ = juce::Time::getMillisecondCounter();
    menuOpen_ = open;
    pointerChanged();
  }
  // The press being released is the one that just dismissed this dot's menu
  // (any outside press does): the click closes it rather than reopening it.
  // Asked once per click: the answer is spent.
  bool pressClosedMenu() {
    const auto apart = closedMs_ > downMs_ ? closedMs_ - downMs_ : downMs_ - closedMs_;
    const bool closed = closedMs_ != 0 && downMs_ != 0 && apart < 50;
    closedMs_ = 0;
    return closed;
  }
  void mouseDown(const juce::MouseEvent& e) override {
    downMs_ = juce::Time::getMillisecondCounter();
    Clickable::mouseDown(e);
  }

  void focusGained(FocusChangeType) override { setAlpha(1.0f); }
  void focusLost(FocusChangeType) override { pointerChanged(); }
  void mouseEnter(const juce::MouseEvent&) override { setAlpha(1.0f); }
  void mouseExit(const juce::MouseEvent&) override {
    setAlpha(menuOpen_ || pointer_.coarse() || hasKeyboardFocus(false) ? 1.0f : 0.0f);
  }
  void pointerChanged() override {
    if (isMouseOver()) return;
    setAlpha(menuOpen_ || pointer_.coarse() || hasKeyboardFocus(false) ? 1.0f : 0.0f);
  }

  void paintButton(juce::Graphics& g, bool, bool) override {
    g.setColour(theme::kWhite);
    g.fillEllipse(getLocalBounds().toFloat().withSizeKeepingCentre(kRoutingDot, kRoutingDot));
  }

private:
  Spec spec_;
  std::vector<ContextMenu::Item> rows_;
  Pointer& pointer_;
  bool menuOpen_ = false;
  juce::uint32 downMs_ = 0, closedMs_ = 0;
};

GalleryLane::GalleryLane(Services& services, ChainSide side) : services_(services), side_(side) {
  a11y::makeGroup(*this, "Chain");
  setInterceptsMouseClicks(false, true);
}

GalleryLane::~GalleryLane() { closeRoutingMenu(); }

GalleryTile* GalleryLane::tileFor(const std::string& blockId) const {
  const auto it = tiles_.find(blockId);
  return it == tiles_.end() ? nullptr : it->second.get();
}

int GalleryLane::indexOf(const std::string& blockId) const {
  for (size_t i = 0; i < items_.size(); ++i)
    if (items_[i].blockId == blockId) return static_cast<int>(i);
  return -1;
}

void GalleryLane::setItems(const std::vector<ChainItem>& items, int tileSize) {
  items_ = items;
  tile_ = tileSize;

  // Reuse tiles of the same kind (at whatever size the bench has come to);
  // anything else is rebuilt.
  std::map<std::string, std::unique_ptr<GalleryTile>> next;
  for (size_t i = 0; i < items_.size(); ++i) {
    const auto& item = items_[i];
    auto existing = tiles_.find(item.blockId);
    std::unique_ptr<GalleryTile> tile;
    if (existing != tiles_.end()) {
      const bool sameKind = item.isInsert ? dynamic_cast<AddTile*>(existing->second.get()) != nullptr
                                          : dynamic_cast<ToneTile*>(existing->second.get()) != nullptr;
      if (sameKind) tile = std::move(existing->second);
      tiles_.erase(existing);
    }
    if (tile == nullptr) {
      if (item.isInsert)
        tile = std::make_unique<AddTile>(services_, item.blockId, tile_);
      else
        tile = std::make_unique<ToneTile>(services_, item, tile_);
      wire(*tile);
      addAndMakeVisible(*tile);
    }
    tile->setTileSize(tile_);
    if (auto* add = dynamic_cast<AddTile*>(tile.get())) {
      add->setCanPaste(canPaste_);
    } else if (auto* tone = dynamic_cast<ToneTile*>(tile.get())) {
      tone->setBlock(item);
    }
    tile->setVisible(item.blockId != placeholder_);
    next[item.blockId] = std::move(tile);
  }
  tiles_ = std::move(next);  // dropped tiles (and their menus) go here

  setSize(slotSpan(slots() - 1).getEnd(), tile_);
  syncSignals();
  syncRoutingGaps();
  resized();
  repaint();
}

void GalleryLane::setRouting(bool stereo, bool canBranch, bool canMerge) {
  canBranch_ = canBranch && isChain(side_);
  canMerge_ = canMerge && isChain(side_);
  const auto title = laneName(side_, stereo);
  if (getTitle() != title) setTitle(title);
  syncRoutingGaps();
}

void GalleryLane::setRailEnds(bool leadIn, bool leadOut) {
  if (leadIn_ == leadIn && leadOut_ == leadOut) return;
  leadIn_ = leadIn;
  leadOut_ = leadOut;
  repaint();
}

void GalleryLane::setLead(const juce::String& meterId) {
  if (lead_ == meterId) return;
  lead_ = meterId;
  syncSignals();
}

juce::String GalleryLane::meterBefore(int slot) const {
  for (int i = std::min(slot, static_cast<int>(items_.size())) - 1; i >= 0; --i)
    if (const auto& item = items_[static_cast<size_t>(i)]; item.isTone()) return MeterStore::blockOutId(item.blockId);
  return lead_;
}

void GalleryLane::syncSignals() {
  signals_.resize(static_cast<size_t>(slots() + 1));
  cables_.resize(signals_.size());
  for (int slot = 0; slot <= slots(); ++slot) cables_[static_cast<size_t>(slot)] = cable(slot);
  for (int slot = 0; slot <= slots(); ++slot) {
    auto& [id, signal] = signals_[static_cast<size_t>(slot)];
    const auto wanted = meterBefore(slot);
    if (signal != nullptr && id == wanted) continue;
    id = wanted;
    signal = std::make_unique<EnergyGlow>(services_.meters, id);
    signal->onChange = [this, slot] {
      if (static_cast<size_t>(slot) < cables_.size())
        repaint(cables_[static_cast<size_t>(slot)].getBounds().expanded(kCableReach).getSmallestIntegerContainer());
    };
  }
}

// A slot's ports in lane coordinates: a block's own, or the plus ring's.
hardware::Place GalleryLane::placeOf(int slot) const {
  const float cy = tile_ / 2.0f;
  const auto span = slotSpan(slot);
  const juce::Rectangle<float> tile(static_cast<float>(span.getStart()), 0, static_cast<float>(span.getLength()),
                                    static_cast<float>(tile_));
  if (static_cast<size_t>(slot) < items_.size())
    if (const auto& item = items_[static_cast<size_t>(slot)]; item.isTone() && item.blockId != placeholder_)
      return hardware::placeIn(services_.identity.shown(item), tile.withTrimmedBottom(ToneTile::kCaptionHeight), cy);
  const float ring = gallery::socketSize(tile_) / 2;
  return {tile, {tile.getCentreX() - ring, cy}, {tile.getCentreX() + ring, cy}, false};
}

juce::Path GalleryLane::cable(int slot) const {
  const float cy = tile_ / 2.0f;
  const bool first = slot == 0, last = slot == slots();
  juce::Point<float> from(0, cy), to(static_cast<float>(getWidth()), cy);
  if (!first) {
    const auto place = placeOf(slot - 1);
    from = place.out.translated(place.jacks ? gallery::kPlugLength - 2 : 0, 0);
  }
  if (!last) {
    const auto place = placeOf(slot);
    to = place.in.translated(place.jacks ? 2 - gallery::kPlugLength : 0, 0);
  }
  return gallery::cablePath(from, to, cy, first || last);
}

void GalleryLane::setCanPaste(bool canPaste) {
  canPaste_ = canPaste;
  for (auto& [id, tile] : tiles_)
    if (auto* add = dynamic_cast<AddTile*>(tile.get())) add->setCanPaste(canPaste);
}

void GalleryLane::setPlaceholder(const std::string& blockId) {
  placeholder_ = blockId;
  for (auto& [id, tile] : tiles_) tile->setVisible(id != placeholder_);
  syncSignals();
  repaint();
}

std::unique_ptr<GalleryTile> GalleryLane::releaseTile(const std::string& blockId) {
  const auto it = tiles_.find(blockId);
  if (it == tiles_.end()) return nullptr;
  auto tile = std::move(it->second);
  tiles_.erase(it);
  return tile;
}

void GalleryLane::adoptTile(std::unique_ptr<GalleryTile> tile) {
  if (tile == nullptr) return;
  addChildComponent(*tile);  // reparents; the next setItems places and shows it
  wire(*tile);
  tiles_[tile->blockId()] = std::move(tile);
}

void GalleryLane::wire(GalleryTile& tile) {
  if (auto* add = dynamic_cast<AddTile*>(&tile)) {
    add->onAdd = [this](const std::string& id) { if (onAdd) onAdd(id); };
    add->onPaste = [this](const std::string& id) {
      if (onPaste) onPaste(indexOf(id));
    };
  } else if (auto* tone = dynamic_cast<ToneTile*>(&tile)) {
    tone->onOpen = [this](const std::string& id) { if (onOpen) onOpen(id); };
    tone->onSwap = [this](const std::string& id) { if (onSwap) onSwap(id); };
  }
}

std::unique_ptr<juce::Component> GalleryLane::makeJunction(Services& services, help::Key hint, const juce::String& title,
                                                           std::function<void()> onClear) {
  auto dot = std::make_unique<RoutingGap>(services.pointer, RoutingGap::Spec{}, std::vector<ContextMenu::Item>{});
  dot->setHelpText(help::text(hint));
  dot->setTitle(title);
  // The click hides the dot itself: act once this call has unwound, if the
  // dot (and so its owner) is still there.
  dot->onClick = [safe = juce::Component::SafePointer<juce::Component>(dot.get()), onClear = std::move(onClear)] {
    juce::MessageManager::callAsync([safe, onClear] {
      if (safe != nullptr) onClear();
    });
  };
  return dot;
}

// A dot on every gap between a tone block and the next slot, opening a menu
// of the routings the rig can still take: "Branch here" shares this chain's
// blocks up to the gap (they become the head), "Merge here" shares the ones
// after it (the tail). The rows are glyphs: the pictures say it, the hint bar
// and the accessible names carry the words.
void GalleryLane::syncRoutingGaps() {
  std::vector<RoutingGap::Spec> wanted;
  if (canBranch_ || canMerge_)
    for (int i = 0; i + 1 < static_cast<int>(items_.size()); ++i)
      if (const auto& item = items_[static_cast<size_t>(i)]; item.isTone())
        wanted.push_back({item.blockId, "Routing after " + item.tone.title, slotSpan(i).getEnd(), tile_, canBranch_, canMerge_});
  if (std::equal(wanted.begin(), wanted.end(), gaps_.begin(), gaps_.end(),
                 [](const RoutingGap::Spec& spec, const auto& gap) { return spec == gap->spec(); }))
    return;

  // The dot of the same gap keeps the keyboard focus across the rebuild.
  std::string focused;
  for (const auto& gap : gaps_)
    if (gap->hasKeyboardFocus(false)) focused = gap->spec().afterBlockId;
  closeRoutingMenu();
  gaps_.clear();
  const auto safe = juce::Component::SafePointer<GalleryLane>(this);
  // The action rebuilds the gaps (and so the menu it came from): it runs
  // once the row's click has unwound.
  const auto row = [safe](const char* name, help::Key hint, const char* glyph, const std::string& id,
                          std::function<void(const std::string&)> GalleryLane::* act) {
    return ContextMenu::Item{name, std::nullopt, hint, [safe, id, act] {
      juce::MessageManager::callAsync([safe, id, act] {
        if (safe != nullptr && safe.getComponent()->*act) (safe.getComponent()->*act)(id);
      });
    }, /*disabled=*/false, glyph};
  };
  for (auto& spec : wanted) {
    const auto& id = spec.afterBlockId;
    std::vector<ContextMenu::Item> rows;
    if (canBranch_) rows.push_back(row("Branch here", help::Key::branchHere, custom_icons::kRouteBranch, id, &GalleryLane::onSetBranch));
    if (canMerge_) rows.push_back(row("Merge here", help::Key::mergeHere, custom_icons::kRouteMerge, id, &GalleryLane::onSetMerge));
    auto gap = std::make_unique<RoutingGap>(services_.pointer, spec, std::move(rows));
    gap->setHelpText(help::text(help::Key::routingGap));
    gap->setTitle(spec.title);
    gap->onClick = [this, g = gap.get()] {
      if (g->pressClosedMenu()) return;
      openRoutingMenu(*g);
    };
    gap->setBounds(spec.x, 0, gallery::kTileGap, tile_);
    addAndMakeVisible(*gap);
    gaps_.push_back(std::move(gap));
  }
  if (!focused.empty()) focusGap(focused);
}

bool GalleryLane::gapFocused() const {
  return std::any_of(gaps_.begin(), gaps_.end(), [](const auto& gap) { return gap->hasKeyboardFocus(false); });
}

bool GalleryLane::focusGap(const std::string& afterBlockId) {
  for (auto& gap : gaps_) {
    if (!afterBlockId.empty() && gap->spec().afterBlockId != afterBlockId) continue;
    if (!gap->isShowing()) return false;
    gap->grabKeyboardFocus();
    return true;
  }
  return false;
}

void GalleryLane::openRoutingMenu(RoutingGap& gap) {
  closeRoutingMenu();
  routingMenu_ = std::make_unique<ContextMenu>(gap.rows());
  routingMenu_->setTitle("Routing");
  gap.setMenuOpen(true);
  routingMenu_->onDismiss = [g = juce::Component::SafePointer<RoutingGap>(&gap)] {
    if (g != nullptr) g->setMenuOpen(false);
  };
  // Just under the dot, clear of the connector line.
  routingMenu_->openAt(gap, {gap.getWidth() / 2 - ContextMenu::kPad, gap.getHeight() / 2 + kRoutingDot});
}

// The menu may be the caller (a row's click): it is closed now and freed
// once that call has unwound.
void GalleryLane::closeRoutingMenu() {
  if (auto* old = routingMenu_.release()) {
    old->onDismiss = nullptr;
    old->close();
    juce::MessageManager::callAsync([old] { delete old; });
  }
  for (auto& gap : gaps_) gap->setMenuOpen(false);
}

juce::Range<int> GalleryLane::slotSpan(int slot) const {
  int x = 0;
  for (int i = 0;; ++i) {
    const auto index = static_cast<size_t>(i);
    const int width = gallery::slotWidth(index < items_.size() && items_[index].isInsert, tile_);
    if (i >= slot) return juce::Range<int>::withStartAndLength(x, width);
    x += width + gallery::kTileGap;
  }
}

int GalleryLane::slotAt(int x) const {
  int slot = 0;
  while (slot + 1 < slots() && x >= slotSpan(slot).getEnd() + gallery::kTileGap) ++slot;
  return slot;
}

void GalleryLane::resized() {
  for (size_t i = 0; i < items_.size(); ++i)
    if (auto* tile = tileFor(items_[i].blockId)) {
      const auto span = slotSpan(static_cast<int>(i));
      tile->setBounds(span.getStart(), 0, span.getLength(), tile_);
    }
}

// The cables, behind the equipment, and a socket where the travelling tile
// stood (or in the bare slot of an emptied lane).
void GalleryLane::paint(juce::Graphics& g) {
  const auto clip = g.getClipBounds().toFloat();
  for (int slot = 0; slot <= slots(); ++slot) {
    const auto index = static_cast<size_t>(slot);
    if ((slot == 0 && !leadIn_) || (slot == slots() && !leadOut_) || index >= cables_.size()) continue;
    if (cables_[index].getBounds().expanded(kCableReach).intersects(clip))
      gallery::drawCable(g, cables_[index], signals_[index].second->glow());
    if (slot > 0)
      if (const auto from = placeOf(slot - 1); from.jacks) gallery::drawPlug(g, from.out, 1);
    if (slot < slots())
      if (const auto to = placeOf(slot); to.jacks) gallery::drawPlug(g, to.in, -1);
  }

  const float socket = gallery::socketSize(tile_);
  for (int i = 0; i < slots(); ++i) {
    const bool bare = static_cast<size_t>(i) >= items_.size() || items_[static_cast<size_t>(i)].blockId == placeholder_;
    const auto span = slotSpan(i);
    const auto ring = juce::Rectangle<float>(socket, socket).withCentre({span.getStart() + span.getLength() / 2.0f, tile_ / 2.0f});
    if (bare && ring.expanded(6.0f).intersects(clip)) gallery::drawSocket(g, ring, /*lit=*/false);
  }
}

}  // namespace t3k::ui
