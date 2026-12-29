// The studio's views, and the header's tabs between them.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

#include "widgets/AccessibleGroup.h"

namespace t3k::ui {

enum class StudioView { rig, stage };

class ViewTabs : public a11y::AccessibleGroup {
public:
  static constexpr int kHeight = 36;

  ViewTabs();
  ~ViewTabs() override;

  void setView(StudioView view);
  std::function<void(StudioView)> onSelect;

private:
  class Tab;
  std::vector<std::unique_ptr<Tab>> tabs_;
};

}  // namespace t3k::ui
