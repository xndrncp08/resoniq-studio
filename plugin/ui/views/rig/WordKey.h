// A key with a word on it, or a number: lit while what it stands for is on.
#pragma once

#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/Clickable.h"

namespace t3k::ui {

class WordKey : public Clickable {
public:
  WordKey(const juce::String& word, help::Key help, juce::Font font = Fonts::panel(9.0f)) : Clickable(word), font_(font) {
    setHelpText(help::text(help));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
  }
  int widthFor() const { return juce::roundToInt(juce::GlyphArrangement::getStringWidth(font_, getButtonText())) + 20; }
  void setLit(bool lit) {
    setToggleable(true);
    setToggleState(lit, juce::dontSendNotification);
    repaint();
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const auto box = getLocalBounds().toFloat();
    const float alpha = isEnabled() ? 1.0f : theme::kDisabledOpacity;
    paint::key(g, box, {over && isEnabled(), down, getToggleState()}, 4.0f);
    paint::text(g, getButtonText(), getLocalBounds().translated(0, down ? 1 : 0), font_,
                (getToggleState() ? theme::kAmber : over ? theme::kWhite : theme::kTitanium).withMultipliedAlpha(alpha), juce::Justification::centred);
    if (hasKeyboardFocus(false)) paint::border(g, box, 4.0f, theme::kWhite);
  }

private:
  const juce::Font font_;
};

}  // namespace t3k::ui
