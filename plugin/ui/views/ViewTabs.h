// The studio's views, and the header's tabs between them. A plugin has no
// workstation, so it has no Track or Lab.
#pragma once

#include "widgets/LampTabs.h"

namespace t3k::ui {

enum class StudioView { rig, track, lab, stage };

struct ViewTabs : LampTabs<StudioView> {
  explicit ViewTabs(bool workstation) : LampTabs("Views", items(workstation)) {}

private:
  static std::vector<Item> items(bool workstation) {
    std::vector<Item> list{{StudioView::rig, "Rig", help::Key::viewRig}};
    if (workstation) {
      list.push_back({StudioView::track, "Track", help::Key::viewTrack});
      list.push_back({StudioView::lab, "Lab", help::Key::viewLab});
    }
    list.push_back({StudioView::stage, "Stage", help::Key::viewStage});
    return list;
  }
};

}  // namespace t3k::ui
