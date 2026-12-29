#include "HintBar.h"

#include "widgets/Accessible.h"
#include "widgets/Clickable.h"

#include "core/CustomIcons.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace {
constexpr int kPadX = 12;
constexpr int kGap = 14;
constexpr int kLevelWidth = 44;
// Fixed footprint sized for the widest value ("100.0%") so digit count
// changes never shift the row.
constexpr int kCpuMinWidth = 72;
constexpr int kCpuGap = 6;
}  // namespace

// CPU readout
HintBar::CpuReadout::CpuReadout(MeterStore& meters) : meters_(meters) {
  setHelpText(help::text(help::Key::cpuLoad));
  meters_.addListener(this);
}

HintBar::CpuReadout::~CpuReadout() { meters_.removeListener(this); }

void HintBar::CpuReadout::paint(juce::Graphics& g) {
  const auto font = Fonts::sans(11);
  const auto value = juce::String(meters_.cpuPercent(), 1) + "%";
  const float wLabel = Fonts::width(font, "CPU");
  const float wValue = Fonts::width(font, value);
  const float x0 = getWidth() / 2.0f - (wLabel + kCpuGap + wValue) / 2;
  const auto row = getLocalBounds();
  paint::text(g, "CPU", row.withX(juce::roundToInt(x0)).withWidth(juce::roundToInt(wLabel) + 2), font,
              theme::kMuted);
  paint::text(g, value,
              row.withX(juce::roundToInt(x0 + wLabel + kCpuGap)).withWidth(juce::roundToInt(wValue) + 2),
              font, theme::kMuted);
}

std::unique_ptr<juce::AccessibilityHandler> HintBar::CpuReadout::createAccessibilityHandler() {
  a11y::Spec spec;
  spec.role = juce::AccessibilityRole::staticText;
  spec.value = [this] { return juce::String(juce::roundToInt(meters_.cpuPercent())) + " percent"; };
  spec.title = a11y::fixed("CPU");
  spec.help = [this] { return help::spokenHelp("CPU", getHelpText()); };
  return a11y::handler(*this, std::move(spec));
}

class HintBar::ZoomLevel : public Clickable {
public:
  explicit ZoomLevel(const Zoom& zoom) : Clickable("Zoom"), zoom_(zoom) {
    setHelpText(help::text(help::Key::zoomMenu));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  void sync() {
    setDescription(zoom_.label() + (zoom_.fitsWindow() ? ", fitted to the window" : ""));
    repaint();
  }
  void paintButton(juce::Graphics& g, bool over, bool) override {
    paint::text(g, zoom_.label(), getLocalBounds(), Fonts::sans(11),
                zoom_.fitsWindow() ? theme::kAmber : over ? theme::kWhite : theme::kMuted, juce::Justification::centred);
  }

private:
  const Zoom& zoom_;
};

HintBar::HintBar(Services& services)
    : services_(services),
      cpu_(services.meters),
      out_(custom_icons::kMinus, 18, 12),
      in_(Icon::Plus, 18, 12),
      level_(std::make_unique<ZoomLevel>(services.zoom)) {
  if (services.studio.available()) {
    transport_ = std::make_unique<TransportBar>(services);
    addAndMakeVisible(*transport_);
  }
  addAndMakeVisible(cpu_);
  out_.setHelpText(help::text(help::Key::zoomOut));
  out_.setTitle("Zoom out");
  out_.onClick = [this] { services_.zoom.step(-1); };
  in_.setHelpText(help::text(help::Key::zoomIn));
  in_.setTitle("Zoom in");
  in_.onClick = [this] { services_.zoom.step(1); };
  for (auto* button : {&out_, &in_}) {
    button->setColour(theme::kMuted);
    addAndMakeVisible(button);
  }
  level_->onClick = [this] { openZoomMenu(); };
  addAndMakeVisible(*level_);
  out_.setExplicitFocusOrder(1);
  level_->setExplicitFocusOrder(2);
  in_.setExplicitFocusOrder(3);
  services_.hints.addListener(this);
  services_.zoom.addListener(this);
  zoomChanged();
}

HintBar::~HintBar() {
  services_.zoom.removeListener(this);
  services_.hints.removeListener(this);
}

void HintBar::zoomChanged() {
  level_->sync();
  const double factor = services_.zoom.factor();
  out_.setEnabled(factor > Zoom::kLeast + 0.001);
  in_.setEnabled(factor < Zoom::kMost - 0.001);
}

void HintBar::openZoomMenu() {
  auto& zoom = services_.zoom;
  std::vector<ContextMenu::Item> items{
      {"Actual Size", zoom.factor() == 1.0 && !zoom.fitsWindow() ? std::optional(Icon::Check) : std::nullopt, help::Key::zoomActual,
       [&zoom] { zoom.actualSize(); }},
      {"Fit to Window", zoom.fitsWindow() ? std::optional(Icon::Check) : std::nullopt, help::Key::zoomFit, [&zoom] { zoom.fitWindow(); }},
  };
  for (const double step : {0.75, 1.25, 1.5, 2.0})
    items.push_back({juce::String(juce::roundToInt(step * 100)) + "%",
                     !zoom.fitsWindow() && zoom.factor() == step ? std::optional(Icon::Check) : std::nullopt, help::Key::zoomMenu,
                     [&zoom, step] { zoom.set(step); }});
  menu_ = std::make_unique<ContextMenu>(std::move(items));
  menu_->setTitle("Zoom");
  menu_->open(*level_, Popover::Align::right, 6, 0, Popover::Placement::above);
}

void HintBar::paint(juce::Graphics& g) {
  g.fillAll(theme::kBlack);
  paint::hairlineH(g, 0, static_cast<float>(getWidth()), 0, theme::kBorder);
  if (!services_.hints.enabled()) return;
  auto area = getLocalBounds().reduced(kPadX, 0);
  area.setRight(cpu_.getX() - kGap);
  if (transport_ != nullptr) area.setLeft(transport_->getRight() + kGap);
  paint::text(g, services_.hints.current(), area, Fonts::sans(12), theme::kMuted);
}

void HintBar::resized() {
  auto area = getLocalBounds().withTrimmedTop(1).reduced(kPadX, 0);
  in_.setBounds(area.removeFromRight(18).withSizeKeepingCentre(18, 18));
  level_->setBounds(area.removeFromRight(kLevelWidth));
  out_.setBounds(area.removeFromRight(18).withSizeKeepingCentre(18, 18));
  area.removeFromRight(kGap);
  cpu_.setBounds(area.removeFromRight(kCpuMinWidth));
  if (transport_ == nullptr) return;
  transport_->fit(area.getWidth() - kGap);
  transport_->setTopLeftPosition(area.getX(), area.getCentreY() - TransportBar::kHeight / 2);
}

}  // namespace t3k::ui
