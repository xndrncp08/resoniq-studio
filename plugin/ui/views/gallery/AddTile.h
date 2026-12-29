// The insert slot: a socket on the lane's cable where the next piece is
// patched in; tape marks show its place on the bench under the pointer. Sortable so the insert point can be repositioned
// within its lane like any block. Also the drop zone for local .nam / IR
// .wav files.
#pragma once

#include "GalleryTile.h"

namespace t3k::ui {

class AddTile : public GalleryTile {
public:
  AddTile(Services& services, std::string blockId, int size);

  // Paste the copied block into this slot; unset while there's nothing valid
  // to paste (the action sheet shows Paste disabled).
  void setCanPaste(bool canPaste);

  std::function<void(const std::string& insertBlockId)> onAdd;
  std::function<void(const std::string& insertBlockId)> onPaste;

  void paint(juce::Graphics& g) override;

protected:
  void open() override;
  std::vector<ContextMenu::Item> menuItems() override;

private:
  bool canPaste_ = false;
};

}  // namespace t3k::ui
