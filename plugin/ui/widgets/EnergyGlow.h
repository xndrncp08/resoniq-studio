// A meter's level as light: colour by level, strength by presence, from the
// live meter only (no clip latch). The chain's cables and the pool under each
// piece of equipment take the colour and alpha; the browser's cards draw it
// as an inset glow screen-blended into their artwork.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

#include "core/MeterScale.h"
#include "services/MeterStore.h"

namespace t3k::ui {

struct Glow {
  juce::Colour colour;
  float blur = 0;   // px the falloff reaches into the box
  float alpha = 0;  // peak strength at the edge (0 = no glow)

  bool operator==(const Glow& o) const {
    return colour == o.colour && juce::exactlyEqual(blur, o.blur) && juce::exactlyEqual(alpha, o.alpha);
  }
  bool operator!=(const Glow& o) const { return !(*this == o); }

  // Screen-blend the inset glow into `image` (ARGB, rasterised at
  // `pixelScale` device pixels per logical px): result = base + (1 - base)
  // · colour · falloff(d), where d is the distance to the nearest edge and
  // the falloff is the blurred edge of an inset shadow (half strength at
  // the edge, none `blur` logical px in). The edge is the rounded rectangle
  // of `cornerRadius` logical px the image is clipped to, so the glow turns
  // the corners with it (the web's box-shadow followed border-radius).
  void compositeInto(juce::Image& image, float pixelScale, float cornerRadius = 0.0f) const;
};

class EnergyGlow : private MeterStore::Listener {
public:
  static constexpr float kBlurMin = 2.0f;
  static constexpr float kBlurMax = 18.0f;
  static constexpr float kOpacity = 0.75f;

  EnergyGlow(MeterStore& meters, juce::String id);
  ~EnergyGlow() override;

  Glow glow() const;
  std::function<void()> onChange;

private:
  void meterChanged(const juce::String& id) override;

  MeterStore& meters_;
  juce::String id_;
  float level_ = MeterStore::kFloorDb;
};

}  // namespace t3k::ui
