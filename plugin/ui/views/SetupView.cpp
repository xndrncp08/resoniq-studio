#include "SetupView.h"

#include "core/Brand.h"
#include "core/Equipment.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "gallery/Cable.h"
#include "gallery/GalleryGeometry.h"
#include "widgets/Clickable.h"
#include "widgets/Hardware.h"
#include "widgets/NeedleMeter.h"
#include "widgets/form/FormControls.h"
#include "widgets/form/SelectField.h"

namespace t3k::ui {

namespace {
constexpr int kPad = 28, kTop = 60, kFoot = 92, kTitle = 86;
constexpr int kPlateLeast = 208, kPlateMost = 380, kPlatePad = 16;
constexpr int kRow = 38, kWords = 50;  // a plate's keys, and what it says
constexpr int kPlateRows = 210;        // all of a plate but its needle
constexpr float kMostWide = 1360.0f;
constexpr float kPedal = 178.0f, kGear = 250.0f;  // how tall a piece stands
constexpr float kTall = gallery::kLip / gallery::kLipShare;
constexpr float kMeterShape = 1.548f;
constexpr float kHeardDb = -36.0f;  // a string, and not the room
constexpr int kLightMs = 700, kLandMs = 420;
constexpr const char* kFirstRig = "Matchless Crunch";  // amp and cabinet, a little drive

std::vector<SelectField::Option> options(const std::vector<juce::String>& devices, const juce::String& current) {
  std::vector<SelectField::Option> list;
  if (current.isNotEmpty() && std::find(devices.begin(), devices.end(), current) == devices.end())
    list.push_back({current, current + " (disconnected)", {}});
  for (const auto& name : devices) list.push_back({name, name, {}});
  return list;
}

std::vector<ChainItem> gearOf(const ChainState& state) {
  std::vector<ChainItem> gear;
  for (const auto side : kChainSides)
    if (state.live(side))
      for (const auto& item : state.lane(side))
        if (item.isTone()) gear.push_back(item);
  return gear;
}
}  // namespace

// One end of the cable: a panel with a needle, the device, and one line saying
// what to do next.
class SetupView::Plate : public a11y::AccessibleGroup {
public:
  Plate(const juce::String& name, std::unique_ptr<NeedleMeter> meter, const juce::String& deviceName)
      : AccessibleGroup(name), device(deviceName), meter_(std::move(meter)), name_(name) {
    addAndMakeVisible(*meter_);
    addAndMakeVisible(device);
  }

  void say(const juce::String& text, bool lit) {
    if (text == text_ && lit == lit_) return;
    text_ = text;
    lit_ = lit;
    setDescription(text);
    help::announce(name_ + ": " + text);
    repaint();
  }
  bool lit() const { return lit_; }

  void paint(juce::Graphics& g) override {
    const auto box = getLocalBounds().toFloat();
    paint::fill(g, box, theme::kPanelCorner, theme::kPanelBg);
    paint::border(g, box, theme::kPanelCorner, theme::kBorder);
    auto area = getLocalBounds().reduced(kPlatePad);
    auto heading = area.removeFromTop(16);
    paint::panelHeading(g, heading, name_);
    const auto lamp = heading.removeFromRight(16).toFloat().getCentre();
    if (lit_) {
      hardware::drawLamp(g, lamp, 11.0f);
    } else {
      g.setColour(theme::kTitanium.withAlpha(0.45f));
      g.fillEllipse(juce::Rectangle<float>(8.5f, 8.5f).withCentre(lamp));
      g.setColour(juce::Colour(0xff2a1507));
      g.fillEllipse(juce::Rectangle<float>(5.5f, 5.5f).withCentre(lamp));
    }
    g.setColour(lit_ ? theme::kWhite : theme::kGray);
    g.setFont(Fonts::sans(13.0f));
    g.drawFittedText(text_, words_, juce::Justification::topLeft, 3, 1.0f);
  }

