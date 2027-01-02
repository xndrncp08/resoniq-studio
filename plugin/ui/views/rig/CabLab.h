// The microphones of a cabinet block, under its trims: a speaker from the side
// with each microphone where its recording says it stood, a row to balance
// each of them, everything else about the one that is picked, and what they
// add up to.
//
// An impulse response is a finished recording, so a microphone is never moved
// here. Carrying one across the speaker chooses among the recordings its tone
// has, and a place the player writes down describes a recording; it does not
// change it.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "CabMics.h"
#include "core/AsyncScope.h"
#include "core/DelayedCall.h"
#include "model/Tone.h"
#include "services/Services.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/ChromeIconButton.h"
#include "widgets/ChromeTextButton.h"
#include "widgets/ContextMenu.h"
#include "widgets/Knob.h"
#include "widgets/ModelSelect.h"
#include "widgets/TextField.h"

namespace t3k::ui {

class CabLab : public a11y::AccessibleGroup, public juce::FileDragAndDropTarget {
public:
  static constexpr int kBar = 40;

  CabLab(Services& services, const ChainItem& block);
  ~CabLab() override;

  // Whether a block has a cabinet to put microphones in front of.
  static bool fits(const ChainItem& block);

  void setBlock(const ChainItem& block);
  // The recordings of the block's own tone, once its card has them.
  void setModels(const std::vector<Model>& models);
  int heightFor(int width);

  std::function<void()> onHeightChanged;
  // Another recording of the block's own tone (the first mic).
  std::function<void(const juce::String& modelId)> onSwitchModel;

  // The + menu's three ways, and the file picker's answer.
  void addFromTone();
  void addAnotherRecording();
  void addFile(const juce::File& file);
  void autoAlign();
  int selected() const { return selected_; }
  void select(int mic);

  // For the self-tests.
  juce::Component* pictureForTests() const;
  juce::Point<float> micCentreForTests(int mic) const;
  bool measuredForTests() const { return measured_ != nullptr && !analysing_; }

  bool isInterestedInFileDrag(const juce::StringArray& files) override;
  void filesDropped(const juce::StringArray& files, int, int) override;

  void paint(juce::Graphics& g) override;
  void resized() override;

private:
  class Picture;
  class Curve;
  class Row;
  class PlaceButton;

  const std::vector<CabMicState>& mics() const { return mics_; }
  // The block's own mic plays the model its card picked; the others have one.
  int modelOf(int mic) const { return mic == 0 ? block_.activeModelId : cab::kOwnRecording; }
  void sync();
  void setOpen(bool open);
  int layOut(int width, bool place);
  void set(int mic, const char* param, const juce::var& value);
  void flush();
  void showAddMenu();
  void showPlaceMenu();
  void showSwapMenu();
  void pickFile(int slot);
  void report(const juce::String& error);
  // The recordings of a mic's tone, fetched the first time they are wanted.
  const std::vector<Model>& recordings(int mic);
  void chooseRecording(int mic, const Model& model);
  void loadRecording(int slot, const ToneSummary& tone, const Model& model);
  // The files changed, or only what is done to them.
  void analyse(bool files);
  void later(std::function<void(CabLab&)> action);

  Services& services_;
  ChainItem block_;
  std::vector<CabMicState> mics_;
  int selected_ = 0;
  bool open_ = true;

  ChromeTextButton title_{"MICS", help::Key::cabMics};
  ChromeTextButton align_{"ALIGN", help::Key::cabAlign};
  ChromeIconButton add_;
  std::unique_ptr<Picture> picture_;
  std::unique_ptr<Curve> curve_;
  std::array<std::unique_ptr<Row>, kMaxCabMics> rows_;

  // The picked mic.
  a11y::AccessibleGroup detail_{"Microphone"};
  TextField name_;
  std::unique_ptr<PlaceButton> place_;
  ModelSelect select_;
  ChromeIconButton swap_, remove_;
  Knob pan_, delay_, lowCut_, highCut_;
  int bandTop_ = 0, bandBottom_ = 0;

  std::unique_ptr<ContextMenu> menu_;
  std::unique_ptr<juce::FileChooser> chooser_;
  std::map<int, std::vector<Model>> catalog_;  // by tone
  std::map<int, bool> asked_;
  std::array<std::vector<Model>, kMaxCabMics> local_;
  AsyncScope scope_;

  // Drags write at most this often; the engine rebuilds the blend for each.
  struct Write {
    int mic = -1;
    juce::String param;
    juce::var value;
  };
  Write held_;
  DelayedCall throttle_;

  std::shared_ptr<const cab::Recordings> measured_;
  juce::String files_;  // which recordings `measured_` holds
  bool analysing_ = false, analyseAgain_ = false, filesAgain_ = false;
  juce::ThreadPool worker_{1};
};

}  // namespace t3k::ui
