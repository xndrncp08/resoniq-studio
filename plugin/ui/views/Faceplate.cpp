#include "Faceplate.h"

#include <algorithm>
#include <array>
#include <utility>

#include "core/CustomIcons.h"
#include "core/Fonts.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "rig/MacroTargets.h"
#include "widgets/Clickable.h"
#include "widgets/Popover.h"

namespace t3k::ui {

namespace {

constexpr int kHeadingY = 9, kHeadingHeight = 14;
constexpr int kFootPad = 10;
constexpr int kModulePad = 18;  // each side of a module's controls, with room for everything
constexpr int kLeastPad = 6;    // in a narrow window
constexpr int kMostPad = 44;    // at the most: past it the modules keep to the middle
constexpr float kLeastScale = 0.72f;  // narrower still the plate shrinks to this, and only then scrolls
constexpr int kGroupGap = 10;   // knob ↔ companion within a group
constexpr int kToneGap = 18;    // between the three tone knobs
constexpr int kLadderHeight = 74, kLadderGap = 14;
constexpr int kNeedleWidth = 118, kNeedleHeight = 76, kNeedleGap = 16;
constexpr float kSlant = 7.0f;  // a seam's lean, the angle of the mark's cut
constexpr int kFoldedMeter = 150;
// Chrome boxes in a bottom-aligned row sit on the secondary-knob centreline.
constexpr int kChromeLift = theme::faceplateChromeLift(theme::kKnobSizeSecondary);

// Input mode trigger: [glyph 17][gap 3][chevron 10] + 2px padding + 1px border.
constexpr int kInputModeWidth = 1 + 2 + (theme::kIconSize + 3) + 3 + 10 + 2 + 1;
constexpr int kMenuWidth = 224;  // fits "Stereo Dual Mono (L&R)"
constexpr int kMenuPadTop = 12, kMenuPadSide = 8, kMenuPadBottom = 8;
constexpr int kMenuTitleHeight = 13;  // 11px/600 line
constexpr int kMenuTitlePadBottom = 8;
constexpr int kMenuRowHeight = 33;    // 9px padding + 13px text line
constexpr int kMenuGap = 14;          // bottom: calc(100% + 14)

Knob::Options primaryKnob(const char* label, const KnobScale& scale, float def, help::Key help) {
  Knob::Options o;
  o.label = label;
  o.scale = &scale;
  o.defaultValue = def;
  o.help = help;
  return o;
}

// The input and output knobs, under headings with their names.
Knob::Options levelKnob(const char* label, help::Key help) {
  auto o = primaryKnob(label, scales::gainDb(), 0.5f, help);
  o.caption = "Level";
  return o;
}

Knob::Options secondaryKnob(const char* label, const KnobScale& scale, float def, help::Key help,
                            Knob::Variant variant = Knob::Variant::full) {
  auto o = primaryKnob(label, scale, def, help);
  o.size = theme::kKnobSizeSecondary;
  o.thumb = Knob::Thumb::secondary;
  o.variant = variant;
  return o;
}

// The mode's glyph, shared by the trigger and the menu rows.
void drawModeGlyph(juce::Graphics& g, InputMode mode, juce::Rectangle<float> box, juce::Colour colour) {
  if (mode == InputMode::stereo || mode == InputMode::dualMono) {
    // Both stereo feeds share the one glyph; the row label tells them apart.
    Icons::draw(g, custom_icons::kInputStereo, juce::Rectangle<float>(17, 10).withCentre(box.getCentre()),
                colour);
    return;
  }
  g.setFont(Fonts::mono(11, true));
  g.setColour(colour);
  g.drawText(mode == InputMode::left ? "L" : "R", box, juce::Justification::centred, false);
}

struct ModeOption {
  InputMode mode;
  const char* label;
  help::Key help;
};
// The menu's rows, in order. The first is the Stereo routing worded for a
// mono chain, where it sums; with stereo chains it reads "Stereo" (one
// channel per chain) and the Dual Mono row is dropped (it has nothing to add
// there; native treats the selection as Stereo).
constexpr std::array<ModeOption, 4> kModeOptions{
    ModeOption{InputMode::stereo, "Stereo SUM (L+R)", help::Key::inputModeSum},
    ModeOption{InputMode::dualMono, "Stereo Dual Mono (L&R)", help::Key::inputModeDualMono},
    ModeOption{InputMode::left, "Left", help::Key::inputModeLeft},
    ModeOption{InputMode::right, "Right", help::Key::inputModeRight},
};
constexpr ModeOption kStereoChainsOption{InputMode::stereo, "Stereo", help::Key::inputModeStereo};

}  // namespace

// Input mode
// How a stereo source feeds the chain. The trigger (current glyph + down
// caret) opens a flat floating menu above the plate listing the routings.
// Rows lead with the input mode they belong to, since that is the menu's
// heading: Stereo (the default) shows the two-circle glyph and on a mono
// chain sums the channels ("Stereo SUM (L+R)"), with stereo chains each
// takes its own ("Stereo"). "Stereo Dual Mono (L&R)" (mono chain only) runs
// each channel through its own copy of the chain under the same glyph; L/R
// take only that channel (mirrored onto both). Every non-default routing
// keeps the filled "engaged" look so it's obvious at a glance. With stereo
// chains the Dual Mono row is hidden and a Dual Mono selection shows as
// Stereo (that's what it does there). While a chain branch is active the
// chain has a single mono source, so the stereo feeds are unavailable
// (native enforces the same).
class Faceplate::InputModeButton : public Clickable {
public:
  explicit InputModeButton(Services& services) : Clickable("Input Mode"), services_(services) {
    setSize(kInputModeWidth, theme::kIconBoxSize);
    setHelpText(help::text(help::Key::inputMode));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    onClick = [this] {
      if (menuOpen())
        closeMenu();
      else
        openMenu();
    };
  }

