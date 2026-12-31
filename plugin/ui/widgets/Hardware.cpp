#include "Hardware.h"

#include <array>
#include <cmath>

#include "KnobFace.h"
#include "core/Equipment.h"
#include "core/Fonts.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

namespace hardware {

namespace {

// Render sizes on a pedal's panel, in centimetres (design/equipment/build.py).
constexpr float kControlCm = 3.6f;
constexpr float kLampCm = 1.2f;
// The outer end of a pedal's jacks: from the frame's side, and down its height.
constexpr float kJackInsetCm = 0.62f, kJackHeight = 0.351f;

juce::NormalisableRange<float> rangeOf(const FxParamSpec& spec) {
  juce::NormalisableRange<float> range(spec.min, spec.max);
  if (spec.centre != 0.0f) range.setSkewForCentre(spec.centre);
  return range;
}

juce::Point<float> at(juce::Rectangle<float> box, juce::Point<float> fraction) {
  return {box.getX() + fraction.x * box.getWidth(), box.getY() + fraction.y * box.getHeight()};
}

}  // namespace

void drawLamp(juce::Graphics& g, juce::Point<float> centre, float cm) {
  const float halo = 1.1f * cm;
  g.setGradientFill(juce::ColourGradient(theme::kAmber.withAlpha(0.45f), centre, theme::kAmber.withAlpha(0.0f),
                                         centre.translated(halo, 0), true));
  g.fillEllipse(juce::Rectangle<float>(halo * 2, halo * 2).withCentre(centre));
  equipment::draw(g, "lamp-lit", juce::Rectangle<float>(kLampCm * cm, kLampCm * cm).withCentre(centre));
}

float travel(const FxParamSpec& spec, float value) {
  return rangeOf(spec).convertTo0to1(juce::jlimit(spec.min, spec.max, value));
}

float valueAt(const FxParamSpec& spec, float travel) {
  return rangeOf(spec).convertFrom0to1(juce::jlimit(0.0f, 1.0f, travel));
}

KnobScale scaleFor(const FxParamSpec& spec) {
  // As many decimals as a player can hear: 0.52 Hz, 12.5 ms, 380 ms.
  const auto figure = [spec](double n) {
    const float v = valueAt(spec, static_cast<float>(n)), size = std::abs(v);
    const bool whole = juce::String(spec.unit) == "%" || size >= 100.0f;
    return labels::toFixed(v, whole ? 0 : size < 10.0f && spec.max <= 12.0f && spec.unit[0] != 0 && spec.unit[0] != 'd' ? 2 : 1);
  };
  KnobScale scale;
  scale.toDisplay = [spec](double n) { return valueAt(spec, static_cast<float>(n)); };
  scale.fromDisplay = [spec](double v) { return travel(spec, static_cast<float>(v)); };
  scale.editText = figure;
  scale.format = [spec, figure](double n) {
    const juce::String unit = spec.unit;
    const float v = valueAt(spec, static_cast<float>(n));
    if (unit == "Hz" && v >= 1000.0f) return labels::toFixed(v / 1000.0f, 1) + " kHz";
    return figure(n) + (unit.isEmpty() || unit == ":1" ? "" : " ") + unit;
  };
  return scale;
}

juce::String shotFor(const ChainItem& item) {
  if (item.fx) return item.fx->spec->id;
  const auto& gear = item.tone.gear;
  if (gear == "pedal") return "capture";
  if (gear == "outboard" || gear == "space") return "rack";
  if (gear == "cab" || (gear.isEmpty() && !item.tone.isNam())) {
    const auto title = item.tone.title.toLowerCase().removeCharacters(" -_");
    for (const auto& [size, shot] : {std::pair{"8x10", "cab-810"}, {"810", "cab-810"}, {"4x12", "cab-412"}, {"412", "cab-412"},
                                     {"1x12", "cab-112"}, {"112", "cab-112"}})
      if (title.contains(size)) return shot;
    return "cab-212";
  }
  // The same capture is always the same amplifier.
  static constexpr const char* kAmps[] = {"amp-graphite", "amp-ivory", "amp-walnut", "amp-iron"};
  return kAmps[static_cast<juce::uint32>(item.tone.title.hashCode()) % std::size(kAmps)];
}

ChainItem itemFor(const FxSpec& spec) {
  ChainItem item;
  item.isInsert = false;
  item.loaded = true;
  item.tone.title = spec.name;
  item.tone.gear = "pedal";
  item.fx = FxControls{&spec, spec.defaults()};
  return item;
}

Place placeIn(const ChainItem& item, juce::Rectangle<float> area, float cableY) {
  const auto name = shotFor(item);
  Place place{equipment::fit(name, area, juce::Justification::centredBottom), {}, {}, item.fx || name == "capture"};
  auto& box = place.box;
  if (!place.jacks) {
    cableY = std::max(cableY, box.getY() + box.getHeight() * 0.35f);
    // Out of sight, behind the enclosure.
    place.in = {box.getX() + box.getWidth() * 0.12f, cableY};
    place.out = {box.getRight() - box.getWidth() * 0.12f, cableY};
  } else if (const auto* shot = equipment::shot(name)) {
    const float cm = box.getWidth() / shot->sizeCm.x, y = box.getY() + kJackHeight * box.getHeight();
    place.in = {box.getX() + kJackInsetCm * cm, y};
    place.out = {box.getRight() - kJackInsetCm * cm, y};
  }
  return place;
}

void draw(juce::Graphics& g, const ChainItem& item, juce::Rectangle<float> box, bool on) {
  const auto name = shotFor(item);
  const auto* shot = equipment::shot(name);
  if (shot == nullptr) return;
  equipment::draw(g, name, box);

  std::array<float, kMaxFxParams> set{static_cast<float>(item.params.inputGain), static_cast<float>(item.params.mix),
                                      static_cast<float>(item.params.outputGain)};
  const bool pedal = item.fx || name == "capture";
  if (!pedal) return;
  const float cm = box.getWidth() / shot->sizeCm.x;
  for (size_t i = 0; i < std::min(shot->knobs.size(), set.size()); ++i) {
    const auto place = juce::Rectangle<float>(kControlCm * cm, kControlCm * cm).withCentre(at(box, shot->knobs[i]));
    if (item.fx) {
      const auto& spec = item.fx->spec->params[i];
      if (spec.isSwitch) {
        equipment::draw(g, item.fx->values[i] >= 0.5f ? "toggle-up" : "toggle-down", place);
        continue;
      }
      set[i] = travel(spec, item.fx->values[i]);
    }
    drawPedalKnob(g, place, -135.0f + 270.0f * set[i]);
  }
  if (on && shot->lamp) drawLamp(g, at(box, *shot->lamp), cm);
}

}  // namespace hardware

