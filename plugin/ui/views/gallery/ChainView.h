// The bench: the rig's gear standing on ledges against a wall, one ledge for
// each lane, cabled in signal order. The lanes run left to right: the shared
// head (a branched rig), the chain or the two L/R chains (stereo, with the
// pan rail on the left), the shared tail (a merged rig). In stereo a shared
// lane is centred between the two chains, and the branch and merge points are
// drawn where the cables split and join. The gear is sized to the room
// (gallery::tileFor) and the bench scrolls both ways past that.
//
// This component owns the drag orchestration: the lane lists are mirrored
// into optimistic local state, so cross-lane drags reflow the target lane
// live and drops land without any snap-back while the native roundtrip
// completes. A click on a block selects it for the inspector.
#pragma once

#include <array>

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "GalleryLane.h"
#include "GalleryTile.h"
#include "StereoPanRail.h"
#include "services/ChainStore.h"
#include "services/Services.h"
#include "widgets/DragScroller.h"
#include "widgets/AccessibleGroup.h"
#include "views/rig/GroupDeck.h"
#include "views/rig/SplitKey.h"
#include "views/rig/WordKey.h"

namespace t3k::ui {

class ChainView : public juce::Component, public TileDragHost, private ChainStore::Listener {
public:
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::groupHandler(*this); }

  explicit ChainView(Services& services);
  ~ChainView() override;

  // Preset load / reset: back to the start of the rig.
  void returnToGallery();

  // A block was clicked: show its controls.
  std::function<void(const std::string& blockId)> onOpenBlock;
  // The block the inspector is on, or none.
  void setSelected(const std::string& blockId);
  // Launch the Select flow: `insertBlockId` adds, a tone block's id swaps.
  std::function<void(ChainSide side, const std::string& targetBlockId)> onSelectTone;

  // A pedal or a group on its way in from the library, under the pointer:
  // while it is `over` the bench the lanes part where it would land. letGo()
  // ends it and says where that is, if anywhere; the caller adds the gear.
  struct Spot {
    ChainSide side = ChainSide::left;
    int index = 0;
    bool operator==(const Spot&) const = default;
  };
  void carry(const std::vector<ChainItem>& gear, const juce::MouseEvent& e, bool over);
  std::optional<Spot> letGo();

  // Keyboard focus to a block's tile, or the first control if it is gone.
  void focusTile(const std::string& blockId);

  // The lanes: the main scroller.
  DragScroller& scroller() { return *scroller_; }

  void paint(juce::Graphics& g) override;
  void resized() override;
  bool keyPressed(const juce::KeyPress& key) override;

  // TileDragHost
  void tileDragStart(GalleryTile& tile, const juce::MouseEvent& e) override;
  void tileDragMove(const juce::MouseEvent& e) override;
  void tileDragEnd(const juce::MouseEvent& e) override;
  void tileExtend(GalleryTile& tile) override;
  void tileSaveGroup(GalleryTile& tile) override;
  bool tileKey(GalleryTile& tile, const juce::KeyPress& key) override;

private:
  class Ghost;
  class Column;
  // Blocks next to each other in a lane, by their places in it.
  struct Run {
    ChainSide side;
    int first, last;
  };
  // The items of every lane, indexed by ChainSide.
  struct Lanes {
    std::array<std::vector<ChainItem>, kNumLanes> items;
    std::vector<ChainItem>& of(ChainSide side) { return items[static_cast<size_t>(side)]; }
    const std::vector<ChainItem>& of(ChainSide side) const { return items[static_cast<size_t>(side)]; }
    std::optional<ChainSide> sideOf(const std::string& id) const;
    const ChainItem* find(ChainSide side, const std::string& id) const;
  };
  // A branch or merge point: the dot that removes it (GalleryLane::
  // makeJunction) and, while that routing is set, where the rails meet, in
  // column coordinates: `x`, the shared lane's edge on the middle line and
  // each chain's edge on its row.
  struct Junction {
    std::unique_ptr<juce::Component> dot;
    std::optional<int> x;
    int sharedEdge = 0, leftEdge = 0, rightEdge = 0;
  };
  // Id of the ⌥-duplicate stand-in: the inert copy of the dragged block that
  // holds its home slot while the standard drag machinery runs untouched.
  static constexpr const char* kStandInId = "__duplicate-stand-in__";
  // Id of a pedal being carried in, which is not a block yet.
  static constexpr const char* kCarriedId = "__carried__";

  void chainChanged(const ChainState& state) override;
  void syncFromNative();
  void applyLanes();
  void describeTiles();
  void layoutColumn();
  GalleryLane& lane(ChainSide side) { return *laneViews_[static_cast<size_t>(side)]; }
  bool live(ChainSide side) const { return services_.chain.state().live(side); }
  // The lane before / after `side` in signal order that a tile stepping off
  // its end lands in (`home`: the chain to pick where there are two).
  std::optional<ChainSide> laneBefore(ChainSide side, ChainSide home) const;
  std::optional<ChainSide> laneAfter(ChainSide side, ChainSide home) const;
  // Routing dots follow the state; none while a drag is in flight.
  void applyRouting(bool interactive);
  // The keyboard focus is on a routing dot.
  bool routingFocused() const;
  void focusRouting(const Junction& point, const std::vector<std::string>& ahead);
  bool stereo() const { return live(ChainSide::right); }
  // The tile the room calls for; it holds still while one is dragged.
  void fitTile();
  void placeRail();

  // Drag machinery (pointer and keyboard share it).
  void beginSort(GalleryTile& tile, bool pointer);
  // Dragging near an edge of the bench scrolls it.
  void scrollUnder(juce::Point<int> overlayPos);
  // The lane a point of the column is over, and where a carried pedal there
  // would land: in a free slot, or before or after a block.
  ChainSide sideAt(juce::Point<int> at);
  Spot spotAt(juce::Point<int> at);
  // After a lane rebuild: hide the pointer-dragged tile's slot (the ghost
  // travels instead) or dim the keyboard-sorted tile in place.
  void markActive();
  void setDuplicateStandIn(bool on);
  void moveActiveTo(ChainSide side, int index);
  void commitSort();
  // Drop the drag state and return to native's lanes (a cancel, or the
  // tail of a commit).
  void finishSort();
  void saveScroll();

  // The run marked to be saved as a group, if both its ends are still there.
  std::optional<Run> markedRun() const;
  void mark(const std::string& from, const std::string& to);
  void placeRun();
  void openGroupDeck();

  Services& services_;
  int tile_ = 0;
  std::string selected_;
  std::string runFrom_, runTo_;  // where the marking began and where it is now
  Lanes native_, lanes_;
  bool dragging_ = false;
  std::string activeId_;
  ChainSide originSide_ = ChainSide::left;
  bool duplicating_ = false;
  bool keyboardSort_ = false;

  StereoPanRail rail_;
  std::unique_ptr<DragScroller> scroller_;
  std::unique_ptr<Column> column_;
  bool restorePending_ = true;
  std::array<std::unique_ptr<GalleryLane>, kNumLanes> laneViews_;  // by ChainSide
  Junction branchPoint_, mergePoint_;
  SplitKey split_;  // in the cable, under the branch point
  WordKey saveRun_{"SAVE GROUP", help::Key::groupSave};  // under the marked run
  std::unique_ptr<GroupDeck> deck_;
  std::unique_ptr<juce::Component> ghost_;
  std::optional<Spot> spot_;  // of the carried pedal
  juce::Point<int> grabOffset_;
};

}  // namespace t3k::ui
