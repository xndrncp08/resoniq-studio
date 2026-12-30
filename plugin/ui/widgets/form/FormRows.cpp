#include "FormRows.h"
#include "widgets/Accessible.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/Paint.h"
#include "widgets/AccessibleGroup.h"

namespace t3k::ui {

// FieldRow
FieldRow::FieldRow(const juce::String& label, const juce::String& help) : label_(label), help_(help) {
  addAndMakeVisible(label_);
  addAndMakeVisible(help_);
  addAndMakeVisible(content_);
  help_.setVisible(help.isNotEmpty());
}

void FieldRow::setHelp(const juce::String& help) {
  help_.setText(help);
  help_.setVisible(help.isNotEmpty());
  heightChanged();
}

void FieldRow::setLabelExtra(juce::Component* extra) {
  if (extra_ != nullptr) removeChildComponent(extra_);
  extra_ = extra;
  if (extra_ != nullptr) addAndMakeVisible(*extra_);
  heightChanged();
}

float FieldRow::headerHeight() const {
  return juce::jmax(label_.heightFor(0), extra_ != nullptr ? static_cast<float>(extra_->getHeight()) : 0.0f);
}

float FieldRow::heightFor(float width) const {
  if (wide(width))
    return std::max(textHeight(textWidth(width)), content_.heightFor(width - textWidth(width) - kWideGap));
  return textHeight(width) + form::kControlGap + content_.heightFor(width);
}

void FieldRow::resized() {
  const auto full = static_cast<float>(getWidth());
  const float width = wide(full) ? textWidth(full) : full;
  const float headerH = headerHeight();
  placeChild(label_, {0, (headerH - label_.heightFor(0)) / 2, label_.preferredWidth() + 2, label_.heightFor(0)});
  if (extra_ != nullptr)
    extra_->setTopLeftPosition(static_cast<int>(width) - extra_->getWidth(),
                               static_cast<int>(std::round(subpixelTop() + (headerH - extra_->getHeight()) / 2)));
  if (help_.isVisible()) placeChild(help_, {0, headerH + kHelpGapTop, width, help_.heightFor(width)});
  const float x = wide(full) ? width + kWideGap : 0.0f, y = wide(full) ? 0.0f : textHeight(width) + form::kControlGap;
  placeChild(content_, {x, y, full - x, content_.heightFor(full - x)});
}

// ToggleRow
ToggleRow::ToggleRow(const juce::String& label, RichText description)
    : label_(label), description_(description) {
  toggle_.setName(label);
  // The description under the switch is what it does; screen readers read
  // it after the switch's name and state.
  toggle_.setDescription(plainText(description).replace("  ", " ").trim());
  toggle_.onChange = [this](bool on) {
    if (onChange) onChange(on);
  };
  addAndMakeVisible(label_);
  addAndMakeVisible(toggle_);
  addAndMakeVisible(description_);
  addChildComponent(content_);
}

void ToggleRow::setNested() {
  indent_ = kNestedIndent;
  label_.setStyle(form::kBodyPx, false, theme::kWhite);
  heightChanged();
}

void ToggleRow::setExpanded(bool expanded) {
  if (expanded == content_.isVisible()) return;
  content_.setVisible(expanded);
  heightChanged();
}

float ToggleRow::heightFor(float width) const {
  const float inner = width - indent_;
  float h = PillToggle::kHeight + kDescriptionGap + description_.heightFor(inner);
  if (content_.isVisible()) h += form::kControlGap + content_.heightFor(inner);
  return h;
}

void ToggleRow::resized() {
  // The indent moves the text column in; the toggle keeps the section's
  // right edge.
  const auto x = static_cast<float>(indent_);
  const auto width = static_cast<float>(getWidth() - indent_);
  const float rowH = PillToggle::kHeight;
  placeChild(label_, {x, (rowH - label_.heightFor(0)) / 2, label_.preferredWidth() + 2, label_.heightFor(0)});
  toggle_.setTopLeftPosition(getWidth() - PillToggle::kWidth, 0);
  float y = rowH + kDescriptionGap;
  const float descH = description_.heightFor(width);
  placeChild(description_, {x, y, width, descH});
  y += descH;
  if (content_.isVisible()) {
    y += form::kControlGap;
    placeChild(content_, {x, y, width, content_.heightFor(width)});
  }
}

// RadioOption
RadioOption::RadioOption(const juce::String& label, const juce::String& description)
    : label_(label), description_(description) {
  setName(label);
  setTitle(label);
  setDescription(description);
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
  // Keyboard and screen readers only: a click does not move focus.
  setWantsKeyboardFocus(true);
  setMouseClickGrabsKeyboardFocus(false);
  description_.setInterceptsMouseClicks(false, false);
  // Spoken as the option's description; not a second item.
  description_.setAccessible(false);
  addAndMakeVisible(description_);
}

void RadioOption::setSelected(bool selected) {
  const bool changed = selected_ != selected;
  selected_ = selected;
  repaint();
  if (changed)
    a11y::valueChanged(*this);
}

void RadioOption::choose() {
  if (isShowing()) grabKeyboardFocus();
  if (onSelect) onSelect();
}

void RadioOption::chooseSibling(int step) {
  auto* parent = getParentComponent();
  if (parent == nullptr) return;
  std::vector<RadioOption*> options;
  for (auto* child : parent->getChildren())
    if (auto* option = dynamic_cast<RadioOption*>(child); option != nullptr && option->isShowing())
      options.push_back(option);
  const auto it = std::find(options.begin(), options.end(), this);
  if (it == options.end() || options.size() < 2) return;
  const int count = static_cast<int>(options.size());
  const int index = static_cast<int>(it - options.begin());
  options[static_cast<size_t>(((index + step) % count + count) % count)]->choose();
}

bool RadioOption::keyPressed(const juce::KeyPress& key) {
  if (key.getModifiers().isAnyModifierKeyDown()) return false;
  const int code = key.getKeyCode();
  if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::returnKey) {
    choose();
    return true;
  }
  if (code == juce::KeyPress::upKey || code == juce::KeyPress::leftKey) {
    chooseSibling(-1);
    return true;
  }
  if (code == juce::KeyPress::downKey || code == juce::KeyPress::rightKey) {
    chooseSibling(1);
    return true;
  }
  return false;
}

