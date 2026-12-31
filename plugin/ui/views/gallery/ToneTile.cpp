#include "ToneTile.h"

#include <utility>

#include "GalleryGeometry.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Labels.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace {
constexpr int kImageFadeMs = 200;
constexpr float kDimmedImage = 0.35f;
constexpr float kTitleSize = 13.0f, kGearSize = 8.0f;
}  // namespace

void ToneTile::Strip::paint(juce::Graphics& g) {
  paint::fill(g, getLocalBounds().toFloat(), gallery::kTileCorner, theme::kBlack.withAlpha(0.72f));
}

ToneTile::ToneTile(Services& services, const ChainItem& block, int size)
    : GalleryTile(services, block.blockId, size),
      block_(block),
      power_(Icon::Power, ChromeIconButton::Tone::power, help::Key::blockPower),
      swap_(Icon::ArrowLeftRight, ChromeIconButton::Tone::plain, help::Key::swapTone),
      remove_(Icon::Trash2, ChromeIconButton::Tone::plain, help::Key::removeBlock),
      glow_(services.meters, MeterStore::blockOutId(block.blockId)),
      led_(services.meters, MeterStore::blockOutId(block.blockId)) {
  image_.setGlow(glow_.glow());
  glow_.onChange = [this] { image_.setGlow(glow_.glow()); };
  addAndMakeVisible(image_);
  addChildComponent(dots_);
  addChildComponent(retry_);
  retry_.onRetry = [this] { this->services().modelLoads.retry(blockId()); };

  addAndMakeVisible(chrome_);
  for (auto* b : {&power_, &swap_, &remove_}) chrome_.addAndMakeVisible(*b);
  power_.onClick = [this] { togglePower(); };
  swap_.onClick = [this] { if (onSwap) onSwap(blockId()); };
  remove_.onClick = [this] { this->services().chain.removeBlock(blockId()); };

  addAndMakeVisible(ledSlot_);
  ledSlot_.addChildComponent(led_);
  ledSlot_.setSize(BlockLed::kSize, BlockLed::kSize);
  addMouseListener(&hover_, true);
  services.pointer.addListener(this);
  services.identity.addListener(this);
  services.health.addListener(this);

  setBlock(block);
  setHovered(false);
  resized();  // the base set the size before these children existed
}

ToneTile::~ToneTile() {
  services().health.removeListener(this);
  services().identity.removeListener(this);
  services().pointer.removeListener(this);
  removeMouseListener(&hover_);
}

void ToneTile::setBlock(const ChainItem& block) {
  // A local file wears the TONE3000 tone it matches.
  block_ = services().identity.shown(block);
  enabled_ = block.params.enabled;
  const auto& tone = block_.tone;
  setTitle(tone.title);
  power_.setTitle("Enable " + tone.title);
  swap_.setTitle("Replace " + tone.title);
  swap_.setVisible(!block_.fx);  // the engine swaps captures, not pedals
  remove_.setTitle("Remove " + tone.title);
  image_.setBlock(block_);
  syncState();
  syncTrouble();
}

// The reason takes the place of the keys in the hint while there is one.
void ToneTile::syncTrouble() {
  trouble_ = services().health.of(block_.blockId);
  setHelpText(trouble_ == BlockTrouble::none ? help::toneTile(block_.tone.title) : block_.tone.title + ": " + troubleReason(trouble_));
  repaint();
}

void ToneTile::toneIdentityChanged() {
  if (const auto* block = services().chain.state().findBlock(block_.blockId)) setBlock(*block);
}

// A model download/prepare is in flight: `modelLoading` covers switches
// (the previous model keeps playing, so `loaded` stays true) and `!loaded`
// covers fresh blocks that have nothing to play yet.
void ToneTile::syncState() {
  const bool failed = block_.loadFailed || block_.switchedOff();
  const bool busy = block_.modelLoading || (!block_.loaded && !failed);
  const bool armed = dropArmed();
  image_.setVisible(!armed);
  imageFade_.animateTo(enabled_ && !busy && !failed ? 1.0f : kDimmedImage, kImageFadeMs);
  dots_.setVisible(!armed && busy && !failed);
  retry_.setSwitchedOff(block_.switchedOff());
  retry_.setVisible(!armed && failed);
  chrome_.setVisible(!armed);
  ledSlot_.setVisible(!armed);
  power_.setOn(enabled_);
  image_.setOn(enabled_);
  repaint();
}

void ToneTile::togglePower() {
  enabled_ = !enabled_;
  power_.setOn(enabled_);
  image_.setOn(enabled_);
  imageFade_.animateTo(enabled_ ? 1.0f : kDimmedImage, kImageFadeMs);
  repaint();
  this->services().chain.setBlockParam(blockId(), "enabled", enabled_);
}

void ToneTile::open() {
  if (onOpen) onOpen(blockId());
}

