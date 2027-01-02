// One block's controls in a single column, at whatever width it is given:
//   tools:  power, size and calibration, then info, share, swap and trash
//   the gear: a pedal to play, or the tone's artwork and ToneMeta (with the
//     info panel under them while it is open) over the model picker
//   trims:  In, Mix and Out between their meters (Out carries NAM normalize
//     or an IR's stereo/mono state)
//   mics:   in front of a cabinet, under the trims (rig/CabLab.h)
//   EQ:     its power, PRE and view, over BlockEqView
// The owner scrolls it: heightFor() says how tall it is at a width.
// Controls hold optimistic values and native converges via chain resyncs
// (setBlock). Catalog metadata (info panel, favorite, model list) is fetched
// from TONE3000 through the session and never written into chain state;
// every reply is scoped so a swap mid-flight can't surface the old tone.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "BlockEqView.h"
#include "ToneMeta.h"
#include "core/AsyncScope.h"
#include "model/ChainState.h"
#include "model/Tone.h"
#include "services/ParamBinding.h"
#include "services/Services.h"
#include "widgets/BusyOverlay.h"
#include "widgets/ChromeIconButton.h"
#include "widgets/ChromeTextButton.h"
#include "widgets/DimGroup.h"
#include "widgets/DotMeter.h"
#include "widgets/Hardware.h"
#include "widgets/Knob.h"
#include "widgets/LoadingDots.h"
#include "widgets/ModelSelect.h"
#include "widgets/RetryLoadBadge.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/SegmentedText.h"
#include "widgets/ToneImage.h"
#include "views/rig/CabLab.h"
#include "views/rig/ReductionMeter.h"

