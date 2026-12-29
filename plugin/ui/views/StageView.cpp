#include "StageView.h"

#include <cmath>

#include "core/Brand.h"
#include "core/Equipment.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Labels.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "widgets/Clickable.h"
#include "widgets/Hardware.h"

namespace t3k::ui {

namespace {
constexpr int kPad = 28;
constexpr int kTopHeight = 60;
constexpr int kFloorHeight = 236;
constexpr int kMeterWidth = 232;
constexpr int kStompSize = 104;
constexpr int kArrowSize = 56;
constexpr float kNamePx = 50.0f, kNameMinPx = 26.0f;
}  // namespace

class StageView::Stomp : public Clickable {
public:
  Stomp() {
    setToggleable(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  void set(const juce::String& label, const juce::String& detail, bool on) {
    label_ = label;
    detail_ = detail;
    setTitle(label + (detail.isEmpty() ? juce::String() : ", " + detail));
    setToggleState(on, juce::dontSendNotification);
    repaint();
  }
  void paintButton(juce::Graphics& g, bool, bool down) override {
    auto box = getLocalBounds().toFloat();
    const bool on = getToggleState();
    const auto lamp = box.removeFromTop(38.0f).getCentre();
    if (on) {
      hardware::drawLamp(g, lamp, 15.0f);
    } else {
      g.setColour(theme::kTitanium.withAlpha(0.5f));
      g.fillEllipse(juce::Rectangle<float>(11, 11).withCentre(lamp));
      g.setColour(juce::Colour(0xff2a1507));
      g.fillEllipse(juce::Rectangle<float>(7.5f, 7.5f).withCentre(lamp));
    }
    const auto button = box.removeFromTop(static_cast<float>(kStompSize)).withSizeKeepingCentre(kStompSize, kStompSize);
    equipment::draw(g, down ? "stomp-down" : "stomp-up", button);
    if (hasKeyboardFocus(false)) {
      g.setColour(theme::kAmber);
      g.drawEllipse(button.reduced(8.0f), 1.5f);
    }
    box.removeFromTop(6.0f);
    g.setColour(on ? theme::kWhite : theme::kGray);
    g.setFont(Fonts::sans(16.0f, /*bold=*/true));
    g.drawText(label_, box.removeFromTop(20.0f), juce::Justification::centred, true);
    g.setColour(theme::kGray);
    g.setFont(Fonts::sans(13.0f));
    g.drawText(detail_, box.removeFromTop(18.0f), juce::Justification::centred, true);
  }

private:
  juce::String label_, detail_;
};

class StageView::Arrow : public Clickable {
public:
  explicit Arrow(int direction) : direction_(direction) {
    setTitle(direction < 0 ? "Previous preset" : "Next preset");
    setHelpText(help::text(direction < 0 ? help::Key::presetPrev : help::Key::presetNext));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setSize(kArrowSize, kArrowSize);
  }
  void paintButton(juce::Graphics& g, bool over, bool) override {
    Icons::draw(g, direction_ < 0 ? Icon::ChevronLeft : Icon::ChevronRight, getLocalBounds().toFloat().reduced(8.0f),
                over ? theme::kAmber : theme::kWhite, 1.5f);
  }

private:
  int direction_;
};

class StageView::Exit : public Clickable {
public:
  Exit() {
    setTitle("Leave Stage");
    setHelpText(help::text(help::Key::leaveStage));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setSize(76, 32);
  }
  void paintButton(juce::Graphics& g, bool over, bool) override {
    const auto box = getLocalBounds().toFloat();
    g.setColour(over ? theme::kWhite : theme::kGray);
    g.drawRoundedRectangle(box.reduced(0.5f), 5.0f, 1.0f);
    g.setFont(Fonts::panel(11.0f));
    g.drawText("LEAVE", box, juce::Justification::centred, false);
  }
};

StageView::StageView(Services& services)
    : services_(services),
      tuner_(services.backend, services.clock),
      input_(services.meters, services.clock, MeterStore::mainId(true), "Input"),
      output_(services.meters, services.clock, MeterStore::mainId(false), "Output"),
      exit_(std::make_unique<Exit>()),
      prev_(std::make_unique<Arrow>(-1)),
      next_(std::make_unique<Arrow>(1)) {
  a11y::makeGroup(*this, "Stage");
  setOpaque(true);
  setWantsKeyboardFocus(true);
  addAndMakeVisible(input_);
  addAndMakeVisible(output_);
  exit_->onClick = [this] { if (onExit) onExit(); };
  prev_->onClick = [this] { if (onStep) onStep(-1); };
  next_->onClick = [this] { if (onStep) onStep(1); };
  for (juce::Component* c : std::initializer_list<juce::Component*>{exit_.get(), prev_.get(), next_.get()}) addAndMakeVisible(*c);
  for (int i = 0; i < kSwitches; ++i) {
    auto& stomp = stomps_[static_cast<size_t>(i)] = std::make_unique<Stomp>();
    stomp->setHelpText(help::text(i < kNumSnapshots ? help::Key::snapshot : help::Key::stageBlock));
    stomp->onClick = [this, i] { press(i); };
    addChildComponent(*stomp);
  }
  tuner_.onChange = [this] { repaint(tunerArea()); };
  services_.chain.addListener(this);
  services_.presets.addListener(this);
  chainChanged(services_.chain.state());
}

StageView::~StageView() {
  services_.presets.removeListener(this);
  services_.chain.removeListener(this);
}

void StageView::chainChanged(const ChainState& state) {
  preset_ = state.preset ? state.preset->name : juce::String("Unsaved rig");
  place_ = {};
  const auto& presets = services_.presets.presets();
  for (size_t i = 0; i < presets.size(); ++i)
    if (state.preset && presets[i].id == state.preset->id)
      place_ = juce::String(static_cast<int>(i) + 1) + " / " + juce::String(static_cast<int>(presets.size()));

  for (int i = 0; i < kNumSnapshots; ++i) {
    const auto index = static_cast<size_t>(i);
    const auto letter = juce::String::charToString(static_cast<juce::juce_wchar>('A' + i));
    const auto& name = state.snapshotNames[index];
    stomps_[index]->set(name.isEmpty() ? letter : name, name.isEmpty() ? juce::String() : letter, i == state.activeSnapshot);
    stomps_[index]->setVisible(true);
  }
  // Pedals first, in signal order, then whatever else the rig has.
  std::vector<const ChainItem*> blocks;
  for (const bool pedals : {true, false})
    for (const auto side : kChainSides)
      if (state.live(side))
        for (const auto& item : state.lane(side))
          if (item.isTone() && (item.fx.has_value() || item.tone.gear == "pedal") == pedals) blocks.push_back(&item);
  for (size_t i = kNumSnapshots; i < kSwitches; ++i) {
    const auto at = i - kNumSnapshots;
    const bool used = at < blocks.size();
    stomps_[i]->setVisible(used);
    blocks_[i] = used ? blocks[at]->blockId : std::string();
    if (used)
      stomps_[i]->set(services_.identity.shown(*blocks[at]).tone.title,
                      blocks[at]->fx ? juce::String() : labels::gear(blocks[at]->tone.gear), blocks[at]->params.enabled);
  }
  repaint();
}

void StageView::press(int index) {
  if (index < kNumSnapshots) {
    services_.chain.selectSnapshot(index);
    return;
  }
  const auto& id = blocks_[static_cast<size_t>(index)];
  if (const auto* block = services_.chain.state().findBlock(id)) {
    services_.chain.setBlockParam(id, "enabled", !block->params.enabled);
    services_.chain.refresh();  // the lamp answers the press, not the next tick
  }
}

bool StageView::keyPressed(const juce::KeyPress& key) {
  const int number = static_cast<int>(key.getTextCharacter()) - '1';
  if (juce::isPositiveAndBelow(number, kSwitches) && stomps_[static_cast<size_t>(number)]->isVisible()) {
    press(number);
    return true;
  }
  const bool back = key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::pageUpKey);
  if (back || key.isKeyCode(juce::KeyPress::rightKey) || key.isKeyCode(juce::KeyPress::pageDownKey)) {
    if (onStep) onStep(back ? -1 : 1);
    return true;
  }
  return false;
}

void StageView::resized() {
  auto area = getLocalBounds();
  exit_->setTopLeftPosition(getWidth() - kPad - exit_->getWidth(), (kTopHeight - exit_->getHeight()) / 2);

  auto floor = area.removeFromBottom(kFloorHeight).reduced(kPad, 0).withTrimmedTop(12);
  const int pitch = floor.getWidth() / kSwitches;
  for (int i = 0; i < kSwitches; ++i)
    stomps_[static_cast<size_t>(i)]->setBounds(floor.getX() + i * pitch, floor.getY(), pitch, floor.getHeight());

  area.removeFromTop(kTopHeight);
  area.reduce(kPad, 0);
  const auto meter = juce::Rectangle<int>(kMeterWidth, juce::roundToInt(kMeterWidth / 1.548f));
  input_.setBounds(meter.withCentre({area.getX() + kMeterWidth / 2, area.getCentreY()}));
  output_.setBounds(meter.withCentre({area.getRight() - kMeterWidth / 2, area.getCentreY()}));
  const int nameY = area.getCentreY() - 34;
  prev_->setCentrePosition(input_.getRight() + 16 + kArrowSize / 2, nameY);
  next_->setCentrePosition(output_.getX() - 16 - kArrowSize / 2, nameY);
}

juce::Rectangle<int> StageView::tunerArea() const {
  return juce::Rectangle<int>(prev_->getRight(), next_->getY() + kArrowSize + 14, next_->getX() - prev_->getRight(), 92);
}

void StageView::paint(juce::Graphics& g) {
  g.fillAll(theme::kBlack);
  Brand::drawStudioMark(g, juce::Rectangle<float>(26, 26).withPosition(kPad, (kTopHeight - 26) / 2.0f), theme::kWhite);

  const auto floor = getLocalBounds().removeFromBottom(kFloorHeight).toFloat();
  equipment::draw(g, "panel", floor);
  paint::hairlineH(g, 0, floor.getRight(), floor.getY(), theme::kWhite.withAlpha(0.22f));
  g.setColour(theme::kBlack.withAlpha(0.6f));  // the seam between snapshots and pedals
  g.fillRect(juce::Rectangle<float>(1.0f, floor.getHeight() - 48.0f).withCentre({floor.getCentreX(), floor.getCentreY()}));

  // The name as large as it fits.
  const juce::Rectangle<int> name(prev_->getRight(), prev_->getBounds().getCentreY() - 36, next_->getX() - prev_->getRight(), 72);
  float px = kNamePx;
  while (px > kNameMinPx && juce::GlyphArrangement::getStringWidth(Fonts::panel(px), preset_) > name.getWidth() - 8) px -= 2.0f;
  g.setColour(theme::kWhite);
  g.setFont(Fonts::panel(px));
  g.drawText(preset_, name, juce::Justification::centred, true);
  g.setColour(theme::kGray);
  g.setFont(Fonts::mono(13.0f));
  g.drawText(place_, name.withY(name.getY() - 18).withHeight(18), juce::Justification::centred, false);

  // The tuner: the note, and a lamp on a rail that sits still when in tune.
  const auto& reading = tuner_.state();
  auto area = tunerArea().toFloat();
  const bool inTune = reading.hasSignal && std::abs(reading.cents) < 3.0f;
  g.setColour(!reading.hasSignal ? theme::kGray.withAlpha(0.5f) : inTune ? theme::kInTune : theme::kAmber);
  g.setFont(Fonts::panel(44.0f));
  g.drawText(reading.note.isEmpty() ? juce::String("–") : reading.note, area.removeFromTop(54.0f), juce::Justification::centred, false);
  const auto rail = area.withTrimmedTop(8.0f).removeFromTop(24.0f).withSizeKeepingCentre(juce::jmin(340.0f, area.getWidth() - 40.0f), 24.0f);
  g.setColour(theme::kGray.withAlpha(0.45f));
  for (int i = -5; i <= 5; ++i) {
    const float h = i == 0 ? 14.0f : 6.0f;
    g.fillRect(juce::Rectangle<float>(1.0f, h).withCentre({rail.getCentreX() + static_cast<float>(i) * rail.getWidth() / 10.0f, rail.getCentreY()}));
  }
  if (!reading.hasSignal) return;
  const juce::Point<float> lamp(rail.getCentreX() + juce::jlimit(-50.0f, 50.0f, reading.cents) / 50.0f * rail.getWidth() / 2.0f, rail.getCentreY());
  const auto colour = inTune ? theme::kInTune : theme::kAmber;
  g.setColour(colour.withAlpha(0.25f));
  g.fillEllipse(juce::Rectangle<float>(20, 20).withCentre(lamp));
  g.setColour(colour);
  g.fillEllipse(juce::Rectangle<float>(9, 9).withCentre(lamp));
}

}  // namespace t3k::ui
