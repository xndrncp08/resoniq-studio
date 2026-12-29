#include "ToneImage.h"

#include <algorithm>
#include <cmath>

#include "core/Bitmap.h"
#include "core/GearGlyphs.h"
#include "core/Icons.h"
#include "core/Theme.h"

namespace t3k::ui {

ToneImage::ToneImage(ImageLoader& loader) : loader_(loader) {
  setInterceptsMouseClicks(false, false);
  setAccessible(false);  // artwork; the tile or card carries the name
  setOpaque(true);
}

namespace {
// The stored file a URL names: its last path segment, without the query.
juce::String fileName(const juce::String& url) {
  return url.upToFirstOccurrenceOf("?", false, false).fromLastOccurrenceOf("/", false, false);
}
}  // namespace

void ToneImage::setTone(const juce::String& imageUrl, const juce::String& gear, bool local) {
  gear_ = gear;
  local_ = local;
  if (imageUrl != url_) {
    // A new URL (tone swap / model switch) gets a fresh chance to load. The
    // same picture at another address (TONE3000 serves artwork from more
    // than one host: a stored tone can name one and the API another) stays
    // up until its copy arrives.
    const bool samePicture =
        image_.isValid() && fileName(imageUrl).isNotEmpty() && fileName(imageUrl) == fileName(url_);
    url_ = imageUrl;
    if (!samePicture) image_ = {};
    if (url_.isNotEmpty())
      loader_.load(url_, ImageLoader::kArtSide, request_, [this, samePicture](const juce::Image& image) {
        if (image.isValid() || !samePicture) image_ = image;
        base_ = {};
        repaint();
      });
    else
      request_.cancel();
  }
  base_ = {};
  repaint();
}

void ToneImage::setCornerRadius(float radius) {
  corner_ = radius;
  setOpaque(radius <= 0.0f);
  repaint();
}

void ToneImage::rebuildBase(float scale) {
  const int w = getWidth(), h = getHeight();
  if (w <= 0 || h <= 0) return;
  baseScale_ = scale;
  if (image_.isValid()) {
    base_ = bitmap::cover(image_, w, h, scale);
    return;
  }
  base_ = juce::Image(juce::Image::ARGB, static_cast<int>(std::ceil(w * scale)),
                      static_cast<int>(std::ceil(h * scale)), true);
  juce::Graphics g(base_);
  g.addTransform(juce::AffineTransform::scale(scale));
  const auto box = getLocalBounds().toFloat();
  g.setColour(theme::kSurface);
  g.fillRect(box);
  const auto size = static_cast<float>(juce::roundToInt(box.getWidth() * 0.4f));
  // A local file has a gear when it matches a TONE3000 tone or native could
  // infer one from it (see finishLocalToneLoad); otherwise the generic file
  // glyph, never svgFor's catalog default of an amp.
  Icons::draw(g, local_ && gear_.isEmpty() ? gear::kFileIcon : gear::svgFor(gear_),
              box.withSizeKeepingCentre(size, size), theme::kGray);
}

void ToneImage::paint(juce::Graphics& g) {
  const float scale = bitmap::pixelScale(g);
  if (!base_.isValid() || !juce::approximatelyEqual(scale, baseScale_)) rebuildBase(scale);
  if (!base_.isValid()) return;
  if (corner_ > 0.0f) {
    juce::Path clip;
    clip.addRoundedRectangle(getLocalBounds().toFloat(), corner_);
    g.reduceClipRegion(clip);
  }
  bitmap::draw(g, base_, getLocalBounds());
}

}  // namespace t3k::ui
