// The studio's views, and the header's tabs between them.
#pragma once

#include "widgets/LampTabs.h"

namespace t3k::ui {

enum class StudioView { rig, stage };

struct ViewTabs : LampTabs<StudioView> {
  ViewTabs()
      : LampTabs("Views", {{StudioView::rig, "Rig", help::Key::viewRig},
                           {StudioView::stage, "Stage", help::Key::viewStage}}) {}
};

}  // namespace t3k::ui
