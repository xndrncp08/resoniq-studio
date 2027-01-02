// The line at the foot of the inspector while its block is unwell: the reason
// and the key that deals with it. It stands outside the scrolled controls, so
// nothing moves under the hand when a level goes over.
#pragma once

#include "WordKey.h"
#include "services/BlockHealth.h"

namespace t3k::ui {

class TroubleStrip : public juce::Component {
public:
  static constexpr int kHeight = 44;

  TroubleStrip() {
    setTitle("Trouble");
    for (auto* key : {&clear_, &retry_}) addChildComponent(key);
    clear_.setTitle("Clear warning");
    retry_.setTitle("Load again");
    clear_.onClick = [this] { if (onClear) onClear(); };
    retry_.onClick = [this] { if (onRetry) onRetry(); };
  }

  std::function<void()> onClear, onRetry;

  void show(BlockTrouble trouble) {
    trouble_ = trouble;
    setDescription(troubleReason(trouble));
    const bool off = trouble == BlockTrouble::off;
    clear_.setVisible(!off && trouble != BlockTrouble::none);
    retry_.setVisible(off);
    setVisible(trouble != BlockTrouble::none);
    repaint();
  }
  BlockTrouble trouble() const { return trouble_; }

  void resized() override {
    for (auto* key : {&clear_, &retry_}) {
      const int width = key->widthFor();
      key->setBounds(getWidth() - kPad - width, (getHeight() - kKey) / 2, width, kKey);
    }
  }
  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kPanelBg);
    auto area = getLocalBounds();
    paint::hairlineH(g, 0, static_cast<float>(getWidth()), 0, theme::kBorder);
    const auto& key = trouble_ == BlockTrouble::off ? retry_ : clear_;
    area = area.withLeft(kPad).withRight(key.getX() - 12);
    g.setColour(theme::kAlert);
    g.fillEllipse(area.removeFromLeft(7).toFloat().withSizeKeepingCentre(7, 7));
    area.removeFromLeft(9);
    g.setColour(theme::kWhite);
    g.setFont(Fonts::sans(12.0f));
    g.drawFittedText(troubleReason(trouble_), area, juce::Justification::centredLeft, 2, 1.0f);
  }

private:
  static constexpr int kPad = 16, kKey = 24;
  WordKey clear_{"CLEAR", help::Key::troubleClear}, retry_{"LOAD AGAIN", help::Key::troubleRetry};
  BlockTrouble trouble_ = BlockTrouble::none;
};

}  // namespace t3k::ui