  void setState(InputMode mode, bool branched, bool stereoChains) {
    // Dual Mono has no meaning for stereo chains: present it as Stereo.
    if (stereoChains && mode == InputMode::dualMono) mode = InputMode::stereo;
    if (mode_ == mode && branched_ == branched && stereoChains_ == stereoChains) return;
    mode_ = mode;
    branched_ = branched;
    stereoChains_ = stereoChains;
    repaint();
    if (menuOpen()) {
      closeMenu();
      openMenu();
    }
  }

  void paintButton(juce::Graphics& g, bool, bool) override {
    const auto box = getLocalBounds().toFloat();
    if (mode_ != InputMode::stereo) paint::fill(g, box, theme::kIconBoxRadius, theme::kHighlight);
    auto content = getLocalBounds().reduced(1 + 2, 1);
    drawModeGlyph(g, mode_, content.removeFromLeft(theme::kIconSize + 3).toFloat(), theme::kWhite);
    content.removeFromLeft(3);
    Icons::draw(g, Icon::ChevronDown, juce::Rectangle<float>(10, 10).withCentre(content.toFloat().getCentre()),
                theme::kMuted);
  }

private:
  class Row : public Clickable {
  public:
    Row(const ModeOption& option, bool selected)
        : Clickable(option.label), option_(option), selected_(selected) {
      setHelpText(help::text(option.help));
      setToggleable(true);
      setToggleState(selected, juce::dontSendNotification);
      setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    InputMode mode() const { return option_.mode; }
    void paintButton(juce::Graphics& g, bool highlighted, bool) override {
      if (highlighted) paint::fill(g, getLocalBounds().toFloat(), 8.0f, theme::kHighlight);
      const auto colour = selected_ ? theme::kWhite : theme::kMuted;
      auto content = getLocalBounds().reduced(12, 0);
      drawModeGlyph(g, option_.mode, content.removeFromLeft(theme::kIconBoxSize).toFloat(), colour);
      content.removeFromLeft(12);
      paint::text(g, option_.label, content, Fonts::sans(13), colour);
    }

  private:
    ModeOption option_;
    bool selected_;
  };