  void resized() override {
    auto area = getLocalBounds().reduced(kPlatePad);
    area.removeFromTop(16 + 10);
    // The same places on both plates, whether or not there is a row of keys.
    const int field = juce::roundToInt(device.heightFor(static_cast<float>(area.getWidth())));
    const int room = area.getHeight() - field - kRow - kWords - 20;
    meter_->setBounds(area.removeFromTop(juce::jmin(room, juce::roundToInt(static_cast<float>(area.getWidth()) / kMeterShape))));
    area.removeFromTop(12);
    device.setBounds(area.removeFromTop(field));
    area.removeFromTop(8);
    layOutKeys(area);
    words_ = area.withHeight(kWords);
  }

  SelectField device;

protected:
  virtual void layOutKeys(juce::Rectangle<int>&) {}

private:
  std::unique_ptr<NeedleMeter> meter_;
  const juce::String name_;
  juce::String text_;
  juce::Rectangle<int> words_;
  bool lit_ = false;
};

class SetupView::Input : public Plate {
public:
  Input(Services& services, std::function<void()> changed)
      : Plate("What you play", std::make_unique<NeedleMeter>(services.clock, [this] { return peak(); }, "Input"), "Input device"),
        services_(services),
        changed_(std::move(changed)),
        // The interface itself, not the engine: that hears nothing while muted.
        levels_(services.backend, services.clock, [this] { listen(); }),
        allow_("Allow the input", FormButton::outlined()) {
    device.setPlaceholder("Choose an interface");
    device.onChange = [this](const juce::String& name) {
      heard_ = false;
      auto& dev = services_.audioDevice;
      const auto& state = dev.state();
      const auto error = state && !state->separateIO ? dev.setLinkedDevice(name) : dev.setInputDevice(name);
      if (error.isNotEmpty()) services_.toast.show(error);
    };
    allow_.onClick = [this] { services_.audioDevice.openMicSettings(); };
    addChildComponent(allow_);
    sync();
  }

  bool heard() const { return heard_; }

  void sync() {
    const auto& maybe = services_.audioDevice.state();
    if (!maybe) return say("Looking for your interface.", false);
    const auto& s = *maybe;
    const auto& name = s.separateIO ? s.inputDevice : s.outputDevice;
    const auto& devices = s.separateIO ? s.inputDevices : s.outputDevices;
    device.setOptions(options(devices, name));
    device.setValue(name.isEmpty() ? std::nullopt : std::optional<juce::String>(name));
    const bool denied = s.micPermission == MicPermission::denied;
    if (denied != allow_.isVisible()) {
      allow_.setVisible(denied);
      resized();
    }
    if (denied) say("macOS is keeping the input from Studio.", false);
    else if (name.isEmpty()) say("Connect your interface, then choose it here.", false);
    else if (!s.deviceOpen) say("This device did not open. Plug it in again, or choose another.", false);
    else if (heard_) say("Hearing you.", true);
    else say("Play a string.", false);
  }

private:
  float peak() const {
    float db = AudioInputLevels::kFloorDb;
    for (const float level : levels_.levels()) db = juce::jmax(db, level);
    return db;
  }
  void listen() {
    if (heard_ || peak() < kHeardDb) return;
    heard_ = true;
    changed_();
  }
  void layOutKeys(juce::Rectangle<int>& area) override {
    if (allow_.isVisible()) allow_.setBounds(area.removeFromTop(kRow).withHeight(30));
  }

