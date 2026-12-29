// The rig's four snapshot keys, in the rail's program window. A snapshot holds
// every block's settings; a right-click (or Shift+F10) names it. As wide as
// the keys are: the owner lays out around it.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

#include "services/Services.h"
#include "widgets/AccessibleGroup.h"
#include "widgets/ContextMenu.h"
#include "widgets/TextField.h"

namespace t3k::ui {

class RigStrip : public a11y::AccessibleGroup, private ChainStore::Listener {
public:
  static constexpr int kHeight = 36;

  explicit RigStrip(Services& services);
  ~RigStrip() override;

  // Letters alone, where there is no room for the names.
  void setCompact(bool compact);
  int widthFor(bool compact) const;

private:
  class Snapshot;

  void chainChanged(const ChainState& state) override;
  void rename(int index);
  void endRename(bool keep);
  void layOut();

  Services& services_;
  std::array<std::unique_ptr<Snapshot>, kNumSnapshots> snapshots_;
  std::unique_ptr<TextField> name_;
  int naming_ = -1;
  bool compact_ = false;
};

}  // namespace t3k::ui
