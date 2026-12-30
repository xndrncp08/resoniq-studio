#include "SettingsScreen.h"

#include <algorithm>

#include "core/Fonts.h"
#include "core/NoDefaultFocus.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/Clickable.h"
#include "widgets/IconButton.h"
#include "widgets/form/FormStyle.h"
#include "widgets/form/FormText.h"

namespace t3k::ui {

namespace {
// The sections of a page that show, top to bottom.
std::vector<juce::Component*> sectionsOf(const juce::Component& page) {
  std::vector<juce::Component*> sections;
  for (auto* child : page.getChildren())
    if (child->isVisible() && child->getHeight() > 0 && a11y::isGroup(*child)) sections.push_back(child);
  std::stable_sort(sections.begin(), sections.end(), [](auto* a, auto* b) { return a->getY() < b->getY(); });
  return sections;
}
}  // namespace

// The plate the page is on, with a seam between its sections.
class SettingsScreen::Content : public juce::Component {
public:
  FormStack* page = nullptr;

  void paint(juce::Graphics& g) override {
    if (page == nullptr) return;
    const auto sections = sectionsOf(*page);
    for (size_t i = 1; i < sections.size(); ++i) {
      const auto y = static_cast<float>(page->getY() + sections[i]->getY() - form::kPanelPad);
      const auto left = static_cast<float>(page->getX()), right = static_cast<float>(page->getRight());
      paint::hairlineH(g, left, right, y, theme::kBlack.withAlpha(0.75f));
      paint::hairlineH(g, left, right, y + 1, theme::kWhite.withAlpha(0.09f));
    }
  }
};

class SettingsScreen::Index : public a11y::AccessibleGroup {
public:
  static constexpr int kPad = 14, kPageHeight = 34, kSectionHeight = 28, kTop = 60;

  class Row : public Clickable {
  public:
    Row(const juce::String& label, std::optional<Icon> icon) : Clickable(label), icon_(icon) {
      setToggleable(true);
      setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    int stripWidth() const { return juce::roundToInt(Fonts::width(Fonts::sans(13.0f, true), getButtonText())) + 48; }

    void paintButton(juce::Graphics& g, bool over, bool down) override {
      const bool on = getToggleState();
      auto box = getLocalBounds().toFloat();
      if (icon_) {
        if (on) paint::key(g, box, {over, down, false});
        else if (over) paint::fill(g, box, theme::kKeyCorner, theme::kHighlight);
        const auto fg = on ? theme::kWhite : theme::kMuted;
        Icons::draw(g, *icon_, box.removeFromLeft(34).withSizeKeepingCentre(15, 15), on ? theme::kAmber : fg);
        paint::text(g, getButtonText(), box.toNearestInt(), Fonts::sans(13.0f, true), fg);
        return;
      }
      if (on) paint::fill(g, {16.0f, box.getCentreY() - 6.0f, 2.0f, 12.0f}, 1.0f, theme::kAmber);
      paint::text(g, getButtonText(), getLocalBounds().withTrimmedLeft(34), Fonts::sans(13.0f), on || over ? theme::kWhite : theme::kGray);
    }

  private:
    std::optional<Icon> icon_;
  };

  Index() : a11y::AccessibleGroup("Settings pages"), close(Icon::X, 28, 16) {
    close.setName("Close settings");
    addAndMakeVisible(close);
    for (auto* row : {&audio, &studio}) addAndMakeVisible(row);
  }

  Row audio{"Audio", Icon::AudioLines}, studio{"Studio", Icon::Settings};
  IconButton close;
  std::function<void(juce::Component&)> onSection;

  void setSections(const std::vector<juce::Component*>& sections) {
    std::vector<juce::Component::SafePointer<juce::Component>> next(sections.begin(), sections.end());
    if (next == sections_) return;
    sections_ = std::move(next);
    rows_.clear();
    for (auto* section : sections) {
      auto& row = *rows_.emplace_back(std::make_unique<Row>(section->getTitle(), std::nullopt));
      row.onClick = [this, safe = juce::Component::SafePointer<juce::Component>(section)] {
        if (safe != nullptr && onSection) onSection(*safe);
      };
      addAndMakeVisible(row);
    }
    resized();
  }
  void mark(int section) {
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) rows_[static_cast<size_t>(i)]->setToggleState(i == section, juce::dontSendNotification);
  }

  void paint(juce::Graphics& g) override {
    const auto box = getLocalBounds().toFloat();
    paint::fill(g, box, 0, theme::kPanelBg);
    g.setColour(theme::kWhite.withAlpha(0.08f));
    g.fillRect(strip() ? box.withTop(box.getBottom() - 1) : box.withLeft(box.getRight() - 1));
    paint::panelHeading(g, strip() ? juce::Rectangle<int>(20, 0, 100, getHeight()) : juce::Rectangle<int>(kPad + 10, 18, getWidth(), 28), "Settings");
  }

  void resized() override {
    if (strip()) {
      int x = 110;
      for (auto* row : {&audio, &studio}) {
        if (!row->isVisible()) continue;
        row->setBounds(x, (getHeight() - 32) / 2, row->stripWidth(), 32);
        x = row->getRight() + 6;
      }
      for (auto& row : rows_) row->setVisible(false);
      close.setTopLeftPosition(getWidth() - 14 - close.getWidth(), (getHeight() - close.getHeight()) / 2);
      return;
    }
    close.setTopLeftPosition(getWidth() - kPad - close.getWidth(), 18);
    int y = kTop;
    for (auto* page : {&audio, &studio}) {
      if (!page->isVisible()) continue;
      page->setBounds(kPad, y, getWidth() - 2 * kPad, kPageHeight);
      y = page->getBottom() + 4;
      if (!page->getToggleState()) continue;
      for (auto& row : rows_) {
        row->setVisible(true);
        row->setBounds(kPad, y, getWidth() - 2 * kPad, kSectionHeight);
        y = row->getBottom();
      }
      y += 10;
    }
  }

private:
  bool strip() const { return getHeight() == kStripHeight; }

