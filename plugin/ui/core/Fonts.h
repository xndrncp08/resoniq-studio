// Studio's typefaces, all embedded (OFL, licences beside the files): Archivo
// for text, its expanded cut for panel lettering, Martian Mono for figures.
// Sizes are em heights, not JUCE's ascent + descent height.
#pragma once

#include <juce_graphics/juce_graphics.h>

#include <cmath>

namespace t3k::ui {

struct Fonts {
  // The embedded typefaces, built lazily and kept for reuse (parsing a TTF
  // is heavyweight). Same lifetime rule as equipment::Hold: on Windows a
  // typeface holds DirectWrite/Direct2D factories, so this must not be a
  // process-lifetime static that the CRT would destroy inside DllMain when
  // the host unloads the module. It is a SharedResourcePointer resource
  // that every editor holds instead; sans()/mono() take a short-lived hold
  // of their own. Message thread only.
  struct Cache {
    juce::Typeface::Ptr sans[3];  // regular, semibold, italic
    juce::Typeface::Ptr mono[2];  // regular, semibold
    juce::Typeface::Ptr panel;
  };
  using Hold = juce::SharedResourcePointer<Cache>;

  // There is no semibold italic: italic wins.
  static juce::Font sans(float px, bool bold = false, bool italic = false);
  static juce::Font mono(float px, bool bold = false);
  // Engraved panel lettering: expanded, set in capitals, slightly tracked.
  static juce::Font panel(float px);

  // Capital height in em, for centring capitals optically.
  static float capHeight(const juce::Font& font) {
    return font.getTypefaceName().contains("Mono") ? 0.80f : 0.686f;
  }

  // CSS `letter-spacing: Xem` → JUCE extra kerning factor.
  static juce::Font tracked(const juce::Font& font, float em);

  // Rendered width of a single line.
  static float width(const juce::Font& font, const juce::String& text) {
    return juce::GlyphArrangement::getStringWidth(font, text);
  }

  // CSS `line-height: normal`, the way Blink sizes it: ascent, descent and
  // the face's line gap each rounded to whole pixels. JUCE doesn't expose
  // the gap, so callers pass it in em (0 for both faces here).
  static int normalLineHeight(const juce::Font& font, float lineGapEm = 0) {
    return juce::roundToInt(font.getAscent()) + juce::roundToInt(font.getDescent()) +
           juce::roundToInt(font.getHeightInPoints() * lineGapEm);
  }
  // Archivo body copy at `px`.
  static int normalLineHeight(float px) {
    return juce::roundToInt(px * 0.878f) + juce::roundToInt(px * 0.210f);
  }

  // Where Blink puts the baseline inside a line box of `lineHeightPx`:
  // ascent and descent rounded to whole pixels, the half-leading that
  // centres them floored. Centring the exact metrics instead lands text ~1px low.
  static float cssBaseline(const juce::Font& font, float lineHeightPx) {
    const float ascent = std::round(font.getAscent());
    const float descent = std::round(font.getDescent());
    return std::floor((lineHeightPx - (ascent + descent)) * 0.5f) + ascent;
  }
};

}  // namespace t3k::ui
