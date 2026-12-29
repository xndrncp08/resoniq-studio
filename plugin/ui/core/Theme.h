// Studio's palette: graphite, titanium, warm ivory, and amber instrument
// light. Amber always means a live signal or an active state, never
// decoration. Every colour and size literal in the UI comes from here.
#pragma once

#include <juce_graphics/juce_graphics.h>

namespace t3k::ui::theme {

// Lucide / custom glyph size inside ICON_BOX_SIZE chrome boxes.
inline constexpr int kIconSize = 14;
// Square hit-target for icon buttons beside knobs and in card headers.
inline constexpr int kIconBoxSize = 20;
// Corner radius for every icon/text chrome box.
inline constexpr float kIconBoxRadius = 2.0f;
// Height for text chrome (EQ, PRE, LITE/FULL segments).
inline constexpr int kTextBoxHeight = 20;

// The two knob footprints; every knob is one of these.
inline constexpr int kKnobSizePrimary = 48;
inline constexpr int kKnobSizeSecondary = 36;

// The one dim applied to every disabled/off control (`.ui-off`).
inline constexpr float kDisabledOpacity = 0.45f;

// Knob-to-label gap.
inline constexpr int kKnobLabelGap = 8;

// Vertical lift for a chrome icon box in a bottom-aligned faceplate row: from
// the label baseline up to the centre of a secondary knob.
inline constexpr int faceplateChromeLift(int secondaryKnobSize) {
  return -(kKnobLabelGap + 14 + secondaryKnobSize / 2 - kIconBoxSize / 2);
}

// Active, armed, sounding.
inline const juce::Colour kAmber{0xffff9f2e};
// Clipping, errors, destructive actions. Rare on purpose.
inline const juce::Colour kAlert{0xfff0563a};
// The tuner's centre: the lamp at its whitest.
inline const juce::Colour kInTune{0xfffff3d9};
// Inline doc / "Learn More" links in settings.
inline const juce::Colour kLink{0xffffbe73};

// Lettering and glyphs on dark, and lettering on amber.
inline const juce::Colour kWhite{0xfff2eadb};
inline const juce::Colour kBlack{0xff0c0b0a};

// Bare metal: sockets, junctions, idle meters.
inline const juce::Colour kTitanium{0xffb9b2a6};

// Ivory at falling strengths: muted text, secondary labels,
// pressed/active fill.
inline const juce::Colour kMuted = juce::Colour(240, 230, 212).withAlpha(0.60f);
inline const juce::Colour kSubtle = juce::Colour(240, 230, 212).withAlpha(0.40f);
inline const juce::Colour kHighlight = juce::Colour(240, 230, 212).withAlpha(0.13f);
// Disabled/idle icon gray.
inline const juce::Colour kGray{0xff99928a};
// Hairline used by every card/section/segment border (1px).
inline const juce::Colour kBorder = juce::Colour(214, 200, 176).withAlpha(0.16f);
// Card body background / raised chrome.
inline const juce::Colour kSurface{0xff161513};
inline const juce::Colour kSurfaceRaised{0xff201e1b};
// Shared fill behind LITE/FULL and the EQ view switcher.
inline const juce::Colour kSegmentedTrack = juce::Colour(214, 200, 176).withAlpha(0.12f);
// Floating panels (popovers, menus, the image deck): hairline border, tight
// corners like a machined cover plate.
inline const juce::Colour kPanelBg{0xff191816};
inline constexpr float kPanelCorner = 7.0f;
// Whatever is pressed, and the wells things are typed into (paint::key, well).
inline constexpr float kKeyCorner = 5.0f;

}  // namespace t3k::ui::theme
