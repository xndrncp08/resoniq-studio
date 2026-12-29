#include "ViewTabs.h"

#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Theme.h"
#include "widgets/Clickable.h"

namespace t3k::ui {

namespace {
constexpr float kFontPx = 11.0f;
constexpr int kPadX = 13;
struct View {
  StudioView view;
  const char* label;
  help::Key help;
};
constexpr View kViews[] = {
    {StudioView::rig, "Rig", help::Key::viewRig},
    {StudioView::stage, "Stage", help::Key::viewStage},
};
}  // namespace

// Lettering with a lamp under the view that is up.
class ViewTabs::Tab : public Clickable {
public:
  explicit Tab(const View& view) : view_(view) {
    setTitle(view.label);
    setHelpText(help::text(view.help));
    setToggleable(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setSize(juce::roundToInt(juce::GlyphArrangement::getStringWidth(Fonts::panel(kFontPx), juce::String(view.label).toUpperCase())) + 2 * kPadX, kHeight);
  }
  StudioView view() const { return view_.view; }

  void paintButton(juce::Graphics& g, bool over, bool) override {
    const bool on = getToggleState();
    const auto box = getLocalBounds().toFloat();
    g.setColour(on || over ? theme::kWhite : theme::kGray);
    g.setFont(Fonts::panel(kFontPx));
    g.drawText(juce::String(view_.label).toUpperCase(), box, juce::Justification::centred, false);
    if (!on) return;
    const auto lamp = juce::Rectangle<float>(16.0f, 2.0f).withCentre({box.getCentreX(), box.getBottom() - 4.0f});
    g.setColour(theme::kAmber.withAlpha(0.25f));
    g.fillRoundedRectangle(lamp.expanded(3.0f, 2.5f), 3.5f);
    g.setColour(theme::kAmber);
    g.fillRoundedRectangle(lamp, 1.0f);
  }

private:
  const View& view_;
};

ViewTabs::ViewTabs() : a11y::AccessibleGroup("Views") {
  int x = 0;
  for (const auto& view : kViews) {
    auto tab = std::make_unique<Tab>(view);
    tab->onClick = [this, v = view.view] { if (onSelect) onSelect(v); };
    tab->setTopLeftPosition(x, 0);
    x = tab->getRight();
    addAndMakeVisible(*tab);
    tabs_.push_back(std::move(tab));
  }
  setSize(x, kHeight);
  setView(StudioView::rig);
}

ViewTabs::~ViewTabs() = default;

void ViewTabs::setView(StudioView view) {
  for (auto& tab : tabs_) tab->setToggleState(tab->view() == view, juce::dontSendNotification);
}

}  // namespace t3k::ui
