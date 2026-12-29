// A session on disk: a folder with session.json, an Audio folder and dated
// backups. Message thread only.
//
// data() is immutable. Every edit makes a new version of it, so a version can
// be handed to the player or an export and stay as it was.
#pragma once

#include <functional>

#include "studio/recording/SessionData.h"

namespace resoniq {

class Session {
public:
  static constexpr int kVersion = 1;  // raised only for changes an older Studio would misread

  // The folder must not hold a session yet.
  static juce::Result create(const juce::File& folder, double sampleRate, std::unique_ptr<Session>&);
  // Reads session.json, or `from` when the user picked the autosave or a
  // backup. Then the session counts as unsaved.
  static juce::Result open(const juce::File& folder, std::unique_ptr<Session>&, const juce::File& from = {});

  // Ask before open(): the autosave, when it holds work session.json does not.
  static juce::File newerAutosave(const juce::File& folder);
  static juce::Array<juce::File> backups(const juce::File& folder);  // newest first

  const juce::File& folder() const noexcept { return directory; }
  juce::File audioFolder() const { return directory.getChildFile("Audio"); }
  std::shared_ptr<const SessionData> data() const noexcept { return current; }
  juce::StringArray missingAudio() const;

  // Runs one edit and makes it a step to undo. If `edit` returns false nothing
  // changes. Steps in a row with the same non-empty `gesture` undo as one: make
  // up a new name for it at each mouse down.
  bool perform(const juce::String& name, const std::function<bool(SessionData&)>& edit, const juce::String& gesture = {});
  bool undo();
  bool redo();
  juce::String undoName() const { return past.empty() ? juce::String() : past.back().name; }
  juce::String redoName() const { return future.empty() ? juce::String() : future.back().name; }

  bool isDirty() const noexcept { return revision != savedRevision; }
  juce::Result save();      // keeps the file it replaces as a backup
  juce::Result autosave();  // call from a timer; does nothing when nothing changed

  std::function<void()> onChange;  // after every edit, undo and redo
  int backupsToKeep{20};

private:
  struct Step {
    juce::String name, gesture;
    std::shared_ptr<const SessionData> data;  // as it was on the other side of the step
  };
  Session(juce::File folder, SessionData, std::int64_t revision);
  juce::String serialise() const;
  void changed();

  juce::File directory;
  std::shared_ptr<const SessionData> current;
  std::vector<Step> past, future;
  std::int64_t revision, savedRevision, autosavedRevision;
};

}  // namespace resoniq
