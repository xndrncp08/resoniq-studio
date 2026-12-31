#include "Inspector.h"

#include <algorithm>

#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Labels.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace {

// Whether an enabled, loaded NAM follows a block: later in its lane, or in a
// lane its signal runs on into (the processor's namFollows). With calibration
// on, such a block hands off at calibrated output level instead of
// normalizing.
bool namFollows(const ChainState& state, ChainSide side, const std::string& blockId) {
  const auto isLiveNam = [](const ChainItem& b) { return b.isTone() && b.tone.isNam() && b.loaded && b.params.enabled; };
  const auto& lane = state.lane(side);
  const auto at = std::find_if(lane.begin(), lane.end(), [&](const ChainItem& b) { return b.blockId == blockId; });
  if (at != lane.end() && std::any_of(at + 1, lane.end(), isLiveNam)) return true;
  // ChainSide is in signal order: every later lane is downstream, except one
  // chain of the other.
  for (const auto next : kChainSides) {
    if (next <= side || (isChain(side) && isChain(next))) continue;
    const auto& after = state.lane(next);
    if (std::any_of(after.begin(), after.end(), isLiveNam)) return true;
  }
  return false;
}

const ChainItem* firstTone(const ChainState& state) {
  for (const auto side : kChainSides) {
    if (!state.live(side)) continue;
    for (const auto& item : state.lane(side))
      if (item.isTone()) return &item;
  }
  return nullptr;
}

}  // namespace

Inspector::Inspector(Services& services) : services_(services) {
  a11y::makeGroup(*this, "Tone editor");
  setOpaque(true);
  close_.setHelpText(help::text(help::Key::inspectorClose));
  close_.onClick = [this] {
    if (onClose) onClose();
  };
  addAndMakeVisible(close_);
  scroller_.setViewedComponent(&column_, false);
  scroller_.setFocusMargin(16);
  addAndMakeVisible(scroller_);
  addChildComponent(trouble_);
  trouble_.onClear = [this] { services_.health.clear(blockId_); };
  trouble_.onRetry = [this] { services_.modelLoads.retry(blockId_); };
  services_.chain.addListener(this);
  services_.health.addListener(this);
}

Inspector::~Inspector() {
  services_.health.removeListener(this);
  services_.chain.removeListener(this);
}

void Inspector::syncTrouble() {
  const auto trouble = services_.health.of(blockId_);
  if (trouble == trouble_.trouble()) return;
  trouble_.show(trouble);
  resized();
}

void Inspector::show(const std::string& blockId) {
  const auto wanted = blockId.empty() ? services_.prefs.session[UiPrefs::kDetailBlockId].toStdString() : blockId;
  if (card_ == nullptr || wanted != blockId_) {
    card_.reset();
    blockId_ = wanted;
    scroller_.setViewPosition(0, 0);
  }
  sync();
}

void Inspector::sync() {
  const auto& state = services_.chain.state();
  const auto* item = blockId_.empty() ? nullptr : state.findBlock(blockId_);
  if (item == nullptr || !item->isTone()) {
    card_.reset();
    item = firstTone(state);
    blockId_ = item != nullptr ? item->blockId : std::string();
    if (onSelect) onSelect(blockId_);
  }
  if (item == nullptr) {
    services_.prefs.session.erase(UiPrefs::kDetailBlockId);
    heading_ = {};
  } else {
    services_.prefs.session[UiPrefs::kDetailBlockId] = juce::String(blockId_);
    heading_ = item->fx ? juce::String(item->fx->spec->name) : labels::gear(item->tone.gear);
    if (heading_.isEmpty()) heading_ = "Capture";
    const bool downstream = namFollows(state, state.sideOf(blockId_).value_or(ChainSide::left), blockId_);
    if (card_ == nullptr) {
      card_ = std::make_unique<BlockCard>(services_, *item, downstream);
      card_->onSwap = [this] {
        if (onSwap) onSwap(blockId_);
      };
      card_->onHeightChanged = [this] { layOut(); };
      column_.addAndMakeVisible(*card_);
    } else {
      card_->setBlock(*item, downstream);
    }
  }
  syncTrouble();
  layOut();
  repaint();
}

void Inspector::resized() {
  auto area = getLocalBounds().withTrimmedLeft(1);
  const auto head = area.removeFromTop(kHeader);
  close_.setTopLeftPosition(head.getRight() - close_.getWidth() - 10, head.getCentreY() - close_.getHeight() / 2);
  if (trouble_.isVisible()) trouble_.setBounds(area.removeFromBottom(TroubleStrip::kHeight));
  scroller_.setBounds(area);
  layOut();
}

void Inspector::layOut() {
  if (scroller_.getWidth() <= 0) return;
  const int width = scroller_.getMaximumVisibleWidth();
  const int height = card_ != nullptr ? card_->heightFor(width) : 0;
  column_.setSize(width, height);
  if (card_ != nullptr) card_->setBounds(0, 0, width, height);
}

void Inspector::paint(juce::Graphics& g) {
  g.fillAll(theme::kPanelBg);
  auto area = getLocalBounds();
  g.setColour(theme::kBorder);
  g.fillRect(area.removeFromLeft(1));
  const auto head = area.removeFromTop(kHeader);
  paint::panelHeading(g, head.reduced(BlockCard::kPad, 0).withTrimmedRight(24), heading_);
  paint::hairlineH(g, static_cast<float>(head.getX()), static_cast<float>(head.getRight()), static_cast<float>(head.getBottom() - 1),
                   theme::kBorder);
  if (card_ != nullptr) return;
  paint::text(g, "Add a tone or a pedal, and its controls are here.", area.reduced(BlockCard::kPad).removeFromTop(40),
              Fonts::sans(13), theme::kGray);
}

}  // namespace t3k::ui
