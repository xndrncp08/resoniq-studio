#include "Fonts.h"

#include "UiBinaryData.h"

namespace t3k::ui {

namespace {

// Typefaces are heavyweight and immutable: build each once per cache
// lifetime (see Fonts::Cache for why that is not "per process").
juce::Typeface::Ptr embedded(const char* data, int size) {
  return juce::Typeface::createSystemTypefaceFor(data, static_cast<size_t>(size));
}

juce::Typeface::Ptr& lazily(juce::Typeface::Ptr& slot, const char* data, int size) {
  if (slot == nullptr) slot = embedded(data, size);
  return slot;
}

}  // namespace

juce::Font Fonts::sans(float px, bool bold, bool italic) {
  struct Face { const char* data; int size; };
  static const Face kFaces[] = {
      {UiBinaryData::ArchivoRegular_ttf, UiBinaryData::ArchivoRegular_ttfSize},
      {UiBinaryData::ArchivoSemiBold_ttf, UiBinaryData::ArchivoSemiBold_ttfSize},
      {UiBinaryData::ArchivoItalic_ttf, UiBinaryData::ArchivoItalic_ttfSize},
  };
  Hold cache;
  const int i = italic ? 2 : bold ? 1 : 0;
  return juce::Font(juce::FontOptions(lazily(cache->sans[i], kFaces[i].data, kFaces[i].size)).withPointHeight(px));
}

juce::Font Fonts::mono(float px, bool bold) {
  Hold cache;
  auto& face = bold ? lazily(cache->mono[1], UiBinaryData::MartianMonoSemiBold_ttf, UiBinaryData::MartianMonoSemiBold_ttfSize)
                    : lazily(cache->mono[0], UiBinaryData::MartianMonoRegular_ttf, UiBinaryData::MartianMonoRegular_ttfSize);
  // Drawn a little smaller: its lower case is much taller than Archivo's.
  return juce::Font(juce::FontOptions(face).withPointHeight(px * 0.88f));
}

juce::Font Fonts::panel(float px) {
  Hold cache;
  return tracked(juce::Font(juce::FontOptions(lazily(cache->panel, UiBinaryData::ArchivoExpanded_ttf,
                                                     UiBinaryData::ArchivoExpanded_ttfSize)).withPointHeight(px)), 0.06f);
}

juce::Font Fonts::tracked(const juce::Font& font, float em) {
  // withExtraKerningFactor is relative to the JUCE height; CSS em is relative
  // to the point size.
  return font.withExtraKerningFactor(em * font.getHeightToPointsFactor());
}

}  // namespace t3k::ui
