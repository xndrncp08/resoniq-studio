#include "BlockCard.h"

#include "views/rig/MacroTargets.h"

#include "widgets/Accessible.h"

#include <algorithm>

#include "core/CustomIcons.h"
#include "core/Icons.h"
#include "core/KnobScale.h"
#include "core/Paint.h"
#include "T3kConfig.h"
#include "core/Theme.h"
#include "core/EqMath.h"

namespace t3k::ui {

namespace {
constexpr int kTools = 46, kToolGap = 16;
constexpr int kGap = 14;
constexpr int kImageSize = 92;
constexpr int kImageRadius = 5;
constexpr int kMeterLength = 74;
constexpr int kTrims = 80;
constexpr int kStereoMeterPitch = 8;  // a stereo IR's two Out columns, centre to centre
constexpr int kEqBar = 40, kEqGap = 14;
constexpr const char* kEqOpen = "studio.eqOpen";
constexpr float kImageBusyOpacity = 0.35f;
const juce::Colour kNestedTrack(118, 118, 128);

Knob::Options trimKnob(const char* label, const KnobScale& scale, float defaultValue, help::Key help) {
  Knob::Options o;
  o.label = label;
  o.size = theme::kKnobSizeSecondary;
  o.thumb = Knob::Thumb::secondary;
  o.scale = &scale;
  o.defaultValue = defaultValue;
  o.help = help;
  o.labelOnTop = true;
  return o;
}

}  // namespace

// Calibration gauge: an indicator, not a button. White when the loaded
// model carries calibration data, GRAY when it doesn't.
class BlockCard::Indicator : public juce::Component {
public:
  Indicator() { setSize(theme::kIconBoxSize, theme::kIconBoxSize); }
  void set(bool active) {
    active_ = active;
    setHelpText(help::text(active ? help::Key::blockCalibrated : help::Key::blockUncalibrated));
    repaint();
  }
  void paint(juce::Graphics& g) override {
    Icons::draw(g, Icon::Gauge, juce::Rectangle<float>(theme::kIconSize, theme::kIconSize).withCentre(getLocalBounds().toFloat().getCentre()),
                active_ ? theme::kWhite : theme::kGray);
  }

private:
  bool active_ = false;
};

// An IR block's stereo/mono state (ChainItem::irImage): two circles for
// stereo, one for mono. A button where the choice is the user's, an indicator
// otherwise. Spread builds its image from the left channel, so while it is on
// every IR reads mono and there is nothing to choose.
class BlockCard::IrImageButton : public Clickable {
public:
  IrImageButton() { setSize(theme::kIconBoxSize, theme::kIconBoxSize); }

