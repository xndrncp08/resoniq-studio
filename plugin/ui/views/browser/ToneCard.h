// A tone in the browser: artwork, then its name over what it is and who made
// it, and at the right edge the key that auditions it, in one column down
// the list.
// Disabled rows (NAM tones with no A2 model, or any row while another
// pick resolves) dim and refuse the click; the row being picked carries
// the busy overlay instead.
//
// The key auditions the tone (ToneAudition): it spins while the tone loads
// and lights while it plays, and the row's edge carries the bench's live
// energy glow, off the auditioning block's output meter. Clicking the row
// itself chooses the tone.
#pragma once

#include "core/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

#include "core/TextFlow.h"
#include "model/Tone.h"
#include "services/ImageLoader.h"
#include "services/ToneAudition.h"
#include "widgets/BusyOverlay.h"
#include "widgets/Clickable.h"
#include "widgets/FormatBadge.h"
#include "widgets/PlayButton.h"
#include "widgets/ToneImage.h"
#include "widgets/Accessible.h"
#include "widgets/ContextMenu.h"
#include "widgets/EnergyGlow.h"

namespace t3k::ui {

class ToneCard : public Clickable, public a11y::ContextMenuTarget {
public:
  static constexpr int kPad = 8;
  static constexpr int kImage = 60;
  static constexpr float kCorner = theme::kPanelCorner;

  ToneCard(ImageLoader& images, MeterStore& meters, const Tone& tone);
  ~ToneCard() override;

  const Tone& tone() const { return tone_; }
  std::function<void(const juce::String&)> onOpenUrl;
  // The play button: audition this tone, or stop it.
  std::function<void()> onPlay;
  // `blockId`: the block playing it ("" while none does), whose output
  // level the card's edge glows with.
  void setAudition(ToneAudition::Status status, const std::string& blockId);
  // NAM tones without an A2 model: the plugin can't load them.
  static bool unavailable(const Tone& tone) { return tone.isNam() && tone.a2ModelsCount == 0; }

  // Natural height at `width` (padding included): the image, or a taller
  // text column, fractional like the grid row it sizes.
  float contentHeightFor(int width);
  // The grid row's (fractional) height this card is stretched to; its
  // bounds are that snapped to the pixel grid.
  void setContentHeight(float height);
  void setLoading(bool loading);
  void setDisabled(bool disabled);
  bool canSelect() const { return !disabled_; }
  // Keyboard / screen reader only (Shift+F10, the Applications key, the
  // showMenu action on a focused card): "Open on web". A right-click does
  // nothing here.
  void openMenu(juce::Point<int> point);
  void keyboardContextMenu() override;
  juce::String spokenKeys() const override;

  void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
  void resized() override;

private:
  juce::String webUrl() const;
  std::unique_ptr<ContextMenu> menu_;
  static constexpr int kGapX = 14, kPlayGap = 10;
  static constexpr float kImageCorner = theme::kKeyCorner;
  static constexpr float kTitlePx = 14, kTitleLine = kTitlePx * 1.25f;
  static constexpr int kTitleLines = 2, kRowGap = 5;
  static constexpr float kGearPx = 9, kBodyPx = 12;
  static constexpr int kGearGap = 8, kCheck = 12;

  // The text column's width in a row `width` wide.
  static float columnWidthFor(int width) {
    return static_cast<float>(width - 2 * kPad - kImage - kGapX - kPlayGap - PlayButton::kSize);
  }
  // Wrap the title and total the text column for `width`.
  void measure(int width);
  void syncState();
  void paintSurface(juce::Graphics& g, bool over);

  Tone tone_;
  MeterStore& meters_;
  std::string auditionBlockId_;
  std::unique_ptr<EnergyGlow> glow_;  // while a block plays the tone
  juce::Image surface_;               // the surface with the glow blended in
  Glow surfaceGlow_;
  bool loading_ = false;
  bool disabled_ = false;
  ToneAudition::Status audition_ = ToneAudition::Status::off;

  ToneImage image_;
  FormatBadge badge_;
  PlayButton play_;
  std::unique_ptr<BusyOverlay> busy_;

  // Text column measured at the last width; lines placed by resized().
  int builtWidth_ = -1;
  std::unique_ptr<TextFlow> title_;
  float columnHeight_ = 0;
  float contentHeight_ = 0;
  juce::Rectangle<float> titleBox_, gearRow_, makerRow_;
};

}  // namespace t3k::ui
