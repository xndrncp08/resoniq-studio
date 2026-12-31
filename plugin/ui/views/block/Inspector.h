// The panel beside the bench with the selected block's controls (BlockCard).
// It follows its block through chain resyncs; when the block goes, it takes
// the first one left, so the panel is never about nothing while there is
// gear. The block is remembered for the editor's lifetime: a swap goes
// through the library, and may bounce through a sign-in.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string>

#include "BlockCard.h"
#include "services/ChainStore.h"
#include "services/Services.h"
#include "views/rig/TroubleStrip.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/DragScroller.h"
#include "widgets/IconButton.h"

namespace t3k::ui {

class Inspector : public juce::Component, private ChainStore::Listener, private BlockHealth::Listener {
public:
  static constexpr int kHeader = 40;

  explicit Inspector(Services& services);
  ~Inspector() override;

  // The block to show; an empty id picks the one last shown, or the first.
  void show(const std::string& blockId);
  const std::string& blockId() const { return blockId_; }

  std::function<void()> onClose;
  // The panel moved to another block by itself.
  std::function<void(const std::string& blockId)> onSelect;
  // The card's ⇄: swap this block's tone.
  std::function<void(const std::string& blockId)> onSwap;

  DragScroller& scroller() { return scroller_; }

  void paint(juce::Graphics& g) override;
  void resized() override;
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::groupHandler(*this); }

private:
  void chainChanged(const ChainState&) override { sync(); }
  void blockHealthChanged(const std::string& blockId) override { if (blockId == blockId_) syncTrouble(); }
  void syncTrouble();
  void sync();
  void layOut();

  Services& services_;
  std::string blockId_;
  juce::String heading_;
  IconButton close_{Icon::X, 24, 14};
  DragScroller scroller_{DragScroller::Axis::vertical};
  juce::Component column_;
  std::unique_ptr<BlockCard> card_;
  TroubleStrip trouble_;  // at the foot, while the block is unwell
};

}  // namespace t3k::ui