  void set(IrImage image, bool spread) {
    const bool choice = (image == IrImage::stereo || image == IrImage::monoUser) && !spread;
    stereo_ = choice && image == IrImage::stereo;
    setEnabled(choice);
    setMouseCursor(choice ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    setHelpText(help::text(helpKey(image, spread)));
    repaint();
  }

  void paintButton(juce::Graphics& g, bool, bool) override {
    const auto box = getLocalBounds().toFloat();
    // Mono by choice looks like a switched-off button; mono by circumstance is just a gray glyph.
    if (isEnabled() && !stereo_) paint::fill(g, box, theme::kIconBoxRadius, theme::kHighlight);
    const auto glyph = juce::Rectangle<float>(stereo_ ? 17.4f : 12.0f, 12.0f).withCentre(box.getCentre());
    Icons::draw(g, stereo_ ? custom_icons::kStereoCircles : custom_icons::kCircleBold, glyph,
                stereo_ ? theme::kWhite : theme::kGray);
  }

private:
  static help::Key helpKey(IrImage image, bool spread) {
    switch (image) {
      case IrImage::stereo: return spread ? help::Key::irMonoSpread : help::Key::irStereo;
      case IrImage::monoUser: return spread ? help::Key::irMonoSpread : help::Key::irMonoUser;
      case IrImage::monoNamAfter: return help::Key::irMonoNamAfter;
      case IrImage::monoStereoChains: return help::Key::irMonoStereoChains;
      case IrImage::monoDualMono: return help::Key::irMonoDualMono;
      case IrImage::monoOutput: return help::Key::irMonoOutput;
      case IrImage::monoFile:
      case IrImage::none: break;
    }
    return help::Key::irMonoFile;
  }

  bool stereo_ = false;
};

BlockCard::BlockCard(Services& services, const ChainItem& block, bool namDownstream)
    : services_(services),
      block_(services.identity.shown(block)),
      namDownstream_(namDownstream),
      calibrateInput_(services.backend, "calibrateInput"),
      spreadEnabled_(services.backend, "spreadEnabled"),
      inMeter_(services.meters, MeterStore::blockInId(block.blockId), kMeterLength, /*vertical=*/true),
      outMeter_(services.meters, MeterStore::blockOutId(block.blockId), kMeterLength, /*vertical=*/true),
      outMeterR_(services.meters, MeterStore::blockOutId(block.blockId, MeterStore::Channel::right), kMeterLength,
                 /*vertical=*/true),
      in_(trimKnob("In", scales::gainDb(), 0.5f, help::Key::blockIn)),
      out_(trimKnob("Out", scales::gainDb(), 0.5f, help::Key::blockOut)),
      mix_(trimKnob("Mix", scales::percent(), 1.0f, help::Key::blockMix)),
      image_(services.images),
      meta_(services.images) {
  setOpaque(false);
  buildHeader();
  buildBody();

  calibrateInput_.onChange = [this] { syncHeader(); };
  spreadEnabled_.onChange = [this] { syncFromBlock(); };
  services_.session.addListener(this);
  services_.prefs.addListener(this);
  services_.identity.addListener(this);
  services_.macroLearn.addListener(this);

  // Optimistic control values start from the block; native converges.
  enabled_ = block_.params.enabled;
  normalizeOn_ = block_.params.normalize;
  slimFull_ = isSlimSizeFull(block_.params.slimSize);
  eqOn_ = block_.params.eq.enabled;
  eqPre_ = block_.params.eq.pre;
  syncFromBlock();

  // Expand: orphan nothing yet, fetch the latest tone in the background
  // (metadata re-sync + info pre-warm).
  if (inCatalog() && authenticated()) fetchInfo(/*background=*/true);
  fetchModels();
  setShowEq(services_.prefs.getBool(kEqOpen, true));
}

BlockCard::~BlockCard() {
  services_.macroLearn.removeListener(this);
  services_.identity.removeListener(this);
  services_.prefs.removeListener(this);
  services_.session.removeListener(this);
}

// Construction
void BlockCard::buildHeader() {
  pre_.setToggleable(true);
  power_.onClick = [this] { toggleEnabled(); };
  addAndMakeVisible(power_);

  calibration_ = std::make_unique<Indicator>();
  addChildComponent(*calibration_);

  addAndMakeVisible(eqPill_);
  eqPill_.setInterceptsMouseClicks(false, true);
  eqPower_.onClick = [this] {
    eqOn_ = !eqOn_;
    services_.chain.setBlockEqEnabled(block_.blockId, eqOn_);
    syncHeader();
    if (eqEditor_) eqEditor_->setEqEnabled(eqOn_);
  };
  eqPill_.addChildComponent(eqPower_);
  pre_.onClick = [this] {
    eqPre_ = !eqPre_;
    services_.chain.setBlockEqPre(block_.blockId, eqPre_);
    pre_.setArmed(eqPre_);
  };
  preGroup_.addAndMakeVisible(pre_);
  preGroup_.setSize(pre_.getWidth(), pre_.getHeight());
  eqPill_.addChildComponent(preGroup_);

  auto viewStyle = SegmentedText::selection();
  viewStyle.track = kNestedTrack.withAlpha(0.24f);
  eqView_ = std::make_unique<SegmentedText>(
      std::vector<SegmentedText::Cell>{
          {"Sliders", help::text(help::Key::eqSlidersView), custom_icons::kEqSliders, 16},
          {"Curve", help::text(help::Key::eqCurveView), custom_icons::kEqCurve, 16}},
      viewStyle);
  eqView_->onCellClick = [this](int index) {
    eqViewMode_ = index == 0 ? BlockEqView::View::sliders : BlockEqView::View::graph;
    eqView_->select(index);
    if (eqEditor_) eqEditor_->setView(eqViewMode_);
  };
  eqView_->select(0);
  eqPill_.addChildComponent(*eqView_);

  eq_.onClick = [this] {
    setShowEq(!showEq_);
    services_.prefs.setBool(kEqOpen, showEq_);
  };
  eqPill_.addAndMakeVisible(eq_);

  info_.onClick = [this] { setShowInfo(!showInfo_); };
  addChildComponent(info_);
  share_.onClick = [this] { share(); };
  addChildComponent(share_);
  swap_.onClick = [this] {
    if (onSwap) onSwap();
  };
  addAndMakeVisible(swap_);
  remove_.onClick = [this] { services_.chain.removeBlock(block_.blockId); };
  addAndMakeVisible(remove_);
}

void BlockCard::toggleEnabled() {
  enabled_ = !enabled_;
  services_.chain.setBlockParam(block_.blockId, "enabled", enabled_);
  power_.setOn(enabled_);
  if (isPedal()) pedal_->setOn(enabled_);  // its lamp says so; the knobs stay in reach
  else body_.setOff(!enabled_);
  if (reduction_ != nullptr) reduction_->setOn(enabled_);
}

void BlockCard::buildBody() {
  addAndMakeVisible(body_);
  eqPill_.toFront(false);

  if (block_.fx) {
    pedal_ = std::make_unique<PedalPanel>(*block_.fx->spec);
    pedal_->onChange = [this](const char* param, float value) {
      services_.chain.setPedalParam(block_.blockId, param, static_cast<double>(value));
    };
    pedal_->onToggle = [this] { toggleEnabled(); };
    body_.addAndMakeVisible(*pedal_);
    if (ReductionMeter::fits(block_.fx->spec->id)) {
      reduction_ = std::make_unique<ReductionMeter>(services_.meters, block_.blockId);
      body_.addAndMakeVisible(*reduction_);
    }
    swap_.setVisible(false);  // the engine swaps captures, not pedals
  }

  body_.addAndMakeVisible(inMeter_);
  body_.addAndMakeVisible(outMeter_);
  body_.addChildComponent(outMeterR_);

  in_.onChange = [this](float v) { services_.chain.setBlockParam(block_.blockId, "inputGain", static_cast<double>(v)); };
  out_.onChange = [this](float v) { services_.chain.setBlockParam(block_.blockId, "outputGain", static_cast<double>(v)); };
  mix_.onChange = [this](float v) { services_.chain.setBlockParam(block_.blockId, "mix", static_cast<double>(v)); };
  for (auto* knob : {&in_, &out_, &mix_}) body_.addAndMakeVisible(*knob);

  normalize_.onClick = [this] {
    normalizeOn_ = !normalizeOn_;
    services_.chain.setBlockParam(block_.blockId, "normalize", normalizeOn_);
    syncFromBlock();
  };
  normalizeWrap_.addAndMakeVisible(normalize_);
  normalizeWrap_.setSize(theme::kIconBoxSize, theme::kIconBoxSize);
  body_.addChildComponent(normalizeWrap_);

  irImage_ = std::make_unique<IrImageButton>();
  irImage_->onClick = [this] {
    services_.chain.setBlockIrStereo(block_.blockId, block_.irImage != IrImage::stereo);
  };
  body_.addChildComponent(*irImage_);

  image_.setCornerRadius(kImageRadius);
  imageFrame_.addAndMakeVisible(image_);
  imageFrame_.addChildComponent(loading_);
  retry_.onRetry = [this] { services_.modelLoads.retry(block_.blockId); };
  imageFrame_.addChildComponent(retry_);
  body_.addChildComponent(imageFrame_);

  meta_.onToggleFavorite = [this] { toggleFavorite(); };
  meta_.setArtwork(kImageSize);
  meta_.onHeightChanged = [this] { heightChanged(); };
  meta_.info().onLogin = [this] {
    services_.connection.requireConnection([this] { services_.session.login(); });
  };
  meta_.info().onRetry = [this] { fetchInfo(/*background=*/false); };
  meta_.info().onOpenUrl = [](const juce::String& url) { juce::URL(url).launchInDefaultBrowser(); };
  body_.addChildComponent(meta_);

  select_.onChange = [this](const juce::String& id) { switchModel(id); };
  // Opening retries a failed list fetch, so a transient failure never sticks.
  select_.onOpen = [this] {
    if (!modelsLoading_ && models_.empty()) fetchModels();
  };
  selectWrap_.addAndMakeVisible(select_);
  body_.addChildComponent(selectWrap_);
  for (auto* c : std::initializer_list<juce::Component*>{&imageFrame_, &meta_, &selectWrap_}) c->setVisible(!isPedal());

  body_.addChildComponent(infoBusy_);
}

// Sync from native
void BlockCard::setBlock(const ChainItem& raw, bool namDownstream) {
  // A local file wears the TONE3000 tone it matches, so finding that tone
  // (or losing it at sign-out) is a tone change like any swap.
  const ChainItem block = services_.identity.shown(raw);
  const bool toneChanged = block.tone.id != block_.tone.id || block.tone.local != block_.tone.local;
  block_ = block;
  namDownstream_ = namDownstream;

  // Params can change from outside (undo/redo, another editor window).
  enabled_ = block_.params.enabled;
  normalizeOn_ = block_.params.normalize;
  slimFull_ = isSlimSizeFull(block_.params.slimSize);
  eqOn_ = block_.params.eq.enabled;
  eqPre_ = block_.params.eq.pre;

  if (toneChanged) {
    // Swap: orphan any in-flight fetch, drop the stale payload, refetch.
    infoScope_.reset();
    modelsScope_.reset();
    favoriteScope_.reset();
    infoTone_.reset();
    infoError_.clear();
    infoLoading_ = false;
    favoriteOverride_.reset();
    favoriteBusy_ = false;
    models_.clear();
    modelsLoading_ = false;
    switchingModel_ = false;
    // The info view belongs to a TONE3000 tone.
    if (showInfo_ && !inCatalog()) setShowInfo(false);
    // With the info panel already open (swap from the detail view) the fetch
    // runs foreground so the panel shows its loading / error UI.
    if (inCatalog() && authenticated()) fetchInfo(/*background=*/!showInfo_);
    fetchModels();
  }
  syncFromBlock();
}

void BlockCard::syncFromBlock() {
  power_.setOn(enabled_);
  if (isPedal()) {
    pedal_->setOn(enabled_);
    if (block_.fx) pedal_->setValues(block_.fx->values);
  } else {
    body_.setOff(!enabled_);
  }

  in_.setValue(static_cast<float>(block_.params.inputGain));
  out_.setValue(static_cast<float>(block_.params.outputGain));
  mix_.setValue(static_cast<float>(block_.params.mix));
  out_.setHelpText(help::text(isNam() || block_.irLong ? help::Key::blockOut : help::Key::blockOutIr));

  // Long (reverb-like) IRs load half wet and each pedal has a mix of its own;
  // Alt-click reset on Mix must agree. (The knob's default is fixed at
  // construction, so the reset hook covers these.)
  mix_.onReset = nullptr;
  if (block_.irLong || block_.fx) {
    mix_.onReset = [this, mix = block_.fx ? block_.fx->spec->defaultMix : 0.5f] {
      mix_.setValue(mix);
      services_.chain.setBlockParam(block_.blockId, "mix", static_cast<double>(mix));
    };
  }

  const bool overridden = normalizeOverridden();
  normalize_.setOn(normalizeOn_ && !overridden);
  normalize_.setEnabled(!overridden);
  normalize_.setInterceptsMouseClicks(!overridden, false);
  normalizeWrap_.setHelpText(help::text(overridden ? help::Key::blockNormalizeOverridden : help::Key::blockNormalize));
  normalizeWrap_.setMouseCursor(juce::MouseCursor::NormalCursor);
  normalizeWrap_.setVisible(showsNormalize());

  irImage_->set(block_.irImage, spreadActive());
  irImage_->setVisible(showsIrImage());
  // The Out meter follows the glyph: two columns while the IR runs stereo.
  const bool stereoOut = irRunsStereo();
  outMeter_.setId(MeterStore::blockOutId(block_.blockId,
                                         stereoOut ? MeterStore::Channel::left : MeterStore::Channel::both));
  outMeterR_.setVisible(stereoOut);

  image_.setTone(block_.tone.artwork(), block_.tone.gear, block_.tone.local);
  const bool busy = modelBusy() || modelFailed();
  image_.setAlpha(busy ? kImageBusyOpacity : 1.0f);
  loading_.setVisible(busy && !modelFailed());
  retry_.setVisible(block_.loadFailed);  // a switched-off one has its key at the inspector's foot

  if (eqEditor_) {
    eqEditor_->setBands(block_.params.eq.bands);
    eqEditor_->setEqEnabled(eqOn_);
    eqEditor_->setSampleRate(services_.chain.state().sampleRate);
  }

  syncHeader();
  syncMeta();
  syncModelSelect();
  syncLab();
  syncMarks();
  resized();
}

void BlockCard::syncMarks() {
  const auto& state = services_.chain.state();
  const bool wanted = services_.macroLearn.armed() >= 0;
  const auto mark = [&](Knob& knob, const char* target) { knob.setMacroMark(macro::marks(state, block_.blockId, target), wanted); };
  mark(in_, "inputGain");
  mark(out_, "outputGain");
  mark(mix_, "mix");
  if (isPedal())
    pedal_->setMacroMarks([&](const char* param) { return macro::marks(state, block_.blockId, "fx." + juce::String(param)); }, wanted);
}

// A swap can turn a cabinet into something without microphones, or back.
void BlockCard::syncLab() {
  const int before = lab_ != nullptr ? lab_->heightFor(getWidth()) : 0;
  if (!CabLab::fits(block_)) {
    lab_.reset();
  } else if (lab_ == nullptr) {
    lab_ = std::make_unique<CabLab>(services_, block_);
    lab_->onHeightChanged = [this] { heightChanged(); };
    lab_->onSwitchModel = [this](const juce::String& id) { switchModel(id); };
    body_.addAndMakeVisible(*lab_);
  } else {
    lab_->setBlock(block_);
  }
  if (lab_ != nullptr) lab_->setModels(models_);
  if ((lab_ != nullptr ? lab_->heightFor(getWidth()) : 0) != before) heightChanged();
}

void BlockCard::syncHeader() {
  // NAM size chrome: with per-block choice on, the LITE/FULL toggle; off,
  // a locked chip that only appears when the block differs from the default.
  const bool sizeControlEnabled = services_.prefs.getBool(UiPrefs::kShowBlockSizeControl, false);
  const bool defaultFull = isSlimSizeFull(services_.chain.state().namSlimSizeDefault);
  const bool showSize = isNam() && (sizeControlEnabled || slimFull_ != defaultFull);
  const int wantCells = !showSize ? 0 : sizeControlEnabled ? 2 : 1;
  // A size change re-selects the toggle but relabels (rebuilds) the chip. The
  // toggle must never be rebuilt here: its click handler calls back into this
  // through the store's synchronous refresh, and destroying it there frees the
  // closure still running (a reliable crash on Windows, where the compiler
  // reloads the captured pointer from the closure after the call).
  const int signature = wantCells * 2 + (wantCells == 1 && slimFull_ ? 1 : 0);
  if (signature != sizeSignature_) {
    sizeSignature_ = signature;
    size_.reset();
    if (wantCells == 2) {
      size_ = std::make_unique<SegmentedText>(
          std::vector<SegmentedText::Cell>{{"LITE", help::Key::blockSize}, {"FULL", help::Key::blockSize}},
          SegmentedText::selection());
      size_->onCellClick = [this](int index) {
        slimFull_ = index == 1;
        services_.chain.setBlockSlimSize(block_.blockId, slimFull_ ? kSlimSizeFull : kSlimSizeLite);
        syncHeader();
      };
    } else if (wantCells == 1) {
      // Styled like the toggle's unselected side, locked; its hint points at
      // the setting.
      size_ = std::make_unique<SegmentedText>(
          std::vector<SegmentedText::Cell>{{slimFull_ ? "FULL" : "LITE", help::Key::blockSizeChip}},
          SegmentedText::selection());
      size_->setInteractive(false);
    }
    if (size_) addAndMakeVisible(*size_);
  }
  if (wantCells == 2) size_->select(slimFull_ ? 1 : 0);

  const bool showCalibration = isNam() && calibrateInput_.boolValue();
  calibration_->setVisible(showCalibration);
  calibration_->set(block_.inputLevelDbu.has_value());

  // EQ is shaping this block's audio: powered and not flat. Optimistic power
  // so the header glow reacts to the toggle immediately.
  eq_.setArmed(eqOn_ && !block_.params.eq.isFlat());
  eq_.setOpen(showEq_);
  eqPower_.setOn(eqOn_);
  preGroup_.setOff(!eqOn_);
  pre_.setArmed(eqPre_);
  eqView_->select(eqViewMode_ == BlockEqView::View::sliders ? 0 : 1);
  for (auto* c : std::initializer_list<juce::Component*>{&eqPower_, &preGroup_, eqView_.get()}) c->setVisible(showEq_);

  info_.setVisible(inCatalog());
  info_.setOpen(showInfo_);
  share_.setVisible(inCatalog());
  layOutTools(getWidth());
}

void BlockCard::syncMeta() {
  meta_.setTone(block_.tone);
  ToneMeta::Counts counts;
  counts.downloads = block_.tone.downloadsCount;
  counts.favorites = favoritesCount();
  counts.favorited = favorited();
  counts.models = block_.tone.catalogModelCount();
  counts.favoriteToggle = authenticated();
  meta_.setCounts(counts);

  BlockInfoPanel::State state;
  state.authenticated = authenticated();
  state.error = infoError_;
  state.tone = infoTone_;
  state.pageUrl = tonePageUrl();
  meta_.info().setState(state);
  // Fetch in flight: the panel steps aside and the body shows BusyOverlay.
  meta_.setInfoVisible(showInfo_ && !infoLoading_);
  infoBusy_.setVisible(showInfo_ && infoLoading_);
}

void BlockCard::syncModelSelect() {
  // Local tones own their model list; catalog tones show the full catalog
  // once loaded, just the active model until then.
  std::vector<ModelSelect::Option> options;
  if (isLocal() || models_.empty()) {
    for (const auto& m : block_.tone.models) options.push_back({juce::String(m.id), m.name});
  } else {
    for (const auto& m : models_) options.push_back({juce::String(m.id), m.name});
  }
  select_.setOptions(std::move(options));
  select_.setValue(juce::String(block_.activeModelId));
  select_.setTotalCount(isLocal() ? static_cast<int>(block_.tone.models.size()) : block_.tone.catalogModelCount());
  select_.setLoading(modelsLoading_);
  // Switching catalog models re-downloads through native with a Bearer
  // token, so the picker is inert while signed out; the wrapper carries the
  // cursor and hint.
  const bool disabled = !isLocal() && !authenticated();
  select_.setDisabledLook(disabled);
  select_.setInterceptsMouseClicks(!disabled, !disabled);
  selectWrap_.setHelpText(disabled ? help::text(help::Key::modelSelectSignedOut) : juce::String());
  selectWrap_.setMouseCursor(juce::MouseCursor::NormalCursor);
}

void BlockCard::sessionChanged() {
  // Auth arrival re-runs the models fetch with the guard now open.
  if (authenticated() && models_.empty()) fetchModels();
  syncMeta();
  syncModelSelect();
}

void BlockCard::toneIdentityChanged() {
  if (const auto* block = services_.chain.state().findBlock(block_.blockId)) setBlock(*block, namDownstream_);
}

void BlockCard::prefChanged(const juce::String& key) {
  if (key == UiPrefs::kShowBlockSizeControl || key == UiPrefs::kShowBlockNormalizeControl) syncFromBlock();
}

// Derived state
bool BlockCard::showsNormalize() const {
  return isNam() && services_.prefs.getBool(UiPrefs::kShowBlockNormalizeControl, false);
}

bool BlockCard::normalizeOverridden() const {
  // Mirrors the DSP's calibrated hand-off (Processor.cpp): calibration on,
  // sane output_level_dbu metadata, and another NAM downstream.
  const bool handOffSane = block_.outputLevelDbu && *block_.outputLevelDbu >= -60 && *block_.outputLevelDbu <= 60;
  return isNam() && calibrateInput_.boolValue() && namDownstream_ && handOffSane;
}

bool BlockCard::showsIrImage() const { return block_.irImage != IrImage::none; }

// Spread after the chain builds its image from the left channel, so the IR's
// stereo is not heard under it. Before the chain it leaves the IR alone.
// Spread is a mono-chain feature: with stereo chains it never runs, whatever
// its parameter holds, so it takes no IR's stereo away there (an IR after a
// chain merge images like one in a mono chain). Where it stays idle on a
// mono chain (mono rig, dual mono) the IR already reports its own mono reason.
bool BlockCard::spreadActive() const {
  return outputImage(services_.chain.state(), spreadEnabled_.boolValue()) == OutputImage::spread;
}

bool BlockCard::irRunsStereo() const { return block_.irImage == IrImage::stereo && !spreadActive(); }

bool BlockCard::favorited() const {
  if (favoriteOverride_) return favoriteOverride_->on;
  if (infoTone_ && infoTone_->isFavorite) return *infoTone_->isFavorite;
  return block_.tone.isFavorite.value_or(false);
}

int BlockCard::favoritesCount() const {
  if (favoriteOverride_) return favoriteOverride_->count;
  if (infoTone_) return infoTone_->favoritesCount;
  return block_.tone.favoritesCount;
}

juce::String BlockCard::tonePageUrl() const {
  if (infoTone_ && infoTone_->url.isNotEmpty()) return infoTone_->url;
  if (block_.tone.url.isNotEmpty()) return block_.tone.url;
  return juce::String(config::kApiOrigin) + "/tones/" + juce::String(block_.tone.id);
}

// Sections
void BlockCard::heightChanged() {
  resized();
  if (onHeightChanged) onHeightChanged();
}

void BlockCard::setShowEq(bool show) {
  showEq_ = show;
  if (show && !eqEditor_) {
    eqEditor_ = std::make_unique<BlockEqView>(services_, block_.blockId);
    eqEditor_->setBands(block_.params.eq.bands);
    eqEditor_->setEqEnabled(eqOn_);
    eqEditor_->setView(eqViewMode_);
    eqEditor_->setSampleRate(services_.chain.state().sampleRate);
    body_.addAndMakeVisible(*eqEditor_);
  } else if (!show) {
    eqEditor_.reset();  // and the analyser behind it
  }
  syncHeader();
  heightChanged();
  // Opened from the keyboard: on to its first fader, or the power if it is bypassed.
  if (showEq_ && eq_.hasKeyboardFocus(false) && a11y::focusFirst(*eqEditor_) == nullptr) eqPower_.grabKeyboardFocus();
}

void BlockCard::setShowInfo(bool show) {
  if (show == showInfo_) return;
  showInfo_ = show;
  if (show && authenticated() && (!infoTone_ || infoTone_->id != block_.tone.id)) fetchInfo(/*background=*/false);
  syncHeader();
  syncMeta();
  heightChanged();
  if (showInfo_ && !infoLoading_ && info_.hasKeyboardFocus(false)) meta_.info().focusContent();
}

// Layout
int BlockCard::heightFor(int width) { return layOut(width, /*place=*/false); }

void BlockCard::resized() {
  if (getWidth() > 0) layOut(getWidth(), /*place=*/true);
}

int BlockCard::layOut(int width, bool place) {
  const int inner = juce::jmax(1, width - 2 * kPad);
  int y = 0;  // under the tools, in the body
  const auto row = [&](juce::Component& c, int height) {
    if (place) c.setBounds(kPad, y, inner, height);
    y += height + kGap;
  };
  if (place) {
    layOutTools(width);
    body_.setBounds(0, kTools, width, juce::jmax(0, getHeight() - kTools));
  }

  if (isPedal()) {
    row(*pedal_, pedal_->heightFor(inner));
    if (reduction_ != nullptr) row(*reduction_, ReductionMeter::kHeight);
  } else {
    if (place) {
      imageFrame_.setBounds(kPad, y, kImageSize, kImageSize);
      image_.setBounds(imageFrame_.getLocalBounds());
      loading_.setCentrePosition(imageFrame_.getLocalBounds().getCentre());
      retry_.setCentrePosition(imageFrame_.getLocalBounds().getCentre());
    }
    row(meta_, meta_.heightFor(inner));
    if (infoBusy_.isVisible()) row(infoBusy_, 96);
    row(selectWrap_, ModelSelect::kHeight);
    if (place) select_.setBounds(selectWrap_.getLocalBounds());
  }

  if (place) {
    // The meters stand at the edges, the knobs between them.
    const auto trims = juce::Rectangle<int>(kPad, y, inner, kTrims);
    const int cy = trims.getCentreY();
    const auto knobAt = [&](Knob& knob, float along) {
      knob.setTopLeftPosition(trims.getX() + juce::roundToInt(trims.getWidth() * along) - knob.getWidth() / 2,
                              cy - knob.getHeight() / 2);
    };
    knobAt(in_, 0.22f);
    knobAt(mix_, 0.5f);
    knobAt(out_, 0.78f);
    inMeter_.setCentrePosition(trims.getX() + 6, cy);
    const int half = outMeterR_.isVisible() ? kStereoMeterPitch / 2 : 0;
    outMeter_.setCentrePosition(trims.getRight() - 6 - 2 * half, cy);
    outMeterR_.setCentrePosition(trims.getRight() - 6, cy);
    const auto beside = juce::Point<int>(out_.getX() - theme::kIconBoxSize - 6,
                                         out_.getY() + out_.faceBounds().getCentreY() - theme::kIconBoxSize / 2);
    normalizeWrap_.setTopLeftPosition(beside);
    normalize_.setTopLeftPosition(0, 0);
    irImage_->setTopLeftPosition(beside);
  }
  y += kTrims + kGap;

  if (lab_ != nullptr) {
    const int height = lab_->heightFor(width);
    if (place) lab_->setBounds(0, y, width, height);
    y += height;
  }
  if (place) {
    eqTop_ = kTools + y;
    layOutEqBar({kPad, eqTop_, inner, kEqBar});
  }
  y += kEqBar;
  if (showEq_) {
    if (place && eqEditor_) eqEditor_->setBounds(0, y, width, BlockEqView::kHeight);
    y += BlockEqView::kHeight;
  }
  return kTools + y;
}

void BlockCard::layOutTools(int width) {
  const auto row = juce::Rectangle<int>(kPad, 0, juce::jmax(0, width - 2 * kPad), kTools);
  const int cy = row.getCentreY();
  int x = row.getX();
  for (juce::Component* c : std::initializer_list<juce::Component*>{&power_, size_.get(), calibration_.get()}) {
    if (c == nullptr || !c->isVisible()) continue;
    c->setTopLeftPosition(x, cy - c->getHeight() / 2);
    x += c->getWidth() + kToolGap;
  }
  int right = row.getRight();
  for (juce::Component* c : std::initializer_list<juce::Component*>{&remove_, &swap_, &share_, &info_}) {
    if (!c->isVisible()) continue;
    c->setTopLeftPosition(right - c->getWidth(), cy - c->getHeight() / 2);
    right -= c->getWidth() + kToolGap;
  }
}

void BlockCard::layOutEqBar(juce::Rectangle<int> bar) {
  eqPill_.setBounds(bar);
  const int cy = bar.getHeight() / 2;
  eq_.setTopLeftPosition(0, cy - eq_.getHeight() / 2);
  int right = bar.getWidth();
  for (juce::Component* c : std::initializer_list<juce::Component*>{&eqPower_, &preGroup_, eqView_.get()}) {
    c->setTopLeftPosition(right - c->getWidth(), cy - c->getHeight() / 2);
    right -= c->getWidth() + kEqGap;
  }
}

void BlockCard::paint(juce::Graphics& g) {
  paint::hairlineH(g, 0, static_cast<float>(getWidth()), static_cast<float>(eqTop_), theme::kBorder);
}

// TONE3000
void BlockCard::fetchInfo(bool background) {
  if (!authenticated()) return;
  if (!background) {
    infoLoading_ = true;
    infoError_.clear();
    syncMeta();
    heightChanged();
  }
  const int toneId = block_.tone.id;
  services_.session.getTone(
      toneId, infoScope_.wrap([this, background](Result<Tone> result) {
        if (!background) infoLoading_ = false;
        if (result) {
          // A favorite toggle in flight owns the next metadata write.
          if (!favoriteBusy_) {
            infoTone_ = *result;
            keepFreshTone();
          }
        } else if (background) {
          // Silent by design (offline, API down, tone deleted): the cached
          // tone keeps working; opening the panel refetches with its own UI.
          juce::Logger::writeToLog("Tone metadata sync skipped: " + result.error);
        } else {
          juce::Logger::writeToLog("Failed to load tone info: " + result.error);
          infoTone_.reset();
          infoError_ = "Failed to load tone details.";
        }
        syncMeta();
        heightChanged();
        if (showInfo_ && !infoLoading_ && info_.hasKeyboardFocus(false)) meta_.info().focusContent();
      }));
}

// The freshly fetched tone replaces the copies the block is shown from: the
// metadata native stores for a catalog block (best-effort: it no-ops when
// nothing changed server-side, and never touches a local block), and the
// tone a local file is matched to.
void BlockCard::keepFreshTone() {
  services_.chain.refreshToneMetadata(juce::JSON::toString(infoTone_->raw, true));
  services_.identity.refresh(*infoTone_);
}

void BlockCard::fetchModels() {
  if (isLocal() || !inCatalog() || !authenticated()) return;
  modelsLoading_ = true;
  syncModelSelect();
  services_.session.listToneModels(
      block_.tone.id, block_.tone.format,
      modelsScope_.wrap([this](Result<std::vector<Model>> result) {
        modelsLoading_ = false;
        if (result)
          models_ = *result;
        else
          // No error UI: the picker keeps the stored model and opening it retries.
          juce::Logger::writeToLog("Failed to load models: " + result.error);
        syncModelSelect();
        if (lab_ != nullptr) lab_->setModels(models_);
      }));
}

void BlockCard::toggleFavorite() {
  if (!authenticated() || favoriteBusy_) return;
  const bool next = !favorited();
  const int nextCount = std::max(0, favoritesCount() + (next ? 1 : -1));
  favoriteOverride_ = FavoriteOverride{next, nextCount};
  favoriteBusy_ = true;
  syncMeta();

  const int toneId = block_.tone.id;
  auto finish = favoriteScope_.wrap([this, next, nextCount](Result<Tone> base) {
    favoriteBusy_ = false;
    if (base) {
      infoTone_ = base->withFavorite(next, nextCount);
      keepFreshTone();
    } else {
      juce::Logger::writeToLog("Failed to update favorite: " + base.error);
      favoriteOverride_.reset();
    }
    syncMeta();
  });
  services_.session.setToneFavorite(
      toneId, next, favoriteScope_.wrap([this, toneId, finish](const juce::String& error) {
        if (error.isNotEmpty()) {
          finish(Result<Tone>::fail(error));
          return;
        }
        if (infoTone_ && infoTone_->id == toneId)
          finish(Result<Tone>::ok(*infoTone_));
        else
          services_.session.getTone(toneId, finish);
      }));
}

void BlockCard::switchModel(const juce::String& idText) {
  if (switchingModel_) return;
  const int newId = idText.getIntValue();
  if (newId == 0 || newId == block_.activeModelId) return;

  // Native only stores the active model, so the switch carries the model
  // object: from the fetched catalog, or the local tone's own list (whose
  // entries ship their stash model_url).
  std::optional<Model> model;
  if (isLocal()) {
    for (const auto& m : block_.tone.models) {
      if (m.id != newId) continue;
      Model local;
      local.id = m.id;
      local.name = m.name;
      local.modelUrl = m.modelUrl;
      auto* obj = new juce::DynamicObject();
      obj->setProperty("id", m.id);
      obj->setProperty("name", m.name);
      obj->setProperty("model_url", m.modelUrl);
      local.raw = juce::var(obj);
      model = local;
    }
  } else {
    for (const auto& m : models_)
      if (m.id == newId) model = m;
  }
  if (!model || model->modelUrl.isEmpty()) return;

  switchingModel_ = true;
  services_.modelLoads.switchModel(block_.blockId, *model,
                                   modelsScope_.wrap([this](bool) { switchingModel_ = false; }));
}

void BlockCard::share() {
  services_.backend.copyToClipboard(block_.tone.url.isNotEmpty()
                                        ? block_.tone.url
                                        : juce::String(config::kApiOrigin) + "/tones/" + juce::String(block_.tone.id));
  services_.toast.show("Link Copied");
}

}  // namespace t3k::ui