  class Menu : public Popover {
  public:
    Menu(InputMode mode, bool branched, bool stereoChains, std::function<void(InputMode)> onPick) {
      for (const auto& entry : kModeOptions) {
        const bool stereoFeed = entry.mode == InputMode::stereo || entry.mode == InputMode::dualMono;
        if (branched && stereoFeed) continue;
        if (stereoChains && entry.mode == InputMode::dualMono) continue;
        const ModeOption& option =
            stereoChains && entry.mode == InputMode::stereo ? kStereoChainsOption : entry;
        auto row = std::make_unique<Row>(option, option.mode == mode);
        row->onClick = [this, onPick, m = option.mode, label = juce::String(option.label)] {
          close();
          onPick(m);
          help::announce(label + " selected");
        };
        addAndMakeVisible(*row);
        rows_.push_back(std::move(row));
      }
      setSize(kMenuWidth, kBorder * 2 + kMenuPadTop + kMenuTitleHeight + kMenuTitlePadBottom +
                              kMenuRowHeight * static_cast<int>(rows_.size()) + kMenuPadBottom);
    }
    void paint(juce::Graphics& g) override {
      const auto box = getLocalBounds().toFloat();
      paint::fill(g, box, theme::kPanelCorner, theme::kPanelBg);
      paint::border(g, box, theme::kPanelCorner, theme::kBorder);
      auto title = contentBounds().reduced(kMenuPadSide, 0).removeFromTop(kMenuPadTop + kMenuTitleHeight);
      title.removeFromTop(kMenuPadTop);
      paint::text(g, "Input Mode", title.reduced(12, 0), Fonts::sans(11, true), theme::kSubtle);
    }
    void resized() override {
      auto area = contentBounds().reduced(kMenuPadSide, 0);
      area.removeFromTop(kMenuPadTop + kMenuTitleHeight + kMenuTitlePadBottom);
      for (auto& row : rows_) row->setBounds(area.removeFromTop(kMenuRowHeight));
    }

  private:
    std::vector<std::unique_ptr<Row>> rows_;
  };

  bool menuOpen() const { return menu_ != nullptr && menu_->isOpen(); }
  void closeMenu() {
    if (menu_ != nullptr) menu_->close();  // kept alive: we may be inside its row's click
  }
  // Rebuilt per open: the row set depends on `branched` and `stereoChains`.
  void openMenu() {
    if (auto* old = menu_.release()) juce::MessageManager::callAsync([old] { delete old; });
    menu_ = std::make_unique<Menu>(mode_, branched_, stereoChains_,
                                   [this](InputMode mode) { services_.chain.setInputMode(mode); });
    menu_->open(*this, Popover::Align::left, kMenuGap, 0, Popover::Placement::above);
  }