  std::vector<juce::Component::SafePointer<juce::Component>> sections_;
  std::vector<std::unique_ptr<Row>> rows_;
};

// SettingsScreen
SettingsScreen::SettingsScreen(Services& services, Tab initialTab)
    : standalone_(services.chain.state().standalone),
      tab_(standalone_ ? initialTab : Tab::plugin),
      content_(std::make_unique<Content>()),
      index_(std::make_unique<Index>()),
      plugin_(services) {
  // Its own Tab cycle while it covers the window: the controls underneath
  // are still showing to JUCE, and the walk must not reach them.
  setFocusContainerType(FocusContainerType::keyboardFocusContainer);
  index_->close.onClick = [this] {
    if (onClose) onClose();
  };
  index_->audio.setVisible(standalone_);
  index_->audio.onClick = [this] { setTab(Tab::system); };
  index_->studio.onClick = [this] { setTab(Tab::plugin); };
  index_->onSection = [this](juce::Component& section) {
    viewport_.setViewPosition(0, content_->getLocalPoint(&section, juce::Point<int>()).y - kPadY - form::kPanelPad);
  };
  addAndMakeVisible(*index_);

  if (standalone_) {
    system_ = std::make_unique<SystemSettingsPage>(services);
    content_->addChildComponent(*system_);
  }
  content_->addChildComponent(plugin_);
  viewport_.setViewedComponent(content_.get(), false);
  viewport_.setFocusMargin(kFocusMargin);
  viewport_.onScroll = [this] { markSection(); };
  addAndMakeVisible(viewport_);

  setTab(tab_);
}

SettingsScreen::~SettingsScreen() = default;

std::unique_ptr<juce::ComponentTraverser> SettingsScreen::createKeyboardFocusTraverser() {
  return std::make_unique<NoDefaultFocus>();
}

FormStack& SettingsScreen::page() const {
  return tab_ == Tab::system ? static_cast<FormStack&>(*system_) : const_cast<PluginSettingsPage&>(plugin_);
}

void SettingsScreen::setTab(Tab tab) {
  tab_ = standalone_ ? tab : Tab::plugin;
  index_->audio.setToggleState(tab_ == Tab::system, juce::dontSendNotification);
  index_->studio.setToggleState(tab_ == Tab::plugin, juce::dontSendNotification);
  if (system_) system_->setVisible(tab_ == Tab::system);
  plugin_.setVisible(tab_ == Tab::plugin);
  content_->page = &page();
  viewport_.setViewPosition(0, 0);
  layoutColumn();
}

void SettingsScreen::scrollToHeading(const juce::String& label, bool centre) {
  juce::Component* heading = nullptr;
  // Walks visible components only (the other page is hidden), without
  // isShowing(), which needs a window and fails in the headless testbed.
  std::function<void(juce::Component&)> visit = [&](juce::Component& c) {
    if (heading != nullptr || !c.isVisible()) return;
    if (auto* l = dynamic_cast<FormLabel*>(&c); l != nullptr && l->text() == label) {
      heading = l;
      return;
    }
    for (auto* child : c.getChildren()) visit(*child);
  };
  visit(*content_);
  if (heading == nullptr) return;
  const int top = content_->getLocalPoint(heading, juce::Point<int>()).y;
  viewport_.setViewPosition(0, centre ? top - (viewport_.getHeight() - heading->getHeight()) / 2 : top - kPadY - form::kPanelPad);
}

void SettingsScreen::layoutColumn() {
  const int width = juce::jmin(kMaxWidth, viewport_.getWidth() - 2 * juce::jmin(kPadY, viewport_.getWidth() / 24)) - 2 * form::kPanelPad;
  if (width <= 0) return;
  auto& stack = page();
  const int height = juce::roundToInt(stack.heightFor(static_cast<float>(width)));
  const int top = kPadY + form::kPanelPad;
  content_->setSize(viewport_.getWidth(), juce::jmax(viewport_.getHeight(), top + height + kPadY));
  stack.setBounds((viewport_.getWidth() - width) / 2, top, width, height);
  index_->setSections(sectionsOf(stack));
  index_->resized();
  markSection();
  content_->repaint();
}

void SettingsScreen::markSection() {
  const auto sections = sectionsOf(page());
  // The last to have reached the top; at the foot of the page, the last.
  const int line = viewport_.getViewPositionY() + kPadY + 2 * form::kPanelPad;
  int at = 0;
  for (int i = 0; i < static_cast<int>(sections.size()); ++i)
    if (page().getY() + sections[static_cast<size_t>(i)]->getY() <= line) at = i;
  if (viewport_.getViewPositionY() > 0 && viewport_.getViewPositionY() + viewport_.getHeight() >= content_->getHeight())
    at = static_cast<int>(sections.size()) - 1;
  index_->mark(at);
}

void SettingsScreen::paint(juce::Graphics& g) {
  g.setGradientFill(juce::ColourGradient::vertical(theme::kSurfaceRaised, 0, theme::kSurface, static_cast<float>(getHeight())));
  g.fillAll();
}

void SettingsScreen::resized() {
  auto area = getLocalBounds();
  index_->setBounds(getWidth() >= kIndexFrom ? area.removeFromLeft(kIndexWidth) : area.removeFromTop(kStripHeight));
  viewport_.setBounds(area);
  layoutColumn();
}

}  // namespace t3k::ui
