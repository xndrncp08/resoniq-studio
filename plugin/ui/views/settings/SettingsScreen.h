// Settings, over the whole window: an index down the left (the pages, and
// under the open one its sections) beside a column of section panels that
// scrolls. In a narrow window the index is a strip across the top, pages
// only. The standalone app has two pages, Audio (device and MIDI hardware;
// first, because setup is where people give up) and Studio; hosted builds
// have Studio alone. Mounted only while open, so page state resets for free.
//
// The column is a DragScroller (wheel, any pointer's drag, the keyboard, and
// it follows focus), the screen's main scroller while it is up
// (PluginRoot::FocusPolicy sends it the scroll keys with nothing focused).
// The Tab walk is the screen's own while it is up: a keyboard focus
// container, since the chrome underneath is still showing to JUCE and must
// stay out of reach.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

#include "PluginSettingsPage.h"
#include "SystemSettingsPage.h"
#include "services/Services.h"
#include "widgets/DragScroller.h"
#include "widgets/form/FormItem.h"

namespace t3k::ui {

class SettingsScreen : public juce::Component, public FormHost {
public:
  enum class Tab { system, plugin };

  static constexpr int kMaxWidth = 960, kPadY = 28;
  static constexpr int kIndexWidth = 216, kStripHeight = 52;
  static constexpr int kIndexFrom = 780;  // the narrowest window with an index
  // Kept around a control the keyboard focuses when the page scrolls to
  // it: a field's label and help line above it, the next row's label below.
  static constexpr int kFocusMargin = 48;

  // `initialTab` only matters in the standalone app (hosted = plugin page).
  SettingsScreen(Services& services, Tab initialTab = Tab::system);
  ~SettingsScreen() override;

  std::function<void()> onClose;

  void setTab(Tab tab);

  // Scroll so the section headed `label` sits at the top of the page, the
  // way a reader lands on it; `centre` puts it mid-
  // viewport instead (scrollIntoViewIfNeeded).
  void scrollToHeading(const juce::String& label, bool centre = false);
  // The page itself: the screen's main scroller.
  DragScroller& scroller() { return viewport_; }

  void paint(juce::Graphics& g) override;
  void resized() override;
  // From the index beside it, the arrows still scroll the page.
  bool keyPressed(const juce::KeyPress& key) override { return viewport_.keyPressed(key); }
  // A keyboard focus container (Tab wraps within the page) with no default
  // focus, as the root (see PluginRoot.h).
  std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;
  void itemHeightChanged() override { layoutColumn(); }

private:
  class Index;
  class Content;

  FormStack& page() const;
  void layoutColumn();
  // The section the reader is in, lit in the index.
  void markSection();

  bool standalone_;
  Tab tab_;
  DragScroller viewport_{DragScroller::Axis::vertical};
  std::unique_ptr<Content> content_;
  std::unique_ptr<Index> index_;
  std::unique_ptr<SystemSettingsPage> system_;
  PluginSettingsPage plugin_;
};

}  // namespace t3k::ui
