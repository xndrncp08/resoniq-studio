// A macro's deck: its name, and what it holds. Each control has the value the
// macro gives it at the start of the knob and the one at its end (either may
// be the higher), and the curve it takes between them. A control can be added
// from a list of everything on the rig, as well as by moving it.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

#include "MacroTargets.h"
#include "widgets/ChromeIconButton.h"
#include "widgets/DragScroller.h"
#include "widgets/Popover.h"
#include "widgets/TextField.h"

namespace t3k::ui {

class WordKey;

class MacroDeck : public Popover, private ChainStore::Listener, private juce::AsyncUpdater {
public:
  static constexpr int kWidth = 372;

  // `most`: the room there is above it.
  MacroDeck(Services& services, int index, int most);
  ~MacroDeck() override;

  void paint(juce::Graphics& g) override;
  void resized() override;
  bool keyPressed(const juce::KeyPress& key) override;

private:
  class Held;
  class Choice;
  class Heading;

  // The chain answers from inside a control's own callback.
  void chainChanged(const ChainState&) override { triggerAsyncUpdate(); }
  void handleAsyncUpdate() override;
  void choosing(bool on);
  void filter();
  void layOut();
  void rename();
  const MacroKnob& macro() const { return services_.chain.state().macros[static_cast<size_t>(index_)]; }

  Services& services_;
  const int index_, most_;
  bool choosing_ = false;
  TextField name_, find_;
  std::unique_ptr<WordKey> learn_, add_, back_;
  ChromeIconButton clear_;
  std::vector<macro::Target> targets_;
  std::vector<std::unique_ptr<Held>> held_;
  std::vector<std::unique_ptr<juce::Component>> choices_;
  juce::Component list_;
  DragScroller scroller_{DragScroller::Axis::vertical};
};

}  // namespace t3k::ui
