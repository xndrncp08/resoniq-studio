#include "PedalShelf.h"

#include "core/Equipment.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"
#include "core/Tween.h"
#include "views/gallery/GalleryGeometry.h"
#include "widgets/Clickable.h"
#include "widgets/Hardware.h"

namespace t3k::ui {

namespace {
constexpr int kPadX = 16;
constexpr int kPedalHeight = 96, kPedalGap = 14;
constexpr int kLift = 4;        // how far a pedal rises under the pointer
constexpr int kStandBack = 4;   // from the ledge's lip
constexpr int kLip = 24;        // carries the name
constexpr int kHeading = 34, kUnderLedge = 14, kPadBottom = 12;
constexpr int kLiftMs = 120;
constexpr float kNamePx = 11.0f;

struct Stock {
  FxKind kind;
  const char* sound;
};
struct Family {
  const char* name;
  std::vector<Stock> stock;
};

const std::vector<Family>& families() {
  static const std::vector<Family> all{
      {"Dynamics",
       {{FxKind::Compressor, "evens out the playing and holds notes longer."},
        {FxKind::Boost, "more level into whatever comes next, tighter or brighter."},
        {FxKind::Limiter, "a ceiling that no peak gets past."}}},
      {"Drive",
       {{FxKind::Overdrive, "warm breakup that follows the picking hand."},
        {FxKind::Distortion, "tight, saturated gain."},
        {FxKind::Fuzz, "thick and ragged, starved as far as it will go."},
        {FxKind::BassDrive, "grit above the crossover, clean lows under it."}}},
      {"Filter and pitch",
       {{FxKind::Wah, "a vocal filter, swept by hand, by a pedal or by the picking."},
        {FxKind::Octaver, "one and two octaves down and one up, for single notes."}}},
      {"Modulation",
       {{FxKind::Chorus, "the guitar and its slightly detuned double."},
        {FxKind::Flanger, "a hollow, metallic sweep."},
        {FxKind::Phaser, "a slow swirl through the mids."},
        {FxKind::Vibe, "an uneven, watery throb."},
        {FxKind::Tremolo, "the volume pulses, or the lows and highs in turn."},
        {FxKind::Rotary, "a spinning horn and drum, slow or fast."}}},
      {"Time and space",
       {{FxKind::Delay, "clean repeats, side to side if you like."},
        {FxKind::TapeEcho, "repeats that wear, wobble and run away."},
        {FxKind::Reverb, "a room of any size."},
        {FxKind::Spring, "the drip of an amplifier's spring tank."},
        {FxKind::Shimmer, "a tail with an octave or a fifth rising out of it."}}},
  };
  return all;
}
}  // namespace

// One pedal and its name on the lip. It rises and lights under the pointer,
// and its place is empty while it is being carried.
class PedalShelf::Pedal : public Clickable {
public:
  Pedal(PedalShelf& shelf, const Stock& stock) : shelf_(shelf), spec_(fxSpec(stock.kind)), item_(hardware::itemFor(spec_)) {
    setTitle(spec_.name);
    setHelpText(help::shelfPedal(spec_.name, stock.sound));
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    setViewportIgnoreDragFlag(true);
    const auto* shot = equipment::shot(spec_.id);
    setSize(juce::roundToInt(kPedalHeight * (shot != nullptr ? shot->aspect() : 0.7f)),
            kLift + kPedalHeight + kStandBack + kLip);
    onClick = [this] { if (shelf_.onPick) shelf_.onPick(spec_); };
  }

  void buttonStateChanged() override {
    lift_.animateTo(isDown() ? 0.0f : isOver() ? 1.0f : 0.0f, kLiftMs);
    repaint();
  }

  void mouseDrag(const juce::MouseEvent& e) override {
    if (!carried_ && (!e.mods.isLeftButtonDown() || e.getDistanceFromDragStart() < gallery::kDragDistance))
      return Clickable::mouseDrag(e);
    if (!carried_) {
      setState(buttonNormal);  // no longer a click
      setCarried(true);
    }
    if (shelf_.onCarry) shelf_.onCarry(spec_, e);
  }
  void mouseUp(const juce::MouseEvent& e) override {
    if (!carried_) return Clickable::mouseUp(e);
    setCarried(false);
    if (shelf_.onLetGo) shelf_.onLetGo(spec_);
  }

