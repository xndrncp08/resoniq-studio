// The history of a rig: versions to look back at, compare and return to. The
// rig itself is opaque JSON. Message thread only.
//
// A version with a label was named by the player and stays until they remove
// it. The others were saved along the way and thin out with age: the newest 20
// stay, then the last of each hour for a day, of each day for 30 days, and of
// each week after that.
#pragma once

#include <juce_core/juce_core.h>

#include <memory>
#include <vector>

namespace resoniq {

struct RigVersion {
  juce::String id;
  juce::Time time;
  juce::String label, note;  // no label: an automatic version
  juce::var rig;             // read only; restore() gives a copy to work with
  juce::NamedValueSet extra;
};

struct RigChange {
  enum class Kind { changed, added, removed, moved };
  Kind kind{Kind::changed};
  juce::String where;  // "Pedals > Screamer > drive"
  juce::var before, after;

  juce::String text() const;  // "Pedals > Screamer > drive: 4 to 6.5"
};

// Entries of a list are matched by their "id" where they all have one, so a
// block that moved is not reported as a new one. Empty when the rigs are equal,
// whatever the order of their fields.
std::vector<RigChange> compareRigs(const juce::var& before, const juce::var& after);

class RigTimeline {
public:
  static constexpr int kVersion = 1;

  // A file that does not exist yet is an empty history. A damaged one is an
  // error, and is left alone.
  static juce::Result open(const juce::File&, std::unique_ptr<RigTimeline>&);
  juce::Result save() const;

  const std::vector<RigVersion>& versions() const noexcept { return list; }  // oldest first
  const RigVersion* find(const juce::String& id) const noexcept;

  // Returns the version's id. A rig equal to the latest version is not added
  // again; that version takes on the label and note, if there are any.
  juce::String add(const juce::var& rig, const juce::String& label = {}, const juce::String& note = {},
                   juce::Time now = juce::Time::getCurrentTime());
  bool rename(const juce::String& id, const juce::String& label, const juce::String& note);
  bool remove(const juce::String& id);

  // The rig as it was in that version, or void. Keeps the one in use now first,
  // so going back never loses anything.
  juce::var restore(const juce::String& id, const juce::var& inUse, juce::Time now = juce::Time::getCurrentTime());

private:
  void prune(juce::Time now);

  juce::File file;
  std::vector<RigVersion> list;
  juce::NamedValueSet extra;
};

}  // namespace resoniq
