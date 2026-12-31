#include "ToneCard.h"

#include <algorithm>
#include <cmath>

#include "core/Bitmap.h"
#include "core/Design.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Labels.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace t3k::ui {

ToneCard::ToneCard(ImageLoader& images, MeterStore& meters, const Tone& tone)
    : Clickable(tone.title), tone_(tone), meters_(meters), image_(images) {
  onOpenUrl = [](const juce::String& target) { juce::URL(target).launchInDefaultBrowser(); };

  image_.setCornerRadius(kImageCorner);
  image_.setTone(tone_.images.empty() ? juce::String() : tone_.images.front(), tone_.gear, /*local=*/false);
  addAndMakeVisible(image_);

  // The A2 mark only where the plugin can actually load the tone; NAM cards
  // without A2 models render disabled and unmarked.
  badge_.setFormat(labels::format(tone_.format), tone_.isNam() && !unavailable(tone_));
  addAndMakeVisible(badge_);

  // A tone the plugin cannot load has nothing to audition.
  play_.onClick = [this] {
    if (onPlay) onPlay();
  };
  addChildComponent(play_);
  play_.setVisible(!unavailable(tone_));
  syncState();
}

ToneCard::~ToneCard() {
  if (menu_) menu_->close();
}

juce::String ToneCard::webUrl() const {
  if (tone_.url.startsWithIgnoreCase("https://") || tone_.url.startsWithIgnoreCase("http://")) return tone_.url;
  return "https://www.tone3000.com/tones/" + juce::String(tone_.id);
}

void ToneCard::openMenu(juce::Point<int> point) {
  if (menu_ && menu_->isOpen()) return;
  // A dismissed row may still be executing its callback.
  if (auto* old = menu_.release()) juce::MessageManager::callAsync([old] { delete old; });
  menu_ = std::make_unique<ContextMenu>(std::vector<ContextMenu::Item>{
      {"Open on web", Icon::ExternalLink, help::Key::viewOnT3k,
       [this] { if (onOpenUrl) onOpenUrl(webUrl()); }},
  });
  menu_->setTitle(tone_.title + " menu");
  menu_->openAtPoint(*this, point);
}

void ToneCard::keyboardContextMenu() {
  if (canSelect()) openMenu(getLocalBounds().getCentre());
}

// Spoken only (the card has no hint-bar text).
juce::String ToneCard::spokenKeys() const {
  return canSelect() ? "Enter selects. Shift+F10: open on web." : juce::String();
}

void ToneCard::setLoading(bool loading) {
  if (loading == loading_) return;
  loading_ = loading;
  if (loading_) {
    busy_ = std::make_unique<BusyOverlay>(BusyOverlay::Align::centre);
    busy_->setCornerRadius(kCorner);
    addAndMakeVisible(*busy_);
    busy_->setBounds(getLocalBounds());
  } else {
    busy_.reset();
  }
  syncState();
}

void ToneCard::setDisabled(bool disabled) {
  if (disabled == disabled_) return;
  disabled_ = disabled;
  syncState();
}

void ToneCard::setAudition(ToneAudition::Status status, const std::string& blockId) {
  if (blockId != auditionBlockId_) {
    auditionBlockId_ = blockId;
    glow_.reset();
    if (!blockId.empty()) {
      glow_ = std::make_unique<EnergyGlow>(meters_, MeterStore::blockOutId(blockId));
      glow_->onChange = [this] { repaint(); };
    }
    repaint();
  }
  if (status == audition_) return;
  audition_ = status;
  syncState();
}

