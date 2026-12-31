// The console along the foot of the window: the rig's global controls in
// modules between slanted seams.
//
//   INPUT   its meters, the input knob and, with a stereo source, how that
//           source feeds the chain
//   GATE, PITCH   a knob and power each (GateGroup / PitchGroup, each with an
//           advanced deck)
//   TONE    the global 3-band tone stack
//   IMAGE   one chain or two, and Spread (one) or Align (two)
//   OUTPUT  auto balance and balance when they apply, the output knob and
//           its meters
//
// Needles join the ladders where there is room for them; where there is not
// room for the modules the console scrolls sideways. Folded, it is the two
// meters. Settings -> Show Gate / Show Pitch Shift picks which effects have a
// module (gate by default); a powered effect always has, so a preset's sound
// is never controlled from a hidden knob.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

#include "GateGroup.h"
#include "PitchGroup.h"
#include "StereoImageGroup.h"
#include "StereoModeToggle.h"
#include "services/Services.h"
#include "widgets/ChromeIconButton.h"
#include "widgets/DbMeter.h"
#include "widgets/DimGroup.h"
#include "widgets/DotMeter.h"
#include "widgets/DragScroller.h"
#include "widgets/IconButton.h"
#include "widgets/NeedleMeter.h"
#include "widgets/ParamControls.h"
#include "widgets/AccessibleGroup.h"

namespace t3k::ui {

class Faceplate : public juce::Component,
                  private ChainStore::Listener,
                  private AutoMeasure::Listener,
                  private UiPrefs::Listener,
                  private MacroLearn::Listener {
public:
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return a11y::groupHandler(*this); }
  explicit Faceplate(Services& services);
  ~Faceplate() override;

  void setFolded(bool folded);
  std::function<void()> onFold;  // the chevron

  void paint(juce::Graphics& g) override;
  void resized() override;
  void focusOfChildComponentChanged(FocusChangeType) override;

private:
  class InputModeButton;
  class Board;
  struct Module {
    const char* name;
    int left, right;
  };

  void chainChanged(const ChainState&) override { syncFlags(); }
  void macroLearnChanged() override;
  void autoMeasureChanged() override;
  void prefChanged(const juce::String& key) override;
  void syncFlags();
  void syncMeters();
  void layOutBoard();
  // Show / hide an effect's module; a change re-spreads the console.
  void showEffect(juce::Component& group, bool show);

  Services& services_;
  bool folded_ = false;
  IconButton fold_{Icon::ChevronDown, 20, 14};
  LiveDotMeter foldedIn_, foldedOut_;
  DragScroller scroller_{DragScroller::Axis::horizontal};
  juce::Component bed_;  // what the scroller moves: the board at the scale it is shown at
  std::unique_ptr<Board> board_;
  std::vector<Module> modules_;

  DbMeter inputMeter_, outputMeter_;
  NeedleMeter inputNeedle_, outputNeedle_;
  ParamKnob input_;
  std::unique_ptr<InputModeButton> inputMode_;

  // Effects cluster: each group shows while its view setting is on or its
  // power is (the bindings watch the power switches for the latter).
  GateGroup gate_;
  PitchGroup pitch_;
  ParamBinding gateEnabled_, pitchEnabled_;

  DimGroup toneDim_;
  ParamKnob bass_, middle_, treble_;
  ParamPowerButton tonePower_;

  // Stereo-image slot: Spread in mono, Align in stereo. On a mono rig only
  // Spread dims and goes inert as a whole (the hover hint says why).
  StereoModeToggle chains_;
  DimGroup imageDim_;
  StereoImageGroup spread_, align_;

  // [=][Bal][Output]: inactive companions stay laid out but hidden.
  ChromeIconButton autoBalance_;
  ParamKnob balance_, output_;

  // Screen-reader groups for the peers that have no parent of their own
  // (gate, pitch and the image features are groups themselves). Laid out at
  // the board's origin, then fitted to their children.
  a11y::AccessibleGroup inputSection_{"Input", true};
  a11y::AccessibleGroup toneSection_{"Tone stack", true};
  a11y::AccessibleGroup imageSection_{"Stereo image", true};
  a11y::AccessibleGroup outputSection_{"Output", true};

  // Mono-mode spread makes the balance trim audible on a stereo rig.
  ParamBinding spreadEnabled_;
};

}  // namespace t3k::ui