void HardwareImage::setBlock(const ChainItem& item) {
  item_ = item;
  repaint();
}

void HardwareImage::setOn(bool on) {
  if (on_ == on) return;
  on_ = on;
  repaint();
}

void HardwareImage::setGlow(const Glow& glow) {
  if (glow_ == glow) return;
  glow_ = glow;
  repaint();
}

void HardwareImage::paint(juce::Graphics& g) {
  const auto area = getLocalBounds().toFloat();
  const auto box = hardware::placeIn(item_, area, cableY_).box;

  // The pool of light: a circle of light seen at the bench's angle.
  constexpr float kFlatten = 0.42f;
  const float radius = std::min(box.getWidth() * 0.72f, area.getWidth() * 0.5f);
  const auto pool = [&](juce::Colour colour) {
    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::scale(1.0f, kFlatten)
                       .translated(box.getCentreX(), std::min(box.getBottom(), area.getBottom() - radius * kFlatten)));
    juce::ColourGradient light(colour, 0, 0, colour.withAlpha(0.0f), radius, 0, true);
    light.addColour(0.6, colour.withMultipliedAlpha(0.55f));
    g.setGradientFill(light);
    g.fillEllipse(juce::Rectangle<float>(radius * 2, radius * 2).withCentre({}));
  };
  pool(theme::kWhite.withAlpha(0.10f));
  if (on_ && glow_.alpha > 0.0f) pool(glow_.colour.withAlpha(glow_.alpha * 0.55f));

  hardware::draw(g, item_, box, on_);
}

namespace {
constexpr int kPedalHeight = 288;
constexpr int kReadoutGap = 10;
constexpr int kRowHeight = 24;
constexpr int kColumnGap = 20;
}  // namespace