void ToneCard::syncState() {
  setEnabled(!disabled_);
  const bool auditioning = audition_ != ToneAudition::Status::off;
  play_.setEnabled(!disabled_);
  play_.setMode(audition_ == ToneAudition::Status::loading   ? PlayButton::Mode::loading
                : audition_ == ToneAudition::Status::playing ? PlayButton::Mode::stop
                                                             : PlayButton::Mode::play);
  play_.setTitle((auditioning ? "Stop auditioning " : "Audition ") + tone_.title);
  play_.setHelpText(help::text(auditioning ? help::Key::browserAuditionStop : help::Key::browserAudition));
  // Screen readers only: the creator's description, and why a dimmed card
  // does nothing (a disabled card is still in the screen reader's tree).
  setDescription((disabled_ ? juce::String("Unavailable in Studio. ") : juce::String()) + tone_.description.trim());
  // JUCE has no not-allowed cursor; the dimmed card carries the meaning.
  setMouseCursor(disabled_ ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
  // opacity: DISABLED_OPACITY while disabled and not the card being picked.
  setAlpha(disabled_ && !loading_ ? theme::kDisabledOpacity : 1.0f);
  repaint();
}

float ToneCard::contentHeightFor(int width) {
  measure(width);
  return 2 * kPad + std::max(static_cast<float>(kImage), columnHeight_);
}

void ToneCard::setContentHeight(float height) {
  contentHeight_ = height;
  resized();
}

void ToneCard::measure(int width) {
  if (width == builtWidth_) return;
  builtWidth_ = width;
  const float colW = columnWidthFor(width);
  title_ = std::make_unique<TextFlow>(Fonts::sans(kTitlePx, /*bold=*/true), kTitleLine, tone_.title, colW);
  columnHeight_ = title_->clampedHeight(kTitleLines) + kRowGap + static_cast<float>(badge_.getHeight()) + kRowGap +
                  static_cast<float>(Fonts::normalLineHeight(kBodyPx));
}

// The grid stretches every row's cards to the tallest; the image, the text
// and the key each centre in that (fractional) height.
void ToneCard::resized() {
  measure(getWidth());
  const float x = kPad + kImage + kGapX, colW = columnWidthFor(getWidth());
  const float rowH = contentHeight_ > 0 ? contentHeight_ : static_cast<float>(getHeight());
  image_.setBounds(kPad, design::snap((rowH - kImage) / 2), kImage, kImage);
  play_.setTopLeftPosition(getWidth() - kPad - PlayButton::kSize, design::snap((rowH - PlayButton::kSize) / 2));

  juce::Rectangle<float> column(x, (rowH - columnHeight_) / 2, colW, columnHeight_);
  titleBox_ = column.removeFromTop(title_->clampedHeight(kTitleLines));
  column.removeFromTop(kRowGap);
  gearRow_ = column.removeFromTop(static_cast<float>(badge_.getHeight()));
  column.removeFromTop(kRowGap);
  makerRow_ = column;

  // What it is ellipsises first; the format keeps its width.
  const auto gear = labels::gear(tone_.gear).toUpperCase();
  const float labelMax = colW - static_cast<float>(badge_.getWidth() + kGearGap);
  const float labelW = gear.isEmpty() ? 0.0f : std::min(std::ceil(Fonts::width(Fonts::panel(kGearPx), gear)) + 2.0f, labelMax) + kGearGap;
  badge_.setTopLeftPosition(design::snap(x + labelW), design::snap(gearRow_.getY()));
  if (busy_) busy_->setBounds(getLocalBounds());
}

// A line under the row, or its surface while the pointer is over it; while a
// block plays the tone, the live energy glow along the edge.
void ToneCard::paintSurface(juce::Graphics& g, bool over) {
  const auto box = getLocalBounds();
  const Glow glow = glow_ ? glow_->glow() : Glow{};
  if (glow.alpha <= 0.0f) {
    surface_ = {};
    if (over && !disabled_) paint::fill(g, box.toFloat(), kCorner, theme::kSurfaceRaised);
    else paint::hairlineH(g, static_cast<float>(image_.getX()), static_cast<float>(play_.getRight()), box.toFloat().getBottom() - 1, theme::kWhite.withAlpha(0.07f));
    return;
  }
  const float scale = bitmap::pixelScale(g);
  const int w = static_cast<int>(std::ceil(box.getWidth() * scale)), h = static_cast<int>(std::ceil(box.getHeight() * scale));
  // Re-blend only when the glow moved; any other repaint reuses the last.
  if (!surface_.isValid() || surface_.getWidth() != w || surface_.getHeight() != h || surfaceGlow_ != glow) {
    if (surface_.getWidth() != w || surface_.getHeight() != h) surface_ = juce::Image(juce::Image::ARGB, w, h, false);
    surface_.clear(surface_.getBounds());
    {
      juce::Graphics sg(surface_);
      sg.addTransform(juce::AffineTransform::scale(scale));
      paint::fill(sg, box.toFloat(), kCorner, theme::kSurface);
    }
    glow.compositeInto(surface_, scale, kCorner);
    surfaceGlow_ = glow;
  }
  bitmap::draw(g, surface_, box);
}

void ToneCard::paintButton(juce::Graphics& g, bool over, bool) {
  paintSurface(g, over);
  // The image box's raised backdrop shows through until artwork paints.
  paint::fill(g, image_.getBounds().toFloat(), kImageCorner, theme::kSurfaceRaised);

  if (title_) title_->draw(g, titleBox_.getTopLeft(), theme::kWhite, kTitleLines, /*ellipsis=*/true);
  paint::text(g, labels::gear(tone_.gear).toUpperCase(),
              gearRow_.withRight(static_cast<float>(badge_.getX() - kGearGap)).toNearestInt(), Fonts::panel(kGearPx), theme::kTitanium);

  // Who made it, checked when TONE3000 has verified them, and how many have it.
  const auto body = Fonts::sans(kBodyPx);
  auto line = makerRow_;
  const auto count = labels::count(tone_.downloadsCount);
  paint::cssLine(g, count, line.getRight() - Fonts::width(body, count), line.getY(), line.getHeight(), 80, body, theme::kMuted);
  line.removeFromRight(Fonts::width(body, count) + 4);
  Icons::draw(g, Icon::Download, line.removeFromRight(kCheck).withSizeKeepingCentre(kCheck, kCheck), theme::kMuted);
  line.removeFromRight(kGearGap);
  if (!tone_.user) return;
  const bool verified = tone_.user->isVerified;
  const float nameW = paint::cssLine(g, tone_.user->name(), line.getX(), line.getY(), line.getHeight(),
                                     std::max(0.0f, line.getWidth() - (verified ? kCheck + 4 : 0)), body, theme::kMuted);
  if (verified)
    Icons::draw(g, Icon::Check, juce::Rectangle<float>(kCheck, kCheck).withCentre({line.getX() + nameW + 4 + kCheck / 2.0f, line.getCentreY()}),
                theme::kTitanium, 3.0f);
}

}  // namespace t3k::ui
