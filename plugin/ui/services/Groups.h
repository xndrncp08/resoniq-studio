// The saved effect groups: runs of blocks to drop back onto the bench. The
// engine keeps each as a file and tells its id and name; what stood in it is
// noted here as it is saved, for the shelf's picture. One that is deleted stays
// on disk, and in the list as `leaving()`, until the next one goes or the
// editor closes, so it can be had back.
#pragma once

#include <juce_events/juce_events.h>

#include <string>
#include <vector>

#include "ChainStore.h"
#include "ToneIdentity.h"
#include "UiPrefs.h"

namespace t3k::ui {

class Groups {
public:
  struct Group {
    juce::String id, name;
    std::vector<ChainItem> gear;  // to draw; empty when it was saved elsewhere
  };
  struct Listener {
    virtual ~Listener() = default;
    virtual void groupsChanged() = 0;
  };

  Groups(Backend& backend, const ChainStore& chain, const ToneIdentity& identity, UiPrefs& prefs);
  ~Groups();

  const std::vector<Group>& all() const { return all_; }
  const juce::String& leaving() const { return leaving_; }
  // What is on disk now: another editor may have saved one.
  void refresh();

  // The blocks from one to the other, and the name they got: never one that is
  // taken, which would replace that group. Empty if there was nothing to save
  // or no way to write it.
  juce::String save(const juce::String& name, const std::string& first, const std::string& last);
  bool rename(const juce::String& id, const juce::String& name);
  void remove(const juce::String& id);
  void restore();

  void addListener(Listener* l) { listeners_.add(l); }
  void removeListener(Listener* l) { listeners_.remove(l); }

private:
  juce::String freeName(const juce::String& name, const juce::String& exceptId) const;
  void finishRemoving();

  Backend& backend_;
  const ChainStore& chain_;
  const ToneIdentity& identity_;
  UiPrefs& prefs_;
  std::vector<Group> all_;
  juce::String leaving_;
  juce::ListenerList<Listener> listeners_;
};

}  // namespace t3k::ui