  Services& services_;
  std::function<void()> changed_;
  AudioInputLevels levels_;
  FormButton allow_;
  bool heard_ = false;
};

class SetupView::Output : public Plate {
public:
  explicit Output(Services& services)
      : Plate("What you hear",
              std::make_unique<NeedleMeter>(services.clock, [&services] { return services.meters.level(MeterStore::mainId(false)); }, "Output"),
              "Output device"),
        services_(services),
        test_("Test", FormButton::outlined()) {
    device.setPlaceholder("Choose where you listen");
    device.onChange = [this](const juce::String& name) { report(services_.audioDevice.setOutputDevice(name)); };
    hear_.setTitle("Hear yourself");
    hear_.onChange = [this](bool on) { report(services_.audioDevice.setHearYourself(on)); };
    test_.setTitle("Play a test tone");
    test_.onClick = [this] { report(services_.audioDevice.playTestTone()); };
    addAndMakeVisible(hear_);
    addAndMakeVisible(test_);
    sync();
  }

  void sync() {
    const auto& maybe = services_.audioDevice.state();
    if (!maybe) return say({}, false);
    const auto& s = *maybe;
    device.setOptions(options(s.outputDevices, s.outputDevice));
    device.setValue(s.outputDevice.isEmpty() ? std::nullopt : std::optional<juce::String>(s.outputDevice));
    device.setDisabled(!s.separateIO);  // one device for both: chosen at the input
    hear_.setValue(s.hearYourself);
    const bool open = s.deviceOpen && s.outputDevice.isNotEmpty();
    test_.setEnabled(open);
    if (s.outputDevice.isEmpty()) say("Choose where you listen.", false);
    else if (!s.hearYourself) say("Use headphones, then switch this on: speakers feed back.", false);
    else if (s.feedbackRisk) say("Keep the volume down: this microphone hears these speakers.", open);
    else say(open ? "You hear the rig here." : "This device did not open.", open);
  }

  void paint(juce::Graphics& g) override {
    Plate::paint(g);
    paint::text(g, "Hear yourself", row_, Fonts::sans(13.0f), theme::kWhite);
  }

private:
  void report(const juce::String& error) {
    if (error.isNotEmpty()) services_.toast.show(error);
  }
  void layOutKeys(juce::Rectangle<int>& area) override {
    auto row = area.removeFromTop(kRow).withHeight(30);
    test_.setVisible(row.getWidth() >= 210);
    if (test_.isVisible())
      test_.setBounds(row.removeFromRight(test_.preferredWidth()).withSizeKeepingCentre(test_.preferredWidth(), juce::jmin(28, test_.preferredHeight())));
    row.removeFromRight(8);
    hear_.setBounds(row.removeFromLeft(40).withSizeKeepingCentre(40, 24));
    row_ = row.withTrimmedLeft(8);
  }

