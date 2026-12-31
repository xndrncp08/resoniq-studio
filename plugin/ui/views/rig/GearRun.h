// Neighbouring blocks side by side and cabled, as a group holds them: on the
// shelf, and in the hand on the way to the bench.
#pragma once

#include <vector>

#include "core/Equipment.h"
#include "views/gallery/Cable.h"
#include "widgets/Hardware.h"

namespace t3k::ui::gear_run {

inline constexpr float kGap = 12.0f;

// The gear standing on the area's lower edge, in the middle, as tall as the
// area unless that is too wide for it.
inline void draw(juce::Graphics& g, const std::vector<ChainItem>& gear, juce::Rectangle<float> area, bool on) {
  if (gear.empty()) return;
  const float tall = area.getHeight();
  std::vector<juce::Rectangle<float>> boxes;
  float width = 0;
  for (const auto& item : gear) {
    boxes.push_back(equipment::fit(hardware::shotFor(item), {0, 0, tall * 1.2f, tall}, juce::Justification::centredBottom));
    width += boxes.back().getWidth();
  }
  const float gaps = kGap * static_cast<float>(gear.size() - 1);
  const float scale = juce::jmin(1.0f, juce::jmax(0.0f, area.getWidth() - gaps) / width);
  float x = area.getCentreX() - (width * scale + gaps) / 2;
  for (auto& box : boxes) {
    box = juce::Rectangle<float>(x, area.getBottom() - box.getHeight() * scale, box.getWidth() * scale, box.getHeight() * scale);
    x = box.getRight() + kGap;
  }
  const float y = area.getBottom() - tall * scale * 0.45f;
  for (size_t i = 1; i < boxes.size(); ++i)
    gallery::drawCable(g, gallery::cablePath({boxes[i - 1].getRight() - 3, y}, {boxes[i].getX() + 3, y}, y + 5, false), {});
  for (size_t i = 0; i < boxes.size(); ++i) hardware::draw(g, gear[i], boxes[i], on);
}

}  // namespace t3k::ui::gear_run
