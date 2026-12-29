// A row of tabs: expanded lettering, with a lamp under the one that is up.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

#include "AccessibleGroup.h"
#include "Clickable.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Theme.h"

namespace t3k::ui {

template <typename Id>
class LampTabs : public a11y::AccessibleGroup {
public:
  static constexpr int kHeight = 36, kPadX = 13, kPadTight = 7;
  struct Item {
    Id id;
    const char* label;
    help::Key help;
  };

  LampTabs(const juce::String& title, const std::vector<Item>& items) : AccessibleGroup(title) {
    for (const auto& item : items) {
      auto tab = std::make_unique<Tab>(item);
      tab->onClick = [this, id = item.id] { if (onSelect) onSelect(id); };
      addAndMakeVisible(*tab);
      tabs_.push_back(std::move(tab));
    }
    setTight(false);
    show(items.front().id);
  }

  // Closer together, where there is no room.
  void setTight(bool tight) { setSize(place(tight), kHeight); }
  int widthFor(bool tight) const {
    int width = 0;
    for (const auto& tab : tabs_) width += tab->textWidth + 2 * (tight ? kPadTight : kPadX);
    return width;
  }

  void show(Id id) {
    for (auto& tab : tabs_) tab->setToggleState(tab->id == id, juce::dontSendNotification);
  }
  std::function<void(Id)> onSelect;

private:
  struct Tab : Clickable {
    static constexpr float kFontPx = 11.0f;

    explicit Tab(const Item& item)
        : id(item.id),
          text(juce::String(item.label).toUpperCase()),
          textWidth(juce::roundToInt(juce::GlyphArrangement::getStringWidth(Fonts::panel(kFontPx), text))) {
      setTitle(item.label);
      setHelpText(help::text(item.help));
      setToggleable(true);
      setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void paintButton(juce::Graphics& g, bool over, bool) override {
      const bool on = getToggleState();
      const auto box = getLocalBounds().toFloat();
      g.setColour(on || over ? theme::kWhite : theme::kGray);
      g.setFont(Fonts::panel(kFontPx));
      g.drawText(text, box, juce::Justification::centred, false);
      if (!on) return;
      const auto lamp = juce::Rectangle<float>(16.0f, 2.0f).withCentre({box.getCentreX(), box.getBottom() - 4.0f});
      g.setColour(theme::kAmber.withAlpha(0.25f));
      g.fillRoundedRectangle(lamp.expanded(3.0f, 2.5f), 3.5f);
      g.setColour(theme::kAmber);
      g.fillRoundedRectangle(lamp, 1.0f);
    }

    const Id id;
    const juce::String text;
    const int textWidth;
  };

  int place(bool tight) {
    int x = 0;
    for (auto& tab : tabs_) {
      tab->setBounds(x, 0, tab->textWidth + 2 * (tight ? kPadTight : kPadX), kHeight);
      x = tab->getRight();
    }
    return x;
  }

  std::vector<std::unique_ptr<Tab>> tabs_;
};

}  // namespace t3k::ui
