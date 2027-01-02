#include "ToneLoadFlow.h"

#include <algorithm>
#include <utility>
#include "core/Help.h"
#include "core/Labels.h"

namespace t3k::ui {

namespace {

// The gear chip a tone's gear falls under; "" when the filter row offers
// none for it (a local file, an IR's "ir").
juce::String gearFilterFor(const juce::String& gear) {
  const auto id = gear == "full-rig" ? juce::String("amp-cab") : gear;  // the deprecated name
  const auto& filters = labels::gearFilters();
  const bool offered = std::any_of(filters.begin(), filters.end(), [&](const auto& f) { return id == f.id; });
  return offered ? id : juce::String();
}

// Where a swap of `block` opens the browser; nullopt leaves it as it is.
std::optional<BrowserView> swapView(const BrowserState& browser, const ChainItem& block) {
  if (const auto* origin = browser.originOf(block.blockId, block.tone.id)) return *origin;
  const auto gear = gearFilterFor(block.tone.gear);
  if (gear.isEmpty()) return std::nullopt;
  BrowserView view;
  view.query.gear = gear;
  return view;
}

}  // namespace

ToneLoadFlow::ToneLoadFlow(ChainStore& chain, ConnectionGate& connection, ToneSession& session,
                           ToneAudition& audition, BrowserState& browser)
    : chain_(chain), connection_(connection), session_(session), audition_(audition), browser_(browser) {
  session_.onToneSelected = [this](const Tone& tone) { toneSelected(tone); };
}

ToneLoadFlow::~ToneLoadFlow() { session_.onToneSelected = nullptr; }

void ToneLoadFlow::select(ChainSide side, const std::string& targetId) {
  const auto* item = chain_.state().findBlock(targetId);
  if (item != nullptr && item->isTone()) swapBlock(targetId);
  else addModel(side, targetId);
}

// Add: remember the clicked insert slot, then open the browser. The slot's
// lane goes to native state as the fallback for when the slot id goes stale,
// e.g. undone away mid-flow.
void ToneLoadFlow::addModel(ChainSide side, const std::string& insertBlockId) {
  pendingSwapId_.clear();
  pendingMic_.reset();
  pendingInsertId_ = insertBlockId;
  if (chain_.state().severalLanes()) chain_.setActiveSide(side);
  if (onBrowse) onBrowse(false);
}

// Swap: remember the target block, stand the browser where its tone came
// from, then run the same browse flow as add. The pending swap id is
// consumed when the picked tone lands.
void ToneLoadFlow::swapBlock(const std::string& blockId) {
  connection_.requireConnection([this, blockId] {
    pendingInsertId_.clear();
    pendingMic_.reset();
    pendingSwapId_ = blockId;
    if (const auto* block = chain_.state().findBlock(blockId))
      if (const auto view = swapView(browser_, *block)) browser_.show(*view);
    if (onBrowse) onBrowse(true);
  });
}

// The library opens among cabinets, where the block's own tone came from.
void ToneLoadFlow::selectMic(const std::string& blockId, int slot) {
  connection_.requireConnection([this, blockId, slot] {
    clearPendingTargets();
    pendingMic_ = Mic{blockId, slot};
    if (const auto* block = chain_.state().findBlock(blockId))
      if (const auto view = swapView(browser_, *block)) browser_.show(*view);
    if (onBrowse) onBrowse(true);
  });
}

// If a swap was pending, replace that block in place; otherwise add the tone
// at the remembered insert slot.
void ToneLoadFlow::toneSelected(const Tone& tone) {
  if (tone.models.empty()) {
    help::announce("Could not load " + tone.title + ": no compatible models.");
    DBG("Tone has no models");
    return;
  }
  // Another tone was auditioning: the chain goes back first, so the pick
  // lands on the target as it was.
  audition_.stop();
  // Consume the pending targets up front so they can never leak into a
  // later selection. (Each flow clears the other's before starting.)
  const auto swapId = std::exchange(pendingSwapId_, {});
  const auto insertId = std::exchange(pendingInsertId_, {});
  const auto toneJson = tone.toJson();

  if (const auto mic = std::exchange(pendingMic_, std::nullopt)) {
    const auto problem = chain_.loadCabMic(mic->blockId, mic->slot, toneJson);
    if (problem.isNotEmpty()) {
      help::announce(problem);
      if (onRefused) onRefused(problem);
    }
    if (onLanded) onLanded(mic->blockId);
    return;
  }

  if (!swapId.empty()) {
    if (chain_.swapTone(swapId, toneJson)) {
      browser_.rememberOrigin(swapId, tone.id);
      return landed(swapId, tone.title);
    }
    DBG("Swap target no longer exists; adding tone as a new block");
  }
  const auto blockId = chain_.loadTone(toneJson, insertId);
  if (!blockId.empty()) browser_.rememberOrigin(blockId, tone.id);
  landed(blockId, tone.title);
}

void ToneLoadFlow::landed(const std::string& blockId, const juce::String& name) {
  if (blockId.empty()) help::announce("Could not add " + name + " to the signal chain.");
  if (onLanded) onLanded(blockId);
}

void ToneLoadFlow::addPedal(const FxSpec& pedal) {
  const auto insertId = pendingInsertId_;
  clearPendingTargets();
  landed(chain_.addPedal(pedal.id, insertId), pedal.name);
}

void ToneLoadFlow::addPedal(const FxSpec& pedal, ChainSide side, int index) {
  clearPendingTargets();
  landed(chain_.addPedal(pedal.id, side, index), pedal.name);
}

void ToneLoadFlow::addGroup(const juce::String& id, const juce::String& name) {
  const auto insertId = pendingInsertId_;
  clearPendingTargets();
  const auto side = chain_.state().sideOf(insertId).value_or(ChainSide::left);
  const auto& lane = chain_.state().lane(side);
  auto at = std::find_if(lane.begin(), lane.end(), [&](const ChainItem& i) { return i.blockId == insertId; });
  if (at == lane.end()) at = std::find_if(lane.begin(), lane.end(), [](const ChainItem& i) { return i.isInsert; });
  addGroup(id, name, side, static_cast<int>(at - lane.begin()));
}

void ToneLoadFlow::addGroup(const juce::String& id, const juce::String& name, ChainSide side, int index) {
  clearPendingTargets();
  const bool added = chain_.insertGroup(id, side, index);
  const auto& lane = chain_.state().lane(side);
  if (!added && onRefused) onRefused("Could not add " + name);
  landed(added && juce::isPositiveAndBelow(index, static_cast<int>(lane.size())) ? lane[static_cast<size_t>(index)].blockId : std::string(), name);
}

void ToneLoadFlow::clearPendingTargets() {
  audition_.stop();
  pendingSwapId_.clear();
  pendingInsertId_.clear();
  pendingMic_.reset();
}

void ToneLoadFlow::toggleAudition(const Tone& tone) {
  // For a microphone it is heard in the cabinet's place.
  if (audition_.status(tone.id) != ToneAudition::Status::off) audition_.stop();
  else audition_.start(tone, pendingMic_ ? pendingMic_->blockId : pendingSwapId_.empty() ? pendingInsertId_ : pendingSwapId_);
}

bool ToneLoadFlow::pickAuditioned(const Tone& tone) {
  if (pendingMic_) return false;  // it was only heard in place of the cabinet
  const auto blockId = audition_.blockId(tone.id);  // kept under the same id
  if (!audition_.keep(tone.id)) return false;
  browser_.rememberOrigin(blockId, tone.id);
  pendingSwapId_.clear();
  pendingInsertId_.clear();
  if (onLanded) onLanded(blockId);
  return true;
}

}  // namespace t3k::ui
