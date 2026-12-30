// The session itself: its name above the tracks, with a menu of what can be
// done with it, and what is here when none is open.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

#include "Bridge.h"
#include "services/Studio.h"
#include "widgets/Clickable.h"
#include "widgets/DragScroller.h"

namespace t3k::ui::track {

// "Today 18:20", "14 Jul 2026".
juce::String whenText(juce::Time time, juce::Time now = juce::Time::getCurrentTime());
juce::Time savedAt(const juce::File& sessionFolder);

// Gives the folder of the open session another name. Its steps to undo end
// there. False, and the session as it was, when that cannot be done.
bool renameSession(Studio&, const juce::String& name);

// The name of the open session, at the head of the track modules.
class SessionKey : public Clickable {
public:
  explicit SessionKey(Studio&);
  void sync();
  void rename();
  void paintButton(juce::Graphics&, bool over, bool down) override;
  void resized() override;

private:
  Studio& studio_;
  juce::String name_;
  std::unique_ptr<juce::TextEditor> editor_;
};

// No session: record, or go on with one of the last.
class Welcome : public juce::Component {
public:
  explicit Welcome(Studio&);
  ~Welcome() override;
  void sync();

  std::function<void()> onOpen;  // choose a folder

  void paint(juce::Graphics&) override;
  void resized() override;

private:
  class RecordKey;
  class Row;
  juce::Rectangle<int> list() const;

  Studio& studio_;
  Reel reel_;
  std::unique_ptr<RecordKey> record_;
  std::unique_ptr<Clickable> open_;
  DragScroller scroller_{DragScroller::Axis::vertical};
  juce::Component rows_;
  std::vector<std::unique_ptr<Row>> recent_;
};

}  // namespace t3k::ui::track
