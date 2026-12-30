#include "Brand.h"

#include "Paint.h"
#include "UiBinaryData.h"

namespace t3k::ui {

namespace {
std::unique_ptr<juce::Drawable> parse(const char* data, int size) {
  auto drawable = juce::Drawable::createFromImageData(data, static_cast<size_t>(size));
  jassert(drawable != nullptr);
  return drawable;
}
}  // namespace

const juce::Drawable& Brand::mark() {
  static const auto d = parse(UiBinaryData::t3kmark_svg, UiBinaryData::t3kmark_svgSize);
  return *d;
}

void Brand::drawStudioMark(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour colour, float apart) {
  // One plate; the other is the same shape turned half round.
  static const auto plate =
      juce::Drawable::parseSVGPath("M40-176C-60-179-190-118-190-21C-190 17-180 38-162 38C-150 38-140 36-130 33L100-36C62-45 40-75 40-125Z");
  constexpr juce::Point<float> kSeam(182.0f, -54.6f);  // half the mark's width along the seam
  auto half = plate;
  half.applyTransform(juce::AffineTransform::translation(kSeam * -apart));
  auto mark = half;
  mark.addPath(half, juce::AffineTransform::rotation(juce::MathConstants<float>::pi));
  g.setColour(colour);
  g.fillPath(mark, juce::AffineTransform::scale(box.getWidth() / 380.0f).translated(box.getCentreX(), box.getCentreY()));
}

void Brand::drawMark(juce::Graphics& g, juce::Rectangle<float> box) {
  paint::svg(g, mark(), box);
}

}  // namespace t3k::ui