std::vector<ContextMenu::Item> ToneTile::menuItems() {
  std::vector<ContextMenu::Item> items{
      {"Copy", Icon::Copy, help::Key::copyBlock,
       [this] { this->services().chain.copyBlock(blockId()); }},
      {"Save as Group", Icon::Save, help::Key::groupSave, [this] { saveAsGroup(); }},
  };
  if (trouble_ != BlockTrouble::none && trouble_ != BlockTrouble::off)
    items.push_back({"Clear Warning", Icon::Check, help::Key::troubleClear, [this] { this->services().health.clear(blockId()); }});
  for (auto& item : localLoadItems()) items.push_back(std::move(item));
  return items;
}

void ToneTile::dropArmedChanged(bool) { syncState(); }

void ToneTile::travellingChanged(bool) { setHovered(hovered_); }

void ToneTile::pointerMoved(const juce::MouseEvent& e, bool leaving) {
  // Leaving onto one of our own children is still hovering the tile.
  setHovered(!leaving || getLocalBounds().contains(e.getEventRelativeTo(this).getPosition()));
}

void ToneTile::setHovered(bool hovered) {
  hovered_ = hovered;
  const bool shown = services().pointer.coarse() || hovered_ || travelling();
  chrome_.setAlpha(shown ? 1.0f : 0.0f);
  chrome_.setInterceptsMouseClicks(false, shown);
}

void ToneTile::resized() {
  const auto box = getLocalBounds().withTrimmedBottom(kCaptionHeight);
  image_.setBounds(box);
  image_.setCableY(getHeight() / 2.0f);
  dots_.setBounds(box.withSizeKeepingCentre(LoadingDots::kWidth, LoadingDots::kDot + 2 * LoadingDots::kMargin));
  retry_.setBounds(box.withSizeKeepingCentre(retry_.getWidth(), retry_.getHeight()));

  chrome_.setBounds(box.withHeight(kChromeHeight));
  const int y = (kChromeHeight - theme::kIconBoxSize) / 2;
  power_.setBounds(kChromePad, y, theme::kIconBoxSize, theme::kIconBoxSize);
  remove_.setBounds(getWidth() - kChromePad - theme::kIconBoxSize, y, theme::kIconBoxSize,
                    theme::kIconBoxSize);
  swap_.setBounds(remove_.getX() - kChromeGap - theme::kIconBoxSize, y, theme::kIconBoxSize,
                  theme::kIconBoxSize);

  ledSlot_.setTopLeftPosition(getWidth() - kLedInset - BlockLed::kSize,
                              getHeight() - (gallery::kLip + BlockLed::kSize) / 2);
}

void ToneTile::paint(juce::Graphics& g) {
  if (dropArmed()) {
    paint::fill(g, getLocalBounds().toFloat(), gallery::kTileCorner, theme::kSurface);
    const float s = gallery::kFileDropGlyphSize;
    Icons::draw(g, Icon::Upload, getLocalBounds().toFloat().withSizeKeepingCentre(s, s), theme::kGray);
    return;
  }
  // The name on the ledge's lip, under the gear.
  auto lip = getLocalBounds().removeFromBottom(gallery::kLip);
  auto caption = lip.reduced(BlockLed::kSize + kLedInset, 0).withTrimmedTop(5);
  g.setColour(enabled_ ? theme::kWhite : theme::kGray);
  g.setFont(Fonts::sans(kTitleSize, /*bold=*/true));
  g.drawText(block_.tone.title, caption.removeFromTop(16), juce::Justification::centred, true);
  const bool unwell = trouble_ != BlockTrouble::none && enabled_;
  g.setColour(unwell ? theme::kAlert : enabled_ ? theme::kTitanium : theme::kGray);
  g.setFont(Fonts::panel(kGearSize));
  const auto gear = unwell ? troubleWord(trouble_) : !enabled_ ? juce::String("Bypassed") : block_.fx ? juce::String("Pedal") : labels::gear(block_.tone.gear);
  g.drawText(gear.toUpperCase(), caption.removeFromTop(11), juce::Justification::centred, true);
  if (!selected_) return;
  const auto lamp = juce::Rectangle<float>(static_cast<float>(getWidth()) * 0.42f, 2.0f)
                        .withCentre({static_cast<float>(getWidth()) / 2, static_cast<float>(getHeight()) - 1.5f});
  g.setColour(theme::kAmber.withAlpha(0.22f));
  g.fillRoundedRectangle(lamp.expanded(5.0f, 1.5f), 2.5f);
  g.setColour(theme::kAmber);
  g.fillRoundedRectangle(lamp, 1.0f);
}

void ToneTile::setSelected(bool selected) {
  if (std::exchange(selected_, selected) != selected) repaint();
}

void ToneTile::paintOverChildren(juce::Graphics& g) {
  if (dropArmed())
    paint::dashedBorder(g, getLocalBounds().toFloat(), gallery::kTileCorner,
                        gallery::kFileDropBorder, gallery::kAddTileBorderWidth);
}

}  // namespace t3k::ui
