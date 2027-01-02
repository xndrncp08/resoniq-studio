// Gallery view of a chain block: the equipment it stands for on the bench
// (widgets/Hardware.h) with the tone's name under it. Quick actions (power /
// swap / trash) are revealed along the top edge on hover, and the clip latch
// sits bottom-right. Loading dots while the model downloads, a Retry badge
// if the download failed.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "GalleryGeometry.h"
#include "GalleryTile.h"
#include "core/AlphaTween.h"
#include "model/ChainState.h"
#include "widgets/BlockLed.h"
#include "widgets/ChromeIconButton.h"
#include "widgets/EnergyGlow.h"
#include "widgets/Hardware.h"
#include "widgets/LoadingDots.h"
#include "widgets/RetryLoadBadge.h"

namespace t3k::ui {

class ToneTile : public GalleryTile, private Pointer::Listener, private ToneIdentity::Listener, private BlockHealth::Listener {
public:
  static constexpr int kChromeHeight = 32;
  static constexpr int kChromePad = 4;
  static constexpr int kChromeGap = 16;
  static constexpr int kLedInset = 8;
  static constexpr int kCaptionHeight = gallery::kFoot;

  ToneTile(Services& services, const ChainItem& block, int size);
  ~ToneTile() override;

  // A fresh snapshot of the same block (resync).
  void setBlock(const ChainItem& block);
  // The block as shown (ToneIdentity).
  const ChainItem& block() const { return block_; }
  // The inspector is on this block: a lamp under its name.
  void setSelected(bool selected);

  std::function<void(const std::string& blockId)> onOpen;
  // Swap: launch the Select flow to replace this block's tone in place.
  std::function<void(const std::string& blockId)> onSwap;

  void paint(juce::Graphics& g) override;
  void paintOverChildren(juce::Graphics& g) override;
  void resized() override;

protected:
  void open() override;
  std::vector<ContextMenu::Item> menuItems() override;
  void dropArmedChanged(bool armed) override;
  void travellingChanged(bool travelling) override;

private:
  // Reveals the action strip while the pointer is anywhere over the tile
  // (CSS :hover on the face; pinned while travelling, and whenever the
  // pointer is a finger, which can't hover: Services::pointer).
  // Hover is read off the events themselves, not the OS pointer, so the
  // children's enter/exit (which JUCE reports as an exit from the tile) and
  // the testbed's synthesized pointer both resolve the same way.
  class HoverWatcher : public juce::MouseListener {
  public:
    explicit HoverWatcher(ToneTile& tile) : tile_(tile) {}
    void mouseEnter(const juce::MouseEvent& e) override { tile_.pointerMoved(e, false); }
    void mouseMove(const juce::MouseEvent& e) override { tile_.pointerMoved(e, false); }
    void mouseExit(const juce::MouseEvent& e) override { tile_.pointerMoved(e, true); }

  private:
    ToneTile& tile_;
  };

  void pointerMoved(const juce::MouseEvent& e, bool leaving);
  void setHovered(bool hovered);
  void pointerChanged() override { setHovered(hovered_); }
  void toneIdentityChanged() override;
  void blockHealthChanged(const std::string& blockId) override { if (blockId == block_.blockId) syncTrouble(); }
  void syncTrouble();
  void syncState();
  void togglePower();

  ChainItem block_;
  bool enabled_ = true;  // optimistic; native converges via the resync
  bool hovered_ = false, selected_ = false;
  BlockTrouble trouble_ = BlockTrouble::none;

  HardwareImage image_;
  AlphaTween imageFade_{image_};
  LoadingDots dots_;
  RetryLoadBadge retry_;
  // The dark bar under the quick actions so they read over tall equipment;
  // bar + buttons fade together (opacity only, never a layout change).
  class Strip : public juce::Component {
  public:
    Strip() { setInterceptsMouseClicks(false, true); }
    void paint(juce::Graphics& g) override;
  };
  Strip chrome_;
  ChromeIconButton power_, swap_, remove_;
  EnergyGlow glow_;
  // The LED shows itself while the clip is latched; the slot hides while
  // the tile is a drop target.
  juce::Component ledSlot_;
  BlockLed led_;
  HoverWatcher hover_{*this};
};

}  // namespace t3k::ui
