#include "AddTile.h"

#include "GalleryGeometry.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

AddTile::AddTile(Services& services, std::string blockId, int size)
    : GalleryTile(services, std::move(blockId), size) {
  setHelpText(help::text(help::Key::addTile));
  setTitle("Add Tone");
  setRepaintsOnMouseActivity(true);
}

void AddTile::setCanPaste(bool canPaste) { canPaste_ = canPaste; }

void AddTile::open() {
  if (onAdd) onAdd(blockId());
}

std::vector<ContextMenu::Item> AddTile::menuItems() {
  std::vector<ContextMenu::Item> items{
      {"Paste", Icon::ClipboardPaste, help::Key::pasteBlock,
       [this] { if (onPaste) onPaste(blockId()); }, /*disabled=*/!canPaste_},
  };
  for (auto& item : localLoadItems()) items.push_back(std::move(item));
  return items;
}

void AddTile::paint(juce::Graphics& g) {
  const auto box = getLocalBounds().toFloat();
  if (dropArmed()) {
    paint::fill(g, box, gallery::kTileCorner, theme::kSurfaceRaised);
    paint::dashedBorder(g, box, gallery::kTileCorner, gallery::kFileDropBorder, gallery::kAddTileBorderWidth);
    const float s = gallery::kFileDropGlyphSize;
    Icons::draw(g, Icon::Upload, box.withSizeKeepingCentre(s, s), theme::kGray);
    return;
  }

  // The tape marks, one at each corner of the spot.
  const bool lit = isMouseOver(true) || travelling();
  constexpr float kArm = 16.0f, kTape = 3.0f;
  const auto spot = box.reduced(box.getWidth() * 0.14f);
  g.setColour(lit ? theme::kAmber : theme::kGray.withAlpha(0.55f));
  juce::RectangleList<float> tape;
  for (const float x : {spot.getX(), spot.getRight() - kTape})
    for (const float y : {spot.getY(), spot.getBottom() - kTape}) {
      const bool left = x == spot.getX(), top = y == spot.getY();
      tape.add(left ? x : spot.getRight() - kArm, y, kArm, kTape);
      tape.add(x, top ? y : spot.getBottom() - kArm, kTape, kArm);
    }
  g.fillRectList(tape);

  const int icon = gallery::plusIconSize(tileSize());
  const auto ring = box.withSizeKeepingCentre(static_cast<float>(icon), static_cast<float>(icon));
  Icons::draw(g, Icon::PlusCircle, ring, lit ? theme::kAmber : theme::kWhite, /*strokeWidth=*/1.0f);
}

}  // namespace t3k::ui
