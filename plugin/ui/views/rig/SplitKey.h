// The box in the cable where a rig branches: both chains hear everything, or
// the left one what is below a frequency and the right one what is above it.
// It says which. Split, it is dragged sideways to move the frequency; a press
// opens the panel with the choice and the two bands drawn out.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <optional>

#include "core/KnobScale.h"
#include "model/ChainState.h"
#include "services/ChainStore.h"
#include "widgets/Clickable.h"
#include "widgets/Popover.h"

namespace t3k::ui {

const KnobScale& crossoverHz();

class SplitKey : public Clickable {
public:
  static constexpr int kWidth = 64, kHeight = 24;

  explicit SplitKey(ChainStore& chain);
  ~SplitKey() override;

  void setBranch(const std::optional<ChainBranch>& branch);

  bool keyPressed(const juce::KeyPress& key) override;
  juce::String spokenKeys() const override { return branch_.split ? "Arrows move the crossover." : juce::String(); }
  void mouseDown(const juce::MouseEvent& e) override;
  void mouseDrag(const juce::MouseEvent& e) override;
  void mouseUp(const juce::MouseEvent& e) override;
  void paintButton(juce::Graphics& g, bool over, bool down) override;

private:
  class Deck;
  void move(double hz);  // shows it and tells the engine
  void describe();
  void openDeck();

  ChainStore& chain_;
  ChainBranch branch_;
  std::unique_ptr<Deck> deck_;
  float from_ = 0;  // the scale's place when the press began
  bool dragged_ = false;
};

}  // namespace t3k::ui