namespace t3k::ui {

class BlockCard : public juce::Component,
                  private ToneSession::Listener,
                  private UiPrefs::Listener,
                  private ToneIdentity::Listener,
                  private MacroLearn::Listener {
public:
  static constexpr int kPad = 16;

  BlockCard(Services& services, const ChainItem& block, bool namDownstream);
  ~BlockCard() override;

  // A chain resync: same block, fresher fields.
  void setBlock(const ChainItem& block, bool namDownstream);
  const std::string& blockId() const { return block_.blockId; }

  // The card's height changed: the info panel or the EQ opened or closed, or
  // the info arrived.
  std::function<void()> onHeightChanged;
  // The ⇄: launch the Select flow to swap this block's tone.
  std::function<void()> onSwap;
  int heightFor(int width);

  void paint(juce::Graphics& g) override;
  void resized() override;

private:
  class Indicator;
  class IrImageButton;

  // ToneSession::Listener / UiPrefs::Listener / ToneIdentity::Listener
  void sessionChanged() override;
  void prefChanged(const juce::String& key) override;
  void toneIdentityChanged() override;
  void macroLearnChanged() override { syncMarks(); }

  void buildHeader();
  void buildBody();
  // Places everything in a card this wide and returns its height; without
  // `place`, only measures.
  int layOut(int width, bool place);
  void layOutTools(int width);
  void layOutEqBar(juce::Rectangle<int> bar);
  void heightChanged();
  void syncFromBlock();
  void syncHeader();
  void syncMeta();
  void syncModelSelect();
  void syncLab();
  void syncMarks();  // the macros that hold these knobs
  void setShowEq(bool show);
  void setShowInfo(bool show);

  bool isNam() const { return block_.tone.isNam(); }
  bool isPedal() const { return pedal_ != nullptr; }
  void toggleEnabled();
  // The models are the user's own files (the picker lists them, nothing
  // downloads); a local tone can still be a TONE3000 tone (inCatalog).
  bool isLocal() const { return block_.tone.local; }
  // The tone has a TONE3000 page: info, share and favorite apply.
  bool inCatalog() const { return block_.tone.inCatalog(); }
  bool authenticated() const { return services_.session.authenticated(); }
  bool modelFailed() const { return block_.loadFailed || block_.switchedOff(); }
  bool modelBusy() const { return block_.modelLoading || (!block_.loaded && !modelFailed()); }
  bool showsNormalize() const;
  bool normalizeOverridden() const;
  bool showsIrImage() const;
  bool irRunsStereo() const;
  bool spreadActive() const;
  bool favorited() const;
  int favoritesCount() const;
  juce::String tonePageUrl() const;

  // TONE3000 fetches.
  void fetchInfo(bool background);
  void keepFreshTone();
  void fetchModels();
  void toggleFavorite();
  void switchModel(const juce::String& id);
  void share();

  Services& services_;
  ChainItem block_;  // as shown (ToneIdentity)
  bool namDownstream_ = false;
  ParamBinding calibrateInput_;
  ParamBinding spreadEnabled_;

  // Header
  ChromeIconButton power_{Icon::Power, ChromeIconButton::Tone::power, help::Key::blockPower};
  std::unique_ptr<SegmentedText> size_;
  int sizeSignature_ = -1;
  std::unique_ptr<Indicator> calibration_;
  a11y::AccessibleGroup eqPill_{"EQ"};
  ChromeIconButton eqPower_{Icon::Power, ChromeIconButton::Tone::power, help::Key::eqPower};
  DimGroup preGroup_;
  ChromeTextButton pre_{"PRE", help::Key::eqPre};
  std::unique_ptr<SegmentedText> eqView_;
  ChromeTextButton eq_{"EQ", help::Key::eqToggle};
  ChromeIconButton info_{Icon::Info, ChromeIconButton::Tone::plain, help::Key::toneInfo};
  ChromeIconButton share_{Icon::Share, ChromeIconButton::Tone::plain, help::Key::shareTone};
  ChromeIconButton swap_{Icon::ArrowLeftRight, ChromeIconButton::Tone::plain, help::Key::swapTone};
  ChromeIconButton remove_{Icon::Trash2, ChromeIconButton::Tone::plain, help::Key::removeBlock};

  // Body (tone / info views live in `body_`, which dims while bypassed)
  DimGroup body_;
  LiveDotMeter inMeter_, outMeter_;
  LiveDotMeter outMeterR_;  // a stereo IR's right side; outMeter_ then shows the left
  Knob in_, out_, mix_;
  juce::Component normalizeWrap_;
  ChromeIconButton normalize_{Icon::Equal, ChromeIconButton::Tone::power, help::Key::blockNormalize};
  std::unique_ptr<IrImageButton> irImage_;
  std::unique_ptr<PedalPanel> pedal_;  // in place of artwork, meta and picker
  std::unique_ptr<ReductionMeter> reduction_;  // a compressor's or a limiter's
  juce::Component imageFrame_;
  int eqTop_ = 0;  // the EQ bar's top edge
  ToneImage image_;
  LoadingDots loading_;
  RetryLoadBadge retry_;
  ToneMeta meta_;
  juce::Component selectWrap_;
  ModelSelect select_;
  BusyOverlay infoBusy_{BusyOverlay::Align::centre};
  std::unique_ptr<BlockEqView> eqEditor_;
  std::unique_ptr<CabLab> lab_;

  // Optimistic UI state
  bool enabled_ = true, normalizeOn_ = true, slimFull_ = false;
  bool eqOn_ = true, eqPre_ = false;
  bool showEq_ = true, showInfo_ = false;
  BlockEqView::View eqViewMode_ = BlockEqView::View::sliders;
  bool switchingModel_ = false;

  // Catalog state
  std::optional<Tone> infoTone_;
  bool infoLoading_ = false;
  juce::String infoError_;
  struct FavoriteOverride {
    bool on;
    int count;
  };
  std::optional<FavoriteOverride> favoriteOverride_;
  bool favoriteBusy_ = false;
  std::vector<Model> models_;
  bool modelsLoading_ = false;
  AsyncScope infoScope_, modelsScope_, favoriteScope_;
};

}  // namespace t3k::ui
