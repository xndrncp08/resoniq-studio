// What takes the bench's place under the rail: a view of the studio other than
// the rig, and the practice tray under any of them.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace t3k::ui {

class DragScroller;
class Services;

class Page : public juce::Component {
public:
  // Where the scroll keys go with nothing focused, if anywhere.
  virtual DragScroller* scroller() { return nullptr; }
  // A key pressed with nothing focused, before the transport and the scroller
  // see it. True if it was the page's.
  virtual bool pageKey(const juce::KeyPress&) { return false; }
  // What the File menu does with the session.
  enum class Session { create, open, exportIt };
  virtual void sessionCommand(Session) {}
};

std::unique_ptr<Page> makeTrackView(Services&);
std::unique_ptr<Page> makeLabView(Services&);
std::unique_ptr<Page> makePracticeTray(Services&);

}  // namespace t3k::ui