class PedalPanel::Switch : public Clickable {
public:
  explicit Switch(const juce::String& name) {
    setTitle(name);
    setToggleable(true);
    setClickingTogglesState(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  void paintButton(juce::Graphics& g, bool, bool) override {
    equipment::draw(g, getToggleState() ? "toggle-up" : "toggle-down", getLocalBounds().toFloat());
  }
};

// The enclosure's own footswitch; the render shows it, this only takes the
// press and dips it a little.
class PedalPanel::Footswitch : public Clickable {
public:
  Footswitch() {
    setToggleable(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  void paintButton(juce::Graphics& g, bool, bool down) override {
    if (!down) return;
    g.setColour(juce::Colours::black.withAlpha(0.30f));
    g.fillEllipse(getLocalBounds().toFloat().reduced(getWidth() * 0.22f));
  }
};

PedalPanel::PedalPanel(const FxSpec& spec) : spec_(spec), values_(spec.defaults()), footswitch_(std::make_unique<Footswitch>()) {
  for (int i = 0; i < spec_.numParams; ++i) {
    const auto index = static_cast<size_t>(i);
    const auto& param = spec_.params[index];
    if (param.isSwitch) {
      auto toggle = std::make_unique<Switch>(param.name);
      auto* raw = toggle.get();
      raw->onClick = [this, raw, index] {
        values_[index] = raw->getToggleState() ? 1.0f : 0.0f;
        if (onChange) onChange(spec_.params[index].id, values_[index]);
        repaint();
      };
      controls_.push_back(std::move(toggle));
    } else {
      scales_.push_back(std::make_unique<KnobScale>(hardware::scaleFor(param)));
      Knob::Options options;
      options.label = param.name;
      options.thumb = Knob::Thumb::pedal;
      options.scale = scales_.back().get();
      options.defaultValue = hardware::travel(param, param.def);
      if (param.min < 0.0f && param.max == -param.min) options.variant = Knob::Variant::bipolar;
      auto knob = std::make_unique<Knob>(options);
      knob->onChange = [this, index](float travel) {
        values_[index] = hardware::valueAt(spec_.params[index], travel);
        if (onChange) onChange(spec_.params[index].id, values_[index]);
        repaint();
      };
      controls_.push_back(std::move(knob));
    }
    addAndMakeVisible(*controls_.back());
  }
  footswitch_->setTitle("Enable " + juce::String(spec_.name));
  footswitch_->onClick = [this] { if (onToggle) onToggle(); };
  addAndMakeVisible(*footswitch_);
  setValues(values_);
}

PedalPanel::~PedalPanel() = default;

void PedalPanel::setValues(const FxValues& values) {
  values_ = values;
  for (size_t i = 0; i < controls_.size(); ++i) {
    if (auto* knob = dynamic_cast<Knob*>(controls_[i].get())) knob->setValue(hardware::travel(spec_.params[i], values_[i]));
    if (auto* toggle = dynamic_cast<Switch*>(controls_[i].get()))
      toggle->setToggleState(values_[i] >= 0.5f, juce::dontSendNotification);
  }
  repaint();
}

void PedalPanel::setMacroMarks(const std::function<juce::String(const char*)>& numbers, bool wanted) {
  for (size_t i = 0; i < controls_.size(); ++i)
    if (auto* knob = dynamic_cast<Knob*>(controls_[i].get())) knob->setMacroMark(numbers(spec_.params[i].id), wanted);
}

void PedalPanel::setOn(bool on) {
  on_ = on;
  footswitch_->setToggleState(on, juce::dontSendNotification);
  repaint();
}

int PedalPanel::heightFor(int width) const {
  const auto* shot = equipment::shot(spec_.id);
  const float pedal = shot == nullptr ? 0.0f : std::min(static_cast<float>(kPedalHeight), static_cast<float>(width) / shot->aspect());
  return juce::roundToInt(pedal) + kReadoutGap + kRowHeight * ((spec_.numParams + 1) / 2);
}

void PedalPanel::resized() {
  const auto* shot = equipment::shot(spec_.id);
  if (shot == nullptr) return;
  const auto area = getLocalBounds().withTrimmedBottom(kReadoutGap + kRowHeight * ((spec_.numParams + 1) / 2)).toFloat();
  pedal_ = equipment::fit(spec_.id, area, juce::Justification::centred);
  const float cm = pedal_.getWidth() / shot->sizeCm.x;
  const auto place = [&](juce::Component& c, juce::Point<float> f, float side) {
    const auto centre = juce::Point<float>(pedal_.getX() + f.x * pedal_.getWidth(), pedal_.getY() + f.y * pedal_.getHeight());
    c.setBounds(juce::Rectangle<float>(side, side).withCentre(centre).toNearestInt());
  };
  for (size_t i = 0; i < std::min(controls_.size(), shot->knobs.size()); ++i) {
    place(*controls_[i], shot->knobs[i], hardware::kControlCm * cm);
    if (auto* knob = dynamic_cast<Knob*>(controls_[i].get())) knob->setFaceSize(knob->getWidth());
  }
  if (shot->stomp) place(*footswitch_, *shot->stomp, 3.0f * cm);
}

void PedalPanel::paint(juce::Graphics& g) {
  const auto* shot = equipment::shot(spec_.id);
  if (shot == nullptr) return;
  equipment::draw(g, spec_.id, pedal_);
  if (on_ && shot->lamp) hardware::drawLamp(g, hardware::at(pedal_, *shot->lamp), pedal_.getWidth() / shot->sizeCm.x);

  // The settings, two to a row.
  const int column = (getWidth() - kColumnGap) / 2, top = getHeight() - kRowHeight * ((spec_.numParams + 1) / 2);
  for (int i = 0; i < spec_.numParams; ++i) {
    const auto& param = spec_.params[static_cast<size_t>(i)];
    const float value = values_[static_cast<size_t>(i)];
    const auto row = juce::Rectangle<int>((i % 2) * (column + kColumnGap), top + i / 2 * kRowHeight, column, kRowHeight).toFloat();
    paint::hairlineH(g, row.getX(), row.getRight(), row.getY(), theme::kBorder);
    g.setColour(theme::kGray);
    g.setFont(Fonts::sans(12.0f));
    g.drawText(param.name, row, juce::Justification::centredLeft, false);
    g.setColour(theme::kWhite);
    g.setFont(Fonts::mono(11.0f));
    g.drawText(param.isSwitch ? juce::String(value >= 0.5f ? "On" : "Off")
                              : hardware::scaleFor(param).format(hardware::travel(param, value)),
               row, juce::Justification::centredRight, false);
  }
}

}  // namespace t3k::ui
