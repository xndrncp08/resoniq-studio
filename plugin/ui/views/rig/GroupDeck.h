// Naming a marked run of blocks as it is saved to the library's groups.
#pragma once

#include <functional>

#include "WordKey.h"
#include "services/Services.h"
#include "widgets/Popover.h"
#include "widgets/TextField.h"

namespace t3k::ui {

class GroupDeck : public Popover {
public:
  static constexpr int kWidth = 300, kHeight = 46;

  GroupDeck(Services& services, const juce::String& name, const std::string& first, const std::string& last)
      : services_(services), first_(first), last_(last) {
    setTitle("Save group");
    name_.setAccessibleLabel("Group name");
    name_.setPlaceholder("Group name");
    name_.setFontSize(13.0f);
    name_.setCornerRadius(theme::kKeyCorner);
    name_.setPadding(5, 10, 10);
    name_.setBackground(juce::Colour(0xff0a0908));
    name_.setBorder(theme::kBorder);
    name_.setText(name);
    name_.onEnter = [this] { save(); };
    name_.onEscape = [this] { later([this] { dismiss(); }); };
    save_.onClick = [this] { save(); };
    addAndMakeVisible(name_);
    addAndMakeVisible(save_);
    setSize(kWidth, kHeight);
  }

  std::function<void()> onSaved;
  void focusName() { name_.focus(); }

  void resized() override {
    auto area = getLocalBounds().reduced(10);
    save_.setBounds(area.removeFromRight(save_.widthFor()).withSizeKeepingCentre(save_.widthFor(), 24));
    area.removeFromRight(8);
    name_.setBounds(area);
  }
  void paint(juce::Graphics& g) override {
    paint::fill(g, getLocalBounds().toFloat(), theme::kPanelCorner, theme::kPanelBg);
    paint::border(g, getLocalBounds().toFloat(), theme::kPanelCorner, theme::kBorder);
  }

private:
  // The deck goes from under the control that asks for it.
  void later(std::function<void()> then) {
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<GroupDeck>(this), then = std::move(then)] {
      if (safe != nullptr) then();
    });
  }
  void save() {
    if (name_.text().trim().isEmpty()) return name_.focus();
    later([this] {
      if (!isOpen()) return;  // a second press
      const auto kept = services_.groups.save(name_.text(), first_, last_);
      if (kept.isEmpty()) return services_.toast.show("Could not save the group");
      services_.toast.show(kept + " is in the library's groups");
      const auto done = onSaved;
      dismiss();
      if (done) done();
    });
  }

  Services& services_;
  const std::string first_, last_;
  TextField name_;
  WordKey save_{"SAVE", help::Key::groupKeep};
};

}  // namespace t3k::ui
