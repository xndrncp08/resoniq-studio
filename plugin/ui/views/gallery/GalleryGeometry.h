// The bench's measurements: how large a tile the room allows, the gaps the
// cables run in, the ledge the gear stands on, and the plus ring's geometry.
#pragma once

#include <juce_graphics/juce_graphics.h>

namespace t3k::ui::gallery {

// A piece of gear has a square tile that grows with the bench. The first use
// of more room is more gear at the usual size; once the whole rig is in view
// the gear grows. Steps keep the pictures from being resampled for every
// pixel of a resize.
inline constexpr int kTileLeast = 144, kTileUsual = 184, kTileMost = 400, kTileStep = 8;
// A free spot is a socket to patch into: as tall, but this much of the width.
inline constexpr float kSpotShare = 0.5f;
inline int slotWidth(bool spot, int tile) { return spot ? juce::roundToInt(tile * kSpotShare) : tile; }
// Gap between tiles: the visible run of each connector line.
inline constexpr int kTileGap = 24;
// The gap at a branch or merge point, where the rails of three lanes meet.
inline constexpr int kJunctionGap = 2 * kTileGap;
// Vertical gap between the two stereo lanes.
inline constexpr int kLaneGap = 16;
// Bench above and below the lanes.
inline constexpr int kBenchPad = 12;
// The ledge: the lip across a tile's foot carries its name, the gear stands
// a little back from it on the board.
inline constexpr int kLip = 38, kStandBack = 8;
inline constexpr int kFoot = kLip + kStandBack;  // of a tile, under the gear
inline constexpr float kLipShare = 0.57f;         // of the ledge picture's height
// Bench past the first and last tile.
inline constexpr int kBenchEnd = 32;
inline constexpr float kTileCorner = 7.0f;
// Add tile's dashed border, and the green one an OS file drag arms.
inline constexpr float kAddTileBorderWidth = 2.0f;
inline const juce::Colour kAddTileBorder = juce::Colour(153, 146, 138).withAlpha(0.65f);
inline const juce::Colour kFileDropBorder = juce::Colour(255, 159, 46).withAlpha(0.6f);
inline constexpr int kFileDropGlyphSize = 36;
// Design-px of travel before a drag engages, so tap/click stays a click.
inline constexpr int kDragDistance = 6;
// Opacity of the tile while it travels with the pointer.
inline constexpr float kDragGhostOpacity = 0.75f;

// The tile for a rig of `slots` tile widths side by side in `rows`; `taken`
// is the width the gaps and margins use.
inline int tileFor(juce::Point<int> room, int rows, float slots, int taken) {
  const int tall = (room.y - 2 * kBenchPad - (rows - 1) * kLaneGap) / rows;
  const int wide = static_cast<int>(static_cast<float>(room.x - taken) / juce::jmax(1.0f, slots));
  const int tile = juce::jlimit(kTileLeast, kTileMost, juce::jmin(tall, juce::jmax(kTileUsual, wide)));
  return tile / kTileStep * kTileStep;
}

// The socket in a free spot.
inline float socketSize(int tile) { return juce::jlimit(34.0f, 56.0f, static_cast<float>(tile) * 0.19f); }

}  // namespace t3k::ui::gallery
