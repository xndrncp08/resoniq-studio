// Tokens of the settings form language: keys and wells on raised section
// panels, amber switches, 15px/600 labels over 14px muted body copy. Every
// settings-style surface (the Settings takeover, System Settings, inline
// alerts) draws from here so the fields render identically.
#pragma once

#include <juce_graphics/juce_graphics.h>

#include "core/Fonts.h"
#include "core/Theme.h"

namespace t3k::ui::form {

// FIELD_BORDER: zinc-700.
inline const juce::Colour kFieldBorder{0xff3d3933};
// Between the rows of a section, and what a new section adds: the padding of
// the two panels that meet there and the space between them.
inline constexpr int kSectionGap = 26;
inline constexpr int kPanelPad = 22, kPanelGap = 14;
inline constexpr int kPanelLead = 2 * kPanelPad + kPanelGap - kSectionGap;
// Help line → control, and control → caption.
inline constexpr int kControlGap = 16;

inline constexpr float kFieldRadius = theme::kKeyCorner;
inline constexpr float kCardRadius = theme::kPanelCorner;
inline constexpr int kFieldPadY = 9, kFieldPadX = 14;
inline constexpr float kFieldPx = 14;
// A one-line outlined field's border-box height.
inline int fieldHeight() { return 2 * kFieldPadY + Fonts::normalLineHeight(kFieldPx) + 2; }

// The body's inherited font-size (index.css `font-size: 16rem`): a bare
// span in a plain div shares its line box with this strut.
inline constexpr float kBodyStrutPx = 16;

// sectionLabelStyle / descriptionStyle / captionStyle.
inline constexpr float kLabelPx = 15;
inline constexpr float kBodyPx = 14;
inline constexpr float kBodyLineHeight = 1.45f;
inline constexpr float kSmallPx = 12;

// PillToggle track colours.
inline const juce::Colour kToggleOn{0xffff9f2e};
inline const juce::Colour kToggleOff{0xff6f685f};
// Row hover fill on selectable lists (channel rows, MIDI inputs).
inline const juce::Colour kRowHover = juce::Colours::white.withAlpha(0.06f);
// Selected / hovered option fill in a dropdown.
inline const juce::Colour kOptionFill = juce::Colours::white.withAlpha(0.10f);

}  // namespace t3k::ui::form