  Services& services_;
  PillToggle hear_;
  FormButton test_;
  juce::Rectangle<int> row_;
};

class SetupView::Arrow : public Clickable {
public:
  explicit Arrow(int direction) : direction_(direction) {
    setTitle(direction < 0 ? "Previous rig" : "Next rig");
    setHelpText(help::text(direction < 0 ? help::Key::presetPrev : help::Key::presetNext));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setSize(36, 36);
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    paint::key(g, getLocalBounds().toFloat(), {over, down, false});
    Icons::draw(g, direction_ < 0 ? Icon::ChevronLeft : Icon::ChevronRight, getLocalBounds().toFloat().reduced(9.0f), theme::kWhite, 1.8f);
  }

private:
  const int direction_;
};

class SetupView::Start : public Clickable {
public:
  Start(const juce::String& label, int width, int height, bool plain) : Clickable(label), plain_(plain) {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setSize(width, height);
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const auto box = getLocalBounds().toFloat();
    if (!plain_) paint::key(g, box, {over, down, getToggleState()});
    paint::text(g, getButtonText().toUpperCase(), getLocalBounds().translated(0, down && !plain_ ? 1 : 0), Fonts::panel(plain_ ? 10.0f : 12.0f),
                getToggleState() ? theme::kAmber : over || !plain_ ? theme::kWhite : theme::kGray, juce::Justification::centred);
    if (hasKeyboardFocus(false)) paint::border(g, box, theme::kKeyCorner, theme::kAmber.withAlpha(0.65f));
  }

private:
  const bool plain_;
};

SetupView::SetupView(Services& services)
    : services_(services),
      input_(std::make_unique<Input>(services, [this] { signalChanged(); })),
      output_(std::make_unique<Output>(services)),
      prev_(std::make_unique<Arrow>(-1)),
      next_(std::make_unique<Arrow>(1)),
      start_(std::make_unique<Start>("Start playing", 188, 44, false)),
      skip_(std::make_unique<Start>("Skip", 60, 32, true)),
      land_(*this,
            [this](float t) {
              for (size_t i = 0; i < images_.size(); ++i) {
                // One after another, in signal order.
                const float own = juce::jlimit(0.0f, 1.0f, t * 1.6f - 0.6f * static_cast<float>(i) / static_cast<float>(images_.size()));
                images_[i]->setAlpha(own);
                images_[i]->setTransform(juce::AffineTransform::translation(0.0f, (own - 1.0f) * 14.0f));
              }
            },
            1.0f),
      flow_(*this, [this](float) { repaint(bench()); }) {
  a11y::makeGroup(*this, "Set up");
  setOpaque(true);
  setWantsKeyboardFocus(true);
  prev_->onClick = [this] { if (onStep) onStep(-1); };
  next_->onClick = [this] { if (onStep) onStep(1); };
  for (auto* key : {start_.get(), skip_.get()}) key->onClick = [this] { if (onDone) onDone(); };
  for (juce::Component* c : std::initializer_list<juce::Component*>{input_.get(), prev_.get(), next_.get(), output_.get(), start_.get(), skip_.get()})
    addAndMakeVisible(*c);
  services_.chain.addListener(this);
  services_.presets.addListener(this);
  services_.audioDevice.addListener(this);
  chainChanged(services_.chain.state());
  offerRig();
  signalChanged();
}

SetupView::~SetupView() {
  services_.audioDevice.removeListener(this);
  services_.presets.removeListener(this);
  services_.chain.removeListener(this);
}

void SetupView::offerRig() {
  const auto& presets = services_.presets.presets();
  if (offered_ || presets.empty()) return;
  offered_ = true;
  if (!gear_.empty()) return;
  const auto first = std::find_if(presets.begin(), presets.end(), [](const PresetInfo& p) { return p.factory && p.name == kFirstRig; });
  services_.presets.load(first != presets.end() ? first->id : presets.front().id);
}

void SetupView::chainChanged(const ChainState& state) {
  auto gear = gearOf(state);
  const auto id = [](const ChainItem& item) { return item.blockId; };
  const bool same = std::equal(gear.begin(), gear.end(), gear_.begin(), gear_.end(), [&](const auto& a, const auto& b) { return id(a) == id(b); });
  gear_ = std::move(gear);
  rig_ = state.preset ? state.preset->name : juce::String(gear_.empty() ? "" : "Your rig");
  place_ = {};
  const auto& presets = services_.presets.presets();
  for (size_t i = 0; i < presets.size(); ++i)
    if (state.preset && presets[i].id == state.preset->id)
      place_ = juce::String(static_cast<int>(i) + 1) + " / " + juce::String(static_cast<int>(presets.size()));
  prev_->setVisible(!presets.empty());
  next_->setVisible(!presets.empty());
  if (!same) {
    images_.clear();
    for (size_t i = 0; i < gear_.size(); ++i) addAndMakeVisible(*images_.emplace_back(std::make_unique<HardwareImage>()));
  }
  for (size_t i = 0; i < gear_.size(); ++i) {
    images_[i]->setBlock(gear_[i]);
    images_[i]->setOn(gear_[i].params.enabled);
  }
  placeGear();
  if (!same) {
    land_.snap(0.0f);
    land_.animateTo(1.0f, kLandMs);
  }
}

void SetupView::signalChanged() {
  input_->sync();
  output_->sync();
  // Halfway is as far as the rig: the last cable waits for somewhere to go.
  const float reach = !input_->lit() ? 0.0f : output_->lit() ? 1.0f : 0.5f;
  start_->setToggleState(reach >= 1.0f, juce::dontSendNotification);
  start_->repaint();
  if (juce::exactlyEqual(reach_, reach)) return;
  reach_ = reach;
  flow_.animateTo(reach, kLightMs);
}

float SetupView::scale() const {
  return juce::jlimit(0.8f, 1.7f, juce::jmin(static_cast<float>(getWidth()) / 1280.0f, static_cast<float>(getHeight()) / 800.0f));
}

juce::Rectangle<int> SetupView::bench() const {
  return getLocalBounds().withTrimmedTop(kTop + (low() ? 8 : juce::roundToInt(kTitle * scale()))).withTrimmedBottom(kFoot);
}

void SetupView::resized() {
  skip_->setTopLeftPosition(getWidth() - kPad - skip_->getWidth(), (kTop - skip_->getHeight()) / 2);
  auto area = bench();
  area = area.withSizeKeepingCentre(juce::jmin(getWidth() - 2 * kPad, juce::roundToInt(kMostWide * scale())), area.getHeight());
  const int plate = juce::jlimit(kPlateLeast, kPlateMost, area.getWidth() / 5);
  const int tall = juce::jmin(area.getHeight(), kPlateRows + juce::roundToInt(static_cast<float>(plate - 2 * kPlatePad) / kMeterShape));
  input_->setBounds(area.removeFromLeft(plate).withSizeKeepingCentre(plate, tall));
  output_->setBounds(area.removeFromRight(plate).withSizeKeepingCentre(plate, tall));

  // The rig's name between its arrows, and Start under the output it leads to.
  const int footY = getHeight() - kFoot / 2;
  start_->setTopLeftPosition(output_->getRight() - start_->getWidth(), footY - start_->getHeight() / 2);
  const int left = input_->getX(), room = start_->getX() - 20 - left;
  const bool centred = getWidth() / 2 + 210 < start_->getX();
  const int middle = centred ? getWidth() / 2 : left + room / 2, reach = centred ? 190 : room / 2 - prev_->getWidth() / 2;
  prev_->setCentrePosition(middle - reach, footY);
  next_->setCentrePosition(middle + reach, footY);
  placeGear();
}

void SetupView::placeGear() {
  places_.clear();
  if (getWidth() == 0) return;
  foot_ = static_cast<float>(input_->getBottom()) - 6.0f;
  const float stand = foot_ - kTall * 0.52f, s = scale();
  cableY_ = stand - kPedal * s * 0.62f;
  const auto shelf = juce::Rectangle<float>::leftTopRightBottom(static_cast<float>(input_->getRight()) + 22.0f, static_cast<float>(bench().getY()),
                                                                static_cast<float>(output_->getX()) - 22.0f, stand);
  if (gear_.empty()) return;
  const float cell = juce::jmin(shelf.getWidth() / static_cast<float>(gear_.size()), 300.0f * s);
  float x = shelf.getCentreX() - cell * static_cast<float>(gear_.size()) / 2;
  for (size_t i = 0; i < gear_.size(); ++i, x += cell) {
    // To one scale, as far as there is room: a pedal is not as large as a cabinet.
    const bool pedal = gear_[i].fx || gear_[i].tone.gear == "pedal";
    const auto spot = shelf.withX(x).withWidth(cell).reduced(juce::jmin(14.0f, cell * 0.06f), 0.0f)
                          .withTop(juce::jmax(shelf.getY(), stand - (pedal ? kPedal : kGear) * s)).getSmallestIntegerContainer();
    images_[i]->setBounds(spot);
    images_[i]->setCableY(cableY_ - static_cast<float>(spot.getY()));
    places_.push_back(hardware::placeIn(gear_[i], spot.toFloat(), cableY_));
  }
  repaint();
}

void SetupView::paint(juce::Graphics& g) {
  const auto all = getLocalBounds().toFloat();
  g.fillAll(theme::kBlack);
  equipment::tile(g, "wall", all, 288.0f);
  // The light falls on the rig.
  const juce::Point<float> lit(all.getCentreX(), static_cast<float>(bench().getCentreY()));
  g.setGradientFill(juce::ColourGradient(theme::kBlack.withAlpha(0.20f), lit.x, lit.y, theme::kBlack.withAlpha(0.88f),
                                         lit.x + juce::jmax(all.getWidth(), all.getHeight()) * 0.6f, lit.y, true));
  g.fillRect(all);
  Brand::drawStudioMark(g, juce::Rectangle<float>(26, 26).withPosition(kPad, (kTop - 26) / 2.0f), theme::kWhite);

  const float s = scale();
  auto title = getLocalBounds().withTrimmedTop(low() ? 10 : kTop - 14);
  paint::text(g, "Plug in", title.removeFromTop(juce::roundToInt(44 * juce::jmax(1.0f, s))), Fonts::panel(low() ? 26.0f : 32.0f * juce::jmax(1.0f, s)), theme::kWhite,
              juce::Justification::centred);
  if (!low())
    paint::text(g, "Where your guitar comes in, where you hear it, and a rig between them.", title.removeFromTop(24), Fonts::sans(14.0f), theme::kGray,
                juce::Justification::centred);

  const juce::Rectangle<float> board(0.0f, foot_ - kTall, all.getWidth(), kTall);
  const auto under = board.withY(board.getBottom()).withHeight(26.0f);
  g.setGradientFill(juce::ColourGradient::vertical(theme::kBlack.withAlpha(0.7f), under.getY(), theme::kBlack.withAlpha(0.0f), under.getBottom()));
  g.fillRect(under);
  equipment::tile(g, "ledge", board, kTall);

  // From one plate through each piece to the other, lit as far as the signal gets.
  const float left = static_cast<float>(input_->getRight()), right = static_cast<float>(output_->getX());
  std::vector<juce::Path> cables;
  juce::Point<float> from(left, cableY_);
  for (const auto& place : places_) {
    cables.push_back(gallery::cablePath(from, place.in.translated(place.jacks ? 2 - gallery::kPlugLength : 0, 0), cableY_, false));
    from = place.out.translated(place.jacks ? gallery::kPlugLength - 2 : 0, 0);
  }
  const float rigEnd = places_.empty() ? (left + right) / 2 : from.x;
  cables.push_back(gallery::cablePath(from, {right, cableY_}, cableY_, false));
  for (const auto& cable : cables) gallery::drawCable(g, cable, {});
  if (const float flow = flow_.value(); flow > 0.0f) {
    const float edge = flow <= 0.5f ? juce::jmap(flow * 2, left, rigEnd) : juce::jmap(flow * 2 - 1, rigEnd, right);
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(getLocalBounds().withRight(juce::roundToInt(edge)));
    for (const auto& cable : cables) gallery::drawCable(g, cable, {theme::kAmber, 0.0f, 0.8f});
  }
  for (const auto& place : places_)
    if (place.jacks) {
      gallery::drawPlug(g, place.in, -1);
      gallery::drawPlug(g, place.out, 1);
    }

  const auto name = juce::Rectangle<int>::leftTopRightBottom(prev_->getRight() + 8, prev_->getY() - 4, next_->getX() - 8, prev_->getBottom() + 6);
  paint::text(g, rig_, name.withTrimmedBottom(16), Fonts::sans(17.0f, true), theme::kWhite, juce::Justification::centred);
  paint::text(g, place_, name.withTop(name.getBottom() - 16), Fonts::mono(10.5f), theme::kGray, juce::Justification::centred);
}

}  // namespace t3k::ui
