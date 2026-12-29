// The strip above the rig: its four snapshots on the left, one or two chains
// on the right. A snapshot holds every block's settings; a right-click (or
// Shift+F10) names it.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

#include "services/Services.h"
#include "views/StereoModeToggle.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/ContextMenu.h"
#include "widgets/TextField.h"

namespace t3k::ui {

class RigStrip : public a11y::AccessibleGroup, private ChainStore::Listener {
public:
  static constexpr int kHeight = StereoModeToggle::kHeight;

  explicit RigStrip(Services& services);
  ~RigStrip() override;

  void resized() override;

private:
  class Snapshot;

  void chainChanged(const ChainState& state) override;
  void rename(int index);
  void endRename(bool keep);

  Services& services_;
  std::array<std::unique_ptr<Snapshot>, kNumSnapshots> snapshots_;
  std::unique_ptr<TextField> name_;
  int naming_ = -1;
  StereoModeToggle stereo_;
};

}  // namespace t3k::ui
