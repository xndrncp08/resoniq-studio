// Tone Morph: a slide between two snapshots. It rests at the end that plays,
// and taking it in hand starts the blend; the lamp is lit for as long as the
// rig is between the two. What cannot be blended is said in words.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

#include "services/ParamBinding.h"
#include "services/Services.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/ContextMenu.h"
#include "widgets/Slide.h"

namespace t3k::ui {

class WordKey;

class MorphBay : public a11y::AccessibleGroup, private ChainStore::Listener {
public:
  static constexpr int kHeight = 96, kWidth = 236;
  static constexpr int kStageHeight = 112;

  // `stage`: at a size for a glance from standing height.
  explicit MorphBay(Services& services, bool stage = false);
  ~MorphBay() override;

  void paint(juce::Graphics& g) override;
  void resized() override;

private:
  class End;
  class Report;

  void chainChanged(const ChainState& state) override;
  void choose(bool to, int snapshot);
  void sync();
  juce::String nameOf(int snapshot) const;

  Services& services_;
  ParamBinding morph_;
  const bool stage_;
  int from_ = 0, to_ = 1;
  bool on_ = false;
  std::unique_ptr<End> a_, b_;
  std::unique_ptr<WordKey> keep_;
  std::unique_ptr<Report> report_;
  Slide slide_;
  juce::Rectangle<int> heading_;
};

}  // namespace t3k::ui
