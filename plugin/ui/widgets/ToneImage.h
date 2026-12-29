// Tone artwork with recovery (port of GearIcon.tsx ToneImage): the image
// URL when it loads, otherwise the gear glyph centred on SURFACE (missing
// artwork, or the fetch failed: offline / tone3000.com down). A local file
// shows the artwork of the TONE3000 tone it matches (ToneIdentity), else its
// folder's cover image (ToneSummary::artwork); without either, it shows the
// gear glyph when a gear is known (the matched tone's, or the one native
// inferred from the .nam metadata or a cab-length IR), else a file glyph.
// Fills its bounds like a cover-fit <img>.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "services/ImageLoader.h"

namespace t3k::ui {

class ToneImage : public juce::Component {
public:
  explicit ToneImage(ImageLoader& loader);

  void setTone(const juce::String& imageUrl, const juce::String& gear, bool local);
  // Clip to rounded corners (the tile's overflow: hidden face).
  void setCornerRadius(float radius);

  void paint(juce::Graphics& g) override;
  void resized() override { base_ = {}; }

private:
  // The cover-fitted art (or SURFACE + glyph) rasterised once at this size
  // and pixel scale.
  void rebuildBase(float scale);

  ImageLoader& loader_;
  ImageLoader::Request request_;
  juce::String url_, gear_;
  bool local_ = false;
  float corner_ = 0.0f;
  juce::Image image_;
  juce::Image base_;
  float baseScale_ = 0.0f;
};

}  // namespace t3k::ui