std::unique_ptr<juce::AccessibilityHandler> RadioOption::createAccessibilityHandler() {
  // A radio button: checked while selected, pressed to select.
  return a11y::checkable(*this, juce::AccessibilityRole::radioButton, [this] { choose(); }, [this] { return selected(); });
}

float RadioOption::heightFor(float width) const {
  const float labelH = form::kBodyPx * kLabelLineHeight;
  const float textH = labelH + kDescriptionGap + description_.heightFor(width - textX());
  return juce::jmax(static_cast<float>(ChoiceIndicator::kSize + 1), textH);
}

void RadioOption::resized() {
  const float labelH = form::kBodyPx * kLabelLineHeight;
  const float x = textX();
  placeChild(description_, {x, labelH + kDescriptionGap, getWidth() - x, description_.heightFor(getWidth() - x)});
}

void RadioOption::paint(juce::Graphics& g) {
  ChoiceIndicator::paint(g, juce::Rectangle<float>(0, 1, ChoiceIndicator::kSize, ChoiceIndicator::kSize), selected_,
                         false);
  const auto font = Fonts::sans(form::kBodyPx);
  paint::cssLine(g, label_, textX(), subpixelTop(), form::kBodyPx * kLabelLineHeight, getWidth() - textX(), font,
                 theme::kWhite);
}

void RadioOption::mouseUp(const juce::MouseEvent& e) {
  if (!getLocalBounds().contains(e.getPosition()) || e.mouseWasDraggedSinceMouseDown()) return;
  if (onSelect) onSelect();
}

// SettingsGroup
SettingsGroup::SettingsGroup(const juce::String& title, const char* iconSvg)
    : title_(title), iconSvg_(iconSvg) {
  a11y::makeGroup(*this, title);
  addAndMakeVisible(content_);
}

float SettingsGroup::headerHeight() {
  return juce::jmax(static_cast<float>(kIcon), static_cast<float>(Fonts::normalLineHeight(kTitlePx)));
}

float SettingsGroup::heightFor(float width) const {
  const float headerH = headerHeight();
  return headerH + kTitleGap + content_.heightFor(width);
}

void SettingsGroup::resized() {
  const float headerH = headerHeight();
  const float width = static_cast<float>(getWidth());
  placeChild(content_, {0, headerH + kTitleGap, width, content_.heightFor(width)});
}

void SettingsGroup::paint(juce::Graphics& g) {
  const float headerH = headerHeight();
  Icons::draw(g, iconSvg_, juce::Rectangle<float>(0, (headerH - kIcon) / 2, kIcon, kIcon), theme::kWhite);
  const auto font = Fonts::sans(kTitlePx, true);
  const float lineH = static_cast<float>(Fonts::normalLineHeight(kTitlePx));
  paint::cssLine(g, title_, kIcon + kIconGap, subpixelTop() + (headerH - lineH) / 2, lineH,
                 static_cast<float>(getWidth() - kIcon - kIconGap), font, theme::kWhite);
}

// TipRow
TipRow::TipRow(RichText text) : text_(std::move(text), form::kBodyPx, theme::kWhite) { addAndMakeVisible(text_); }

float TipRow::heightFor(float width) const {
  return juce::jmax(static_cast<float>(kIcon), text_.heightFor(width - kIcon - kGap));
}

void TipRow::resized() {
  const float w = static_cast<float>(getWidth() - kIcon - kGap);
  const float h = text_.heightFor(w);
  placeChild(text_, {kIcon + kGap, (heightFor(static_cast<float>(getWidth())) - h) / 2, w, h});
}

void TipRow::paint(juce::Graphics& g) {
  Icons::draw(g, Icon::Info, juce::Rectangle<float>(0, (getHeight() - kIcon) / 2.0f, kIcon, kIcon), theme::kWhite);
}

}  // namespace t3k::ui