  Services& services_;
  InputMode mode_ = InputMode::stereo;
  bool branched_ = false;
  bool stereoChains_ = false;
  std::unique_ptr<Menu> menu_;
};

// The modules' surface, which scrolls when the window is narrower.
class Faceplate::Board : public juce::Component {
public:
  explicit Board(const std::vector<Module>& modules) : modules_(modules) { setInterceptsMouseClicks(false, true); }
  void paint(juce::Graphics& g) override {
    const auto bottom = static_cast<float>(getHeight());
    for (size_t i = 0; i < modules_.size(); ++i) {
      const auto& m = modules_[i];
      paint::panelHeading(g, {m.left, kHeadingY, m.right - m.left, kHeadingHeight}, m.name, juce::Justification::centred);
      if (i == 0) continue;
      const auto x = static_cast<float>(m.left);
      const juce::Line<float> cut(x + kSlant, 0, x - kSlant, bottom);
      g.setColour(theme::kBlack.withAlpha(0.75f));
      g.drawLine(cut, 1.5f);
      g.setColour(theme::kWhite.withAlpha(0.09f));
      g.drawLine({cut.getStartX() + 1.5f, 0, cut.getEndX() + 1.5f, bottom}, 1.0f);
    }
  }

private:
  const std::vector<Module>& modules_;
};

Faceplate::Faceplate(Services& services)
    : services_(services),
      foldedIn_(services.meters, MeterStore::mainId(/*input=*/true), kFoldedMeter, /*vertical=*/false),
      foldedOut_(services.meters, MeterStore::mainId(/*input=*/false), kFoldedMeter, /*vertical=*/false),
      board_(std::make_unique<Board>(modules_)),
      inputMeter_(services.meters, /*input=*/true, kLadderHeight, DbMeter::Labels::left),
      outputMeter_(services.meters, /*input=*/false, kLadderHeight, DbMeter::Labels::right),
      inputNeedle_(services.meters, services.clock, MeterStore::mainId(/*input=*/true), "Input"),
      outputNeedle_(services.meters, services.clock, MeterStore::mainId(/*input=*/false), "Output"),
      input_(services.backend, "inputLevel",
             levelKnob("Input", help::Key::inputLevel)),
      inputMode_(std::make_unique<InputModeButton>(services)),
      gate_(services),
      pitch_(services),
      gateEnabled_(services.backend, "gateEnabled"),
      pitchEnabled_(services.backend, "pitchEnabled"),
      bass_(services.backend, "toneBass",
            primaryKnob("Bass", scales::tone(), 0.5f, help::Key::toneBass)),
      middle_(services.backend, "toneMid",
              primaryKnob("Middle", scales::tone(), 0.5f, help::Key::toneMiddle)),
      treble_(services.backend, "toneTreble",
              primaryKnob("Treble", scales::tone(), 0.5f, help::Key::toneTreble)),
      tonePower_(services.backend, "toneEqEnabled", help::Key::tonePower),
      spread_(services, ImageFeature::spread),
      align_(services, ImageFeature::align),
      autoBalance_(Icon::Equal, ChromeIconButton::Tone::armed, help::Key::autoBalance),
      balance_(services.backend, "outputBalance",
               secondaryKnob("Bal", scales::balanceDb(), 0.5f, help::Key::outputBalance,
                             Knob::Variant::bipolar)),
      output_(services.backend, "outputLevel",
              levelKnob("Output", help::Key::outputLevel)),
      spreadEnabled_(services.backend, "spreadEnabled") {
  a11y::makeGroup(*this, "Global controls");
  setOpaque(true);

  fold_.setHelpText(help::text(help::Key::consoleFold));
  fold_.setTitle("Fold console");
  fold_.setActive(false);
  fold_.onClick = [this] {
    if (onFold) onFold();
  };
  addAndMakeVisible(fold_);
  for (auto* meter : {&foldedIn_, &foldedOut_}) addChildComponent(meter);
  foldedIn_.setClipName("Input");
  foldedOut_.setClipName("Output");
  bed_.addAndMakeVisible(*board_);
  scroller_.setViewedComponent(&bed_, false);
  scroller_.setFocusMargin(kModulePad);
  addAndMakeVisible(scroller_);

  inputSection_.addChildComponent(inputNeedle_);
  inputSection_.addAndMakeVisible(inputMeter_);
  inputSection_.addAndMakeVisible(input_);
  inputSection_.addChildComponent(*inputMode_);
  board_->addAndMakeVisible(inputSection_);
  // The effects start hidden; syncFlags shows what the view settings and
  // the power switches ask for.
  board_->addChildComponent(gate_);
  board_->addChildComponent(pitch_);

  // Powered-off section: knobs + labels dim and go inert; the power button
  // stays outside the dimmed wrapper, bright and clickable.
  for (auto* k : {&bass_, &middle_, &treble_}) toneDim_.addAndMakeVisible(*k);
  toneDim_.setOff(!tonePower_.value(), false);
  tonePower_.onValueChange = [this](bool on) { toneDim_.setOff(!on); };
  toneSection_.addAndMakeVisible(toneDim_);
  toneSection_.addAndMakeVisible(tonePower_);
  board_->addAndMakeVisible(toneSection_);

  // Its hint (the reason it's dimmed) is set by syncFlags.
  imageDim_.addChildComponent(spread_);
  imageDim_.addChildComponent(align_);
  chains_.onToggle = [this](bool stereo) { services_.chain.setStereoMode(stereo); };
  imageSection_.addAndMakeVisible(chains_);
  imageSection_.addAndMakeVisible(imageDim_);
  board_->addAndMakeVisible(imageSection_);

  autoBalance_.onClick = [this] { services_.autoBalance.toggle(); };
  outputSection_.addChildComponent(autoBalance_);
  outputSection_.addChildComponent(balance_);
  outputSection_.addAndMakeVisible(output_);
  outputSection_.addAndMakeVisible(outputMeter_);
  outputSection_.addChildComponent(outputNeedle_);
  board_->addAndMakeVisible(outputSection_);

  // Tab and the group keys run left to right as the console reads. (JUCE's
  // default order is top-to-bottom first, which would put the taller
  // primary knobs ahead of everything else.)
  int order = 1;
  for (juce::Component* peer : std::initializer_list<juce::Component*>{
           &inputSection_, &gate_, &pitch_, &toneSection_, &imageSection_, &outputSection_})
    peer->setExplicitFocusOrder(order++);
  input_.setExplicitFocusOrder(1);
  inputMode_->setExplicitFocusOrder(2);
  toneDim_.setExplicitFocusOrder(1);
  tonePower_.setExplicitFocusOrder(2);
  autoBalance_.setExplicitFocusOrder(1);
  balance_.setExplicitFocusOrder(2);
  output_.setExplicitFocusOrder(3);

  for (auto* p : {&spreadEnabled_, &gateEnabled_, &pitchEnabled_}) p->onChange = [this] { syncFlags(); };
  services_.prefs.addListener(this);
  services_.chain.addListener(this);
  services_.autoBalance.addListener(this);
  services_.macroLearn.addListener(this);
  syncFlags();
}

Faceplate::~Faceplate() {
  services_.macroLearn.removeListener(this);
  services_.autoBalance.removeListener(this);
  services_.chain.removeListener(this);
  services_.prefs.removeListener(this);
}

void Faceplate::autoMeasureChanged() { autoBalance_.setOn(services_.autoBalance.listening()); }

void Faceplate::macroLearnChanged() { macro::markKnobs(*board_, services_.chain.state(), services_.macroLearn.armed() >= 0); }

void Faceplate::prefChanged(const juce::String& key) {
  if (key == UiPrefs::kShowGateControl || key == UiPrefs::kShowPitchControl) syncFlags();
}

void Faceplate::showEffect(juce::Component& group, bool show) {
  show = show || group.hasKeyboardFocus(true);
  if (group.isVisible() == show) return;
  group.setVisible(show);
  layOutBoard();
}

void Faceplate::focusOfChildComponentChanged(FocusChangeType) {
  juce::MessageManager::callAsync([self = juce::Component::SafePointer(this)] {
    if (self != nullptr) self->syncFlags();
  });
}

void Faceplate::syncFlags() {
  const auto& chain = services_.chain.state();

  // Effects: the view setting decides (gate on, pitch off by default),
  // except that a powered effect always shows. A preset or host state that
  // switches one on brings its group out; switching it off again lets the
  // setting hide it.
  showEffect(gate_, services_.prefs.getBool(UiPrefs::kShowGateControl, true) || gateEnabled_.boolValue());
  showEffect(pitch_, services_.prefs.getBool(UiPrefs::kShowPitchControl, false) || pitchEnabled_.boolValue());

  // The rig can drive two distinct output channels at all (stereo host bus /
  // 2+ channel output device). False dims the Spread group and makes it
  // inert, power button included: the feature is unavailable, not merely off.
  const bool stereoOutput = chain.stereoOutput;
  // Two independent chains are running: auto balance shows and the slot
  // swaps Spread for Align. Mono-mode spread doesn't need auto balance: both
  // channels carry the same chain, so their energy already matches.
  const bool stereoChains = chain.stereoEnabled;
  // Dual mono running: the mono chain outputs two real channels (one take
  // each). Spread has nothing to double, so it dims with its own reason;
  // Balance and auto balance apply to the two voices like to two chains.
  const bool dualMono = chain.dualMonoActive;
  // The balance trim is audible (stereo chains on any rig, spread on a
  // stereo rig, or dual mono; on a mono rig it trims the chains inside the
  // mono sum).
  const bool balanceActive = outputImage(chain, spreadEnabled_.boolValue()) != OutputImage::mono;

  if (inputMode_->isVisible() != chain.stereoInput) {
    // The module grows by the button, so the console spreads again.
    inputMode_->setVisible(chain.stereoInput);
    layOutBoard();
  }
  inputMode_->setState(chain.inputMode, stereoChains && chain.branch.has_value(), stereoChains);

  chains_.setStereoEnabled(stereoChains);
  spread_.setVisible(!stereoChains);
  align_.setVisible(stereoChains);
  align_.setMerged(stereoChains && chain.merge.has_value());
  // The dimmed group's hint names the reason (mono rig, or dual mono).
  imageDim_.setHelpText(help::text(dualMono ? help::Key::spreadDualMono : help::Key::spreadMonoOutput));
  imageDim_.setOff(!stereoChains && (!stereoOutput || dualMono));

  const bool companions = autoBalance_.isVisible() || balance_.isVisible();
  autoBalance_.setVisible(stereoChains || dualMono);
  autoBalance_.setOn(services_.autoBalance.listening());
  balance_.setVisible(balanceActive);
  macroLearnChanged();
  if ((autoBalance_.isVisible() || balance_.isVisible()) != companions) layOutBoard();  // a narrow one gave their place away
  syncMeters();
}

void Faceplate::syncMeters() {
  const auto& chain = services_.chain.state();
  // Two input columns whenever both source channels reach the chain (Stereo
  // or Dual Mono); the L/R picks fold onto one.
  inputMeter_.setStereo(chain.stereoInput && (chain.inputMode == InputMode::stereo || chain.inputMode == InputMode::dualMono));
  // The output has two sides only while a stereo-image feature is on (stereo
  // mode, spread, dual mono's two voices, or an IR running in stereo) and the
  // rig can reproduce it. Merged chains stay two-sided unless the merge sums
  // them (an amp after it), and then a stereo IR in the tail images the sum
  // again (stereoIrActive).
  const auto image = outputImage(chain, spreadEnabled_.boolValue());
  const bool stereoChains = image == OutputImage::twoChains && chain.stereoOutput && !(chain.merge && chain.merge->mono);
  outputMeter_.setStereo(stereoChains || image == OutputImage::spread || image == OutputImage::spreadPre ||
                         image == OutputImage::twoVoices || chain.stereoIrActive);
}

void Faceplate::setFolded(bool folded) {
  if (std::exchange(folded_, folded) == folded) return;
  fold_.setIcon(folded ? Icon::ChevronUp : Icon::ChevronDown);
  fold_.setTitle(folded ? "Unfold console" : "Fold console");
  scroller_.setVisible(!folded);
  foldedIn_.setVisible(folded);
  foldedOut_.setVisible(folded);
  resized();
  repaint();
}

void Faceplate::paint(juce::Graphics& g) {
  // A machined top edge over dark metal.
  const auto box = getLocalBounds().toFloat();
  g.setGradientFill(juce::ColourGradient::vertical(theme::kSurfaceRaised.brighter(0.05f), 0, theme::kSurface, box.getBottom()));
  g.fillRect(box);
  paint::hairlineH(g, 0, box.getRight(), 0, theme::kBlack);
  paint::hairlineH(g, 0, box.getRight(), 1, theme::kWhite.withAlpha(0.13f));
  if (!folded_) return;
  const auto label = [&](const DotMeter& meter, const char* name) {
    paint::panelHeading(g, {meter.getX() - 70, 0, 60, getHeight()}, name, juce::Justification::centredRight);
  };
  label(foldedIn_, "Input");
  label(foldedOut_, "Output");
}

void Faceplate::resized() {
  fold_.setTopLeftPosition(getWidth() - fold_.getWidth() - 8, folded_ ? (getHeight() - fold_.getHeight()) / 2 : 6);
  if (folded_) {
    const int y = (getHeight() - foldedIn_.getHeight()) / 2 + 1;
    foldedIn_.setTopLeftPosition(getWidth() / 2 - 40 - foldedIn_.getWidth(), y);
    foldedOut_.setTopLeftPosition(getWidth() / 2 + 110, y);
    return;
  }
  scroller_.setBounds(getLocalBounds().withTrimmedTop(2));
  layOutBoard();
}

void Faceplate::layOutBoard() {
  if (folded_ || scroller_.getWidth() <= 0) return;
  const int primary = theme::kKnobSizePrimary, secondary = theme::kKnobSizeSecondary, box = theme::kIconBoxSize;
  const bool gate = gate_.isVisible(), pitch = pitch_.isVisible();

  // What each module holds, the needles last: they come only once everything
  // else has its room.
  struct Part {
    const char* name;
    int width;
  };
  std::vector<Part> parts;
  const int inputWidth = DbMeter::kWidth + kLadderGap + primary + (inputMode_->isVisible() ? kGroupGap + inputMode_->getWidth() : 0);
  const int companions = box + kGroupGap + secondary + kGroupGap;
  const int outputWidth = companions + primary + kLadderGap + DbMeter::kWidth;
  parts.push_back({"Input", inputWidth});
  if (gate) parts.push_back({"Gate", GateGroup::kWidth});
  if (pitch) parts.push_back({"Pitch", PitchGroup::kWidth});
  parts.push_back({"Tone", 3 * primary + 2 * kToneGap + kGroupGap + box});
  parts.push_back({"Image", StereoModeToggle::kWidth + kLadderGap + StereoImageGroup::kWidth});
  parts.push_back({"Output", outputWidth});
  const int count = static_cast<int>(parts.size());
  const auto total = [&] {
    int sum = 0;
    for (const auto& part : parts) sum += part.width;
    return sum;
  };
  const int room = scroller_.getWidth();
  const bool needles = total() + 2 * (kNeedleWidth + kNeedleGap) + count * 2 * kModulePad <= room;
  if (needles) {
    parts.front().width += kNeedleWidth + kNeedleGap;
    parts.back().width += kNeedleWidth + kNeedleGap;
  }
  inputNeedle_.setVisible(needles);
  outputNeedle_.setVisible(needles);
  // Inactive companions keep their place, unless something needs it.
  const bool balance = autoBalance_.isVisible() || balance_.isVisible() || total() + count * 2 * kModulePad <= room;
  if (!balance) parts.back().width -= companions;
  const int pad = juce::jlimit(kLeastPad, kMostPad, (room - total()) / (2 * count));
  const int width = total() + 2 * pad * count;
  const float scale = juce::jlimit(kLeastScale, 1.0f, static_cast<float>(room) / static_cast<float>(width));
  const auto scaled = [scale](int n) { return juce::roundToInt(static_cast<float>(n) / scale); };
  board_->setTransform(juce::AffineTransform::scale(scale));
  board_->setBounds(0, 0, std::max(scaled(room), width), scaled(scroller_.getHeight()));
  bed_.setSize(std::max(room, juce::roundToInt(static_cast<float>(width) * scale)), scroller_.getHeight());

  // Section children are placed in board coordinates, then the sections
  // shrink around them.
  const std::array<a11y::AccessibleGroup*, 4> sections{&inputSection_, &toneSection_, &imageSection_, &outputSection_};
  for (auto* section : sections) section->setBounds(board_->getLocalBounds());
  const int baseline = board_->getHeight() - kFootPad;  // every label slot ends here
  const int knobBottom = baseline + Knob::kEditorOverflow;
  const auto knobY = [&](int size) { return knobBottom - Knob::heightFor(size); };
  const int chromeY = baseline - box + kChromeLift;
  const int ladderY = baseline - outputMeter_.getHeight();
  const int needleY = baseline - kNeedleHeight;

  modules_.clear();
  int edge = (board_->getWidth() - width) / 2;
  const auto next = [&](size_t i) {
    const int x = edge + pad;
    modules_.push_back({parts[i].name, edge, x + parts[i].width + pad});
    edge = modules_.back().right;
    return x;
  };
  size_t i = 0;

  int x = next(i++);
  if (needles) {
    inputNeedle_.setBounds(x, needleY, kNeedleWidth, kNeedleHeight);
    x += kNeedleWidth + kNeedleGap;
  }
  inputMeter_.setTopLeftPosition(x, ladderY);
  x += DbMeter::kWidth + kLadderGap;
  input_.setTopLeftPosition(x, knobY(primary));
  inputMode_->setTopLeftPosition(x + primary + kGroupGap, chromeY);

  if (gate) gate_.setTopLeftPosition(next(i++), knobY(secondary));
  if (pitch) pitch_.setTopLeftPosition(next(i++), knobY(secondary));

  x = next(i++);
  toneDim_.setBounds(x, knobY(primary), 3 * primary + 2 * kToneGap, Knob::heightFor(primary));
  bass_.setTopLeftPosition(0, 0);
  middle_.setTopLeftPosition(primary + kToneGap, 0);
  treble_.setTopLeftPosition(2 * (primary + kToneGap), 0);
  tonePower_.setTopLeftPosition(toneDim_.getRight() + kGroupGap, chromeY);

  x = next(i++);
  const int imageY = knobBottom - StereoImageGroup::height();
  chains_.setTopLeftPosition(x, imageY + (StereoImageGroup::height() - StereoModeToggle::kHeight) / 2);
  imageDim_.setBounds(x + StereoModeToggle::kWidth + kLadderGap, imageY, StereoImageGroup::kWidth, StereoImageGroup::height());
  spread_.setTopLeftPosition(0, 0);
  align_.setTopLeftPosition(0, 0);

  // [=][Bal][Output]
  x = next(i++);
  autoBalance_.setTopLeftPosition(x, chromeY);
  balance_.setTopLeftPosition(x + box + kGroupGap, knobY(secondary));
  output_.setTopLeftPosition(balance ? x + companions : x, knobY(primary));
  outputMeter_.setTopLeftPosition(output_.getX() + primary + kLadderGap, ladderY);
  if (needles) outputNeedle_.setBounds(outputMeter_.getRight() + kNeedleGap, needleY, kNeedleWidth, kNeedleHeight);

  for (auto* section : sections) section->fitToChildren();
  board_->repaint();
}

}  // namespace t3k::ui