  void paintButton(juce::Graphics& g, bool over, bool) override {
    auto area = getLocalBounds();
    const auto lip = area.removeFromBottom(kLip);
    paint::text(g, spec_.name, lip.withTrimmedTop(2), Fonts::sans(kNamePx, /*bold=*/true),
                over && !carried_ ? theme::kWhite : theme::kMuted, juce::Justification::centred);
    if (carried_) return;
    const auto box = area.withTrimmedTop(kLift).withHeight(kPedalHeight).toFloat();
    // Its shadow stays on the board as it rises.
    const auto shadow = juce::Rectangle<float>(box.getWidth() * 0.92f, 9.0f).withCentre({box.getCentreX(), box.getBottom() - 1.0f});
    g.setGradientFill(juce::ColourGradient(theme::kBlack.withAlpha(0.75f), shadow.getCentre(), theme::kBlack.withAlpha(0.0f),
                                           {shadow.getRight(), shadow.getCentreY()}, true));
    g.fillRect(shadow);
    hardware::draw(g, item_, box.translated(0, -kLift * lift_.value()), over);
  }

private:
  void setCarried(bool carried) {
    carried_ = carried;
    repaint();
  }

  PedalShelf& shelf_;
  const FxSpec& spec_;
  const ChainItem item_;
  bool carried_ = false;
  Tween lift_{*this, [this](float) { repaint(); }};
};

// The wall the ledges are on.
class PedalShelf::Wall : public juce::Component {
public:
  explicit Wall(PedalShelf& shelf) {
    setOpaque(true);
    int order = 0;
    for (const auto& family : families()) {
      auto& group = *groups_.emplace_back(std::make_unique<a11y::AccessibleGroup>(family.name, /*clickThrough=*/true));
      addAndMakeVisible(group);
      group.setExplicitFocusOrder(++order);
      for (const auto& stock : family.stock) group.addAndMakeVisible(*pedals_.emplace_back(std::make_unique<Pedal>(shelf, stock)));
    }
  }

  // Lays the ledges out for a width; the wall is as tall as they need.
  void arrange(int width, int least) {
    ledges_.clear();
    int y = 0;
    for (auto& group : groups_) {
      const int top = y;
      y += kHeading;
      int x = kPadX;
      const int step = group->getChildComponent(0)->getHeight() + kUnderLedge;
      for (auto* pedal : group->getChildren()) {
        if (x > kPadX && x + pedal->getWidth() > width - kPadX) {
          ledges_.push_back(y + step - kUnderLedge);
          y += step;
          x = kPadX;
        }
        pedal->setTopLeftPosition(x, y - top);
        x += pedal->getWidth() + kPedalGap;
      }
      ledges_.push_back(y + step - kUnderLedge);
      y += step;
      group->setBounds(0, top, width, y - top);
    }
    setSize(width, std::max(least, y + kPadBottom));
    repaint();
  }

  void paint(juce::Graphics& g) override {
    const auto box = getLocalBounds().toFloat();
    g.fillAll(theme::kBlack);
    equipment::tile(g, "wall", box, 288.0f);
    g.fillAll(theme::kBlack.withAlpha(0.52f));
    constexpr float kTall = kLip / gallery::kLipShare;
    for (const int foot : ledges_) {
      const auto board = juce::Rectangle<float>(0, static_cast<float>(foot) - kTall, box.getWidth(), kTall);
      const auto under = board.withY(board.getBottom()).withHeight(kUnderLedge);
      g.setGradientFill(juce::ColourGradient::vertical(theme::kBlack.withAlpha(0.6f), under.getY(), theme::kBlack.withAlpha(0.0f), under.getBottom()));
      g.fillRect(under);
      equipment::tile(g, "ledge", board, kTall);
    }
    for (const auto& group : groups_)
      paint::panelHeading(g, juce::Rectangle<int>(kPadX, group->getY() + 4, getWidth() - 2 * kPadX, kHeading - 8), group->getTitle());
  }

private:
  std::vector<std::unique_ptr<Pedal>> pedals_;
  std::vector<std::unique_ptr<a11y::AccessibleGroup>> groups_;
  std::vector<int> ledges_;  // each one's lower edge
};

PedalShelf::PedalShelf() : AccessibleGroup("Pedals"), wall_(std::make_unique<Wall>(*this)) {
  scroller_.setViewedComponent(wall_.get(), false);
  scroller_.setFocusMargin(kHeading);
  addAndMakeVisible(scroller_);
}

PedalShelf::~PedalShelf() = default;

void PedalShelf::resized() {
  scroller_.setBounds(getLocalBounds());
  wall_->arrange(getWidth(), getHeight());
}

void PedalShelf::paintOverChildren(juce::Graphics& g) {
  const int y = scroller_.getViewPositionY();
  paint::scrollFades(g, getLocalBounds().toFloat(), 20.0f, y > 0, y + scroller_.getViewHeight() < wall_->getHeight(), theme::kBlack);
}

}  // namespace t3k::ui
