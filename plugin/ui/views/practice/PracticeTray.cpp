// The practice tray: metronome, drums, looper and backing track side by side
// over the console, one more panel of the same instrument. Where the window has
// no room for all four, the ones used last stay open and the others fold to
// their one essential control.
#include <algorithm>
#include <array>
#include <numeric>

#include "Bay.h"
#include "core/Tween.h"
#include "views/Page.h"

namespace t3k::ui {

namespace {

using practice::Bay;
constexpr float kSlant = 7.0f;  // the console's (Faceplate.cpp)
constexpr int kFoldMs = 180, kRiseMs = 180;
constexpr const char* kOrder = "studio.practiceBays";  // open first, the last used first

class PracticeTray : public Page {
public:
  explicit PracticeTray(Services& services)
      : services_(services),
        bays_{practice::makeMetronomeBay(services), practice::makeDrumsBay(services), practice::makeLooperBay(services),
              practice::makeBackingBay(services)},
        fold_(*this, [this](float) { place(); }, 1.0f),
        rise_(*this, [this](float) { place(); }, 1.0f) {
    setTitle("Practice");
    const auto kept = services_.prefs.get(kOrder);
    if (kept.length() == static_cast<int>(bays_.size()) && kept.containsOnly("0123"))
      for (int i = 0; i < kept.length(); ++i) order_[static_cast<size_t>(i)] = static_cast<size_t>(kept[i] - '0');
    if (auto sorted = order_; std::sort(sorted.begin(), sorted.end()), sorted != std::array<size_t, 4>{0, 1, 2, 3}) order_ = {1, 2, 0, 3};
    for (size_t i = 0; i < bays_.size(); ++i) {
      bays_[i]->onOpen = [this, i] { open(i); };
      bays_[i]->onRoomChange = [this] { arrange(true); };
      panel_.addAndMakeVisible(*bays_[i]);
    }
    panel_.onPaint = [this](juce::Graphics& g) { paintPanel(g); };
    addAndMakeVisible(panel_);
  }

  void resized() override { arrange(false); }

  // It slides up from behind the console. Closing is at once: it is in the way then.
  void parentHierarchyChanged() override {
    if (risen_ || !isShowing()) return;
    risen_ = true;
    rise_.snap(0.0f);
    rise_.animateTo(1.0f, kRiseMs);
  }

private:
  struct Panel : juce::Component {
    std::function<void(juce::Graphics&)> onPaint;
    void paint(juce::Graphics& g) override { onPaint(g); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::ignoredHandler(*this); }
  };

  void open(size_t bay) {
    std::rotate(order_.begin(), std::find(order_.begin(), order_.end(), bay), std::find(order_.begin(), order_.end(), bay) + 1);
    juce::String kept;
    for (const auto i : order_) kept << static_cast<int>(i);
    services_.prefs.set(kOrder, kept);
    arrange(true);
  }

  // Which bays are open and how wide each is; `glide` there from where they are.
  void arrange(bool glide) {
    if (getWidth() <= 0) return;
    std::array<bool, 4> open{};
    int room = getWidth() - static_cast<int>(bays_.size()) * practice::kFolded;
    for (const auto i : order_) {
      const int more = bays_[i]->room().least - practice::kFolded;
      if (more > room) continue;
      open[i] = true;
      room -= more;
    }
    // What is left goes to the open ones by their share, as far as each has a use for it.
    std::array<float, 4> width{};
    for (size_t i = 0; i < bays_.size(); ++i) width[i] = static_cast<float>(open[i] ? bays_[i]->room().least : practice::kFolded);
    auto grows = open;
    for (auto left = static_cast<float>(room); left > 0.5f;) {
      float shares = 0.0f;
      for (size_t i = 0; i < bays_.size(); ++i) shares += grows[i] ? bays_[i]->room().share : 0.0f;
      if (shares <= 0.0f) {
        // Nobody wants more: the open ones have it evenly.
        const auto count = static_cast<float>(std::count(open.begin(), open.end(), true));
        for (size_t i = 0; i < bays_.size(); ++i) width[i] += open[i] ? left / count : 0.0f;
        break;
      }
      const float each = left / shares;
      for (size_t i = 0; i < bays_.size(); ++i) {
        if (!grows[i]) continue;
        const auto wants = bays_[i]->room();
        const float more = std::min(each * wants.share, static_cast<float>(wants.most) - width[i]);
        width[i] += std::max(0.0f, more);
        left -= std::max(0.0f, more);
        if (width[i] >= static_cast<float>(wants.most) - 0.5f) grows[i] = false;
      }
    }
    from_ = now_;
    std::partial_sum(width.begin(), width.end(), to_.begin());
    to_.back() = static_cast<float>(getWidth());
    for (size_t i = 0; i < bays_.size(); ++i) bays_[i]->setFolded(!open[i]);
    if (glide) {
      fold_.snap(0.0f);
      fold_.animateTo(1.0f, kFoldMs);
    } else {
      fold_.snap(1.0f);
    }
  }

  // Everything where the two movements have it now.
  void place() {
    const float t = fold_.value();
    int left = 0;
    for (size_t i = 0; i < bays_.size(); ++i) {
      now_[i] = from_[i] + (to_[i] - from_[i]) * t;
      const int right = juce::roundToInt(now_[i]);
      bays_[i]->setBounds(left, 0, right - left, getHeight());
      left = right;
    }
    panel_.setBounds(0, juce::roundToInt(static_cast<float>(getHeight()) * (1.0f - rise_.value())), getWidth(), getHeight());
    panel_.repaint();
  }

  void paintPanel(juce::Graphics& g) {
    // A machined top edge over dark metal, as the console has.
    const auto box = panel_.getLocalBounds().toFloat();
    g.setGradientFill(juce::ColourGradient::vertical(theme::kSurfaceRaised.brighter(0.05f), 0, theme::kSurface, box.getBottom()));
    g.fillRect(box);
    paint::hairlineH(g, 0, box.getRight(), 0, theme::kBlack);
    paint::hairlineH(g, 0, box.getRight(), 1, theme::kWhite.withAlpha(0.13f));
    for (size_t i = 0; i + 1 < bays_.size(); ++i) {
      const auto x = static_cast<float>(bays_[i]->getRight());
      const juce::Line<float> cut(x + kSlant, 2.0f, x - kSlant, box.getBottom());
      g.setColour(theme::kBlack.withAlpha(0.75f));
      g.drawLine(cut, 1.5f);
      g.setColour(theme::kWhite.withAlpha(0.09f));
      g.drawLine({cut.getStartX() + 1.5f, cut.getStartY(), cut.getEndX() + 1.5f, cut.getEndY()}, 1.0f);
    }
  }

  Services& services_;
  Panel panel_;
  std::array<std::unique_ptr<Bay>, 4> bays_;
  std::array<size_t, 4> order_{1, 2, 0, 3};
  std::array<float, 4> from_{}, to_{}, now_{};  // the bays' right edges
  bool risen_ = false;
  Tween fold_, rise_;
};

}  // namespace

std::unique_ptr<Page> makePracticeTray(Services& services) { return std::make_unique<PracticeTray>(services); }

}  // namespace t3k::ui
