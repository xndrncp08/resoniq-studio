#include "AddTile.h"

#include "Cable.h"
#include "GalleryGeometry.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

AddTile::AddTile(Services& services, std::string blockId, int size)
    : GalleryTile(services, std::move(blockId), size) {
  setHelpText(help::text(help::Key::addTile));
  setTitle("Add tone or pedal");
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

  const bool lit = isMouseOver(true) || travelling() || hasKeyboardFocus(false);
  if (lit) {
    // Where the gear would stand, marked with tape at its corners.
    constexpr float kArm = 14.0f, kTape = 3.0f;
    const auto spot = box.withTrimmedBottom(static_cast<float>(gallery::kFoot)).reduced(6.0f, box.getHeight() * 0.12f);
    g.setColour(theme::kAmber.withAlpha(0.8f));
    juce::RectangleList<float> tape;
    for (const bool left : {true, false})
      for (const bool top : {true, false}) {
        const float x = left ? spot.getX() : spot.getRight(), y = top ? spot.getY() : spot.getBottom();
        tape.add(left ? x : x - kArm, top ? y : y - kTape, kArm, kTape);
        tape.add(left ? x : x - kTape, top ? y : y - kArm, kTape, kArm);
      }
    g.fillRectList(tape);
  }
  const float socket = gallery::socketSize(tileSize());
  gallery::drawSocket(g, box.withSizeKeepingCentre(socket, socket), lit);
}

}  // namespace t3k::ui
