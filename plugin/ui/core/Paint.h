// Small drawing helpers that encode the CSS box conventions the web UI used
// (inside borders, rounded fills, ellipsised single-line text) so every
// component paints them the same way.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>

#include "Design.h"
#include "Fonts.h"
#include "Theme.h"

namespace t3k::ui::paint {

// Rounded fill of the whole box.
inline void fill(juce::Graphics& g, juce::Rectangle<float> box, float radius, juce::Colour colour) {
  g.setColour(colour);
  if (radius <= 0.0f)
    g.fillRect(box);
  else
    g.fillRoundedRectangle(box, radius);
}

// CSS `border: Npx solid` on a border-box: the stroke sits fully inside.
inline void border(juce::Graphics& g, juce::Rectangle<float> box, float radius, juce::Colour colour,
                   float width = 1.0f) {
  g.setColour(colour);
  const auto inner = box.reduced(width * 0.5f);
  if (radius <= 0.0f)
    g.drawRect(box, width);
  else
    g.drawRoundedRectangle(inner, std::max(0.0f, radius - width * 0.5f), width);
}

// CSS `border: Npx dashed` on a border-box: Chromium draws dashes 3× the
// width long with equal gaps; the stroke sits fully inside the box.
inline void dashedBorder(juce::Graphics& g, juce::Rectangle<float> box, float radius,
                         juce::Colour colour, float width) {
  juce::Path outline;
  outline.addRoundedRectangle(box.reduced(width / 2), std::max(0.0f, radius - width / 2));
  const float dash[] = {width * 3, width * 3};
  juce::Path dashed;
  juce::PathStrokeType(width).createDashedStroke(dashed, outline, dash, 2);
  g.setColour(colour);
  g.fillPath(dashed);
}

// A key: the one shape of whatever is pressed, a cap standing a little proud
// of the panel. A lit one is on.
struct KeyLook {
  bool over = false, down = false, lit = false;
};
inline void key(juce::Graphics& g, juce::Rectangle<float> box, KeyLook look, float radius = theme::kKeyCorner) {
  const auto cap = box.reduced(0.5f).withTrimmedBottom(1.0f).translated(0, look.down ? 1.0f : 0.0f);
  g.setColour(theme::kBlack.withAlpha(0.6f));  // the gap it sits in
  g.fillRoundedRectangle(box, radius + 0.5f);
  const float lift = look.down ? -0.10f : look.over ? 0.10f : 0.0f;
  auto top = juce::Colour(0xff35302a), foot = juce::Colour(0xff221f1b);
  if (look.lit) {
    top = top.interpolatedWith(theme::kAmber, 0.20f);
    foot = foot.interpolatedWith(theme::kAmber, 0.12f);
  }
  g.setGradientFill(juce::ColourGradient::vertical(top.brighter(lift), cap.getY(), foot.brighter(lift), cap.getBottom()));
  g.fillRoundedRectangle(cap, radius);
  if (look.lit) {
    border(g, cap, radius, theme::kAmber.withAlpha(0.65f));
  } else {
    g.setColour(theme::kWhite.withAlpha(look.over ? 0.22f : 0.14f));
    g.fillRect(cap.withHeight(1.0f).reduced(radius * 0.8f, 0));
  }
}

// A well let into the panel, for text fields and the tracks of switches.
inline void well(juce::Graphics& g, juce::Rectangle<float> box, float radius = theme::kKeyCorner) {
  g.setColour(juce::Colour(0xff0a0908));
  g.fillRoundedRectangle(box, radius);
  border(g, box, radius, theme::kWhite.withAlpha(0.10f));
}

// Single line of text, ellipsised when too wide (CSS text-overflow: ellipsis).
inline void text(juce::Graphics& g, const juce::String& s, juce::Rectangle<int> area,
                 const juce::Font& font, juce::Colour colour,
                 juce::Justification just = juce::Justification::centredLeft) {
  g.setFont(font);
  g.setColour(colour);
  g.drawText(s, area, just, true);
}

// A panel's or a module's name: small expanded capitals.
inline void panelHeading(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& name,
                         juce::Justification just = juce::Justification::centredLeft) {
  text(g, name.toUpperCase(), area, Fonts::panel(10.0f), theme::kMuted, just);
}

// One line of text in a CSS line box `lineHeightPx` tall whose top is at
// `lineTop`: the baseline lands where Blink puts it (Fonts::cssBaseline) and
// the text is ellipsised at a character boundary to fit `width`
// (white-space: nowrap; text-overflow: ellipsis). Returns the drawn width.
inline float cssLine(juce::Graphics& g, const juce::String& s, float x, float lineTop, float lineHeightPx,
                     float width, const juce::Font& font, juce::Colour colour,
                     juce::Justification just = juce::Justification::left) {
  static const juce::String ellipsis = juce::String::fromUTF8("\xe2\x80\xa6");
  juce::String text = s;
  float textW = juce::GlyphArrangement::getStringWidth(font, text);
  if (textW > width) {
    while (text.isNotEmpty() && juce::GlyphArrangement::getStringWidth(font, text + ellipsis) > width)
      text = text.dropLastCharacters(1);
    text += ellipsis;
    textW = juce::GlyphArrangement::getStringWidth(font, text);
  }
  if (just.testFlags(juce::Justification::horizontallyCentred)) x += (width - textW) / 2;
  else if (just.testFlags(juce::Justification::right)) x += width - textW;
  g.setColour(colour);
  g.setFont(font);
  g.drawSingleLineText(text, design::snap(x), design::snap(lineTop + Fonts::cssBaseline(font, lineHeightPx)));
  return textW;
}

// `.cap-trim` text (text-box: trim-both cap alphabetic): the glyphs' cap
// height, not the line box, is what centres vertically. `px` is the CSS
// font size.
inline void capText(juce::Graphics& g, const juce::String& s, juce::Rectangle<float> area,
                    const juce::Font& font, float px, juce::Colour colour,
                    juce::Justification just = juce::Justification::centred) {
  const float cap = px * Fonts::capHeight(font);
  const float baseline = area.getCentreY() + cap / 2.0f;
  const float width = juce::GlyphArrangement::getStringWidth(font, s);
  float x = area.getX();
  if (just.testFlags(juce::Justification::horizontallyCentred)) x = area.getCentreX() - width / 2;
  else if (just.testFlags(juce::Justification::right)) x = area.getRight() - width;
  g.setFont(font);
  g.setColour(colour);
  g.drawSingleLineText(s, design::snap(x), design::snap(baseline));
}

// Draw an SVG-derived drawable fitted by its viewBox, the way <img>/<svg>
// sizing works. Drawable::drawWithin fits the *painted* bounds instead, which
// blows a 6x12 chevron path up to fill a 16px icon box.
inline void svg(juce::Graphics& g, const juce::Drawable& drawable, juce::Rectangle<float> box,
                float opacity = 1.0f) {
  auto content = drawable.getDrawableBounds();
  if (auto* composite = dynamic_cast<const juce::DrawableComposite*>(&drawable))
    if (!composite->getContentArea().isEmpty()) content = composite->getContentArea();
  drawable.draw(g, opacity, juce::RectanglePlacement(juce::RectanglePlacement::centred)
                                .getTransformToFit(content, box));
}

// A hairline (1px) horizontal rule at `y`, spanning `x0..x1`.
inline void hairlineH(juce::Graphics& g, float x0, float x1, float y, juce::Colour colour) {
  g.setColour(colour);
  g.fillRect(juce::Rectangle<float>(x0, y, x1 - x0, 1.0f));
}

// Gutter fades over a horizontally scrolled row: `colour` to transparent
// across `width` at both edges of `area`. The fades overhang the outer edge
// by a design px so no subpixel strip shows past them at fractional UI
// scales.
inline void edgeFades(juce::Graphics& g, juce::Rectangle<float> area, float width, juce::Colour colour) {
  const auto clear = colour.withAlpha(0.0f);
  const float w = width + 1;
  g.setGradientFill(juce::ColourGradient(colour, area.getX() - 1, 0, clear, area.getX() + width, 0, false));
  g.fillRect(juce::Rectangle<float>(area.getX() - 1, area.getY(), w, area.getHeight()));
  g.setGradientFill(juce::ColourGradient(colour, area.getRight() + 1, 0, clear, area.getRight() - width, 0, false));
  g.fillRect(juce::Rectangle<float>(area.getRight() - width, area.getY(), w, area.getHeight()));
}

// Scroll fades over a vertically scrolled list: rows slide under the edge
// through `colour`, a solid band right at the edge (a fifth of the band),
// then a fade that starts steep (alpha (1-t)^1.5) so they read as gone
// before they reach it. `above` / `below`: there is content scrolled past
// that edge.
inline void scrollFade(juce::Graphics& g, juce::Rectangle<float> band, bool solidAtTop, juce::Colour colour) {
  constexpr float kSolid = 0.2f, kPower = 1.5f;
  const float edge = solidAtTop ? band.getY() : band.getBottom();
  const float far = solidAtTop ? band.getBottom() : band.getY();
  auto fade = juce::ColourGradient::vertical(colour, edge, colour.withAlpha(0.0f), far);
  fade.addColour(kSolid, colour);
  for (const float t : {0.25f, 0.5f, 0.75f})
    fade.addColour(kSolid + t * (1 - kSolid), colour.withMultipliedAlpha(std::pow(1 - t, kPower)));
  g.setGradientFill(fade);
  g.fillRect(band);
}

inline void scrollFades(juce::Graphics& g, juce::Rectangle<float> view, float height, bool above, bool below,
                        juce::Colour colour) {
  if (above) scrollFade(g, view.withHeight(height), /*solidAtTop=*/true, colour);
  if (below) scrollFade(g, view.withTop(view.getBottom() - height), /*solidAtTop=*/false, colour);
}

}  // namespace t3k::ui::paint
