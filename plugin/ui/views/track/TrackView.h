// The Track view: where an idea is recorded dry and through the rig at once,
// arranged, and played again through other rigs. This puts its parts on the
// page and does what concerns the whole session.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

#include "Desk.h"
#include "views/Page.h"

namespace t3k::ui::track {

class Deck;
class ExportDeck;
class Room;

class TrackView : public Page, public juce::FileDragAndDropTarget, private Desk::Listener {
public:
  explicit TrackView(Services&);
  ~TrackView() override;

  Desk& desk();
  Deck& deck();
  Room* room() const;
  ExportDeck* exports() const;
  bool isReadingFiles() const;

  void openRoom(const juce::String& clipId);
  void openExports();
  void closeLower();
  // A session's folder, or a session someone sent.
  void openPath(const juce::File&);
  // Several go on tracks of their own.
  void importFiles(const juce::Array<juce::File>&, const juce::String& trackId, std::int64_t at);

  DragScroller* scroller() override;
  bool pageKey(const juce::KeyPress&) override;
  void sessionCommand(Session) override;

  void paint(juce::Graphics&) override;
  void resized() override;
  // From a control in here that did not take the key itself.
  bool keyPressed(const juce::KeyPress& key) override { return pageKey(key); }

  bool isInterestedInFileDrag(const juce::StringArray&) override;
  void fileDragEnter(const juce::StringArray& files, int x, int y) override { fileDragMove(files, x, y); }
  void fileDragMove(const juce::StringArray&, int x, int y) override;
  void fileDragExit(const juce::StringArray&) override;
  void filesDropped(const juce::StringArray&, int x, int y) override;

private:
  struct Parts;

  bool isOpen() const;
  juce::Component* lower() const;
  void raise(juce::Component&, bool fromBelow);
  void closeLowerSoon();
  void openSessionMenu();
  void openBackups();
  void openRigTimeline(int offset = 0);
  void saveOrRestoreRig(const juce::File& file, const juce::String& id);
  void choose(const juce::String& title, const juce::File& at, const juce::String& kinds, int flags, std::function<void(const juce::Array<juce::File>&)> then);
  void chooseSession();
  void chooseAudio(const juce::String& trackId);

  void sessionShown() override;
  void timelineMoved() override;
  void transportMoved() override;

  Services& services_;
  std::unique_ptr<Parts> parts_;
};

}  // namespace t3k::ui::track
