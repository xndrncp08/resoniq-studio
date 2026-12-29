#include "studio/recording/Session.h"

#include "studio/recording/SafeFile.h"

namespace resoniq {

namespace {

// shortcut: every step keeps a whole copy of the session's numbers. Fine for
// hundreds of clips; share unchanged tracks between steps if memory shows up.
constexpr std::size_t kUndoSteps = 200;

juce::File mainFile(const juce::File& folder) { return folder.getChildFile("session.json"); }
juce::File autosaveFile(const juce::File& folder) { return folder.getChildFile("session.autosave.json"); }
juce::File backupFolder(const juce::File& folder) { return folder.getChildFile("Backups"); }

juce::Result load(const juce::File& file, SessionData& data, std::int64_t& revision) {
  juce::var json;
  if (const auto read = rec::readJson(file, json); read.failed()) return read;
  if (static_cast<int>(json["version"]) > Session::kVersion)
    return juce::Result::fail("This session was made with a newer version of Studio.");
  if (const auto parsed = fromVar(json, data); parsed.failed()) return parsed;
  revision = static_cast<juce::int64>(json["revision"]);
  data.extra.remove("version");
  data.extra.remove("revision");
  return juce::Result::ok();
}

}  // namespace

Session::Session(juce::File folder, SessionData data, std::int64_t rev)
    : directory(std::move(folder)),
      current(std::make_shared<const SessionData>(std::move(data))),
      revision(rev),
      savedRevision(rev),
      autosavedRevision(rev) {}

juce::Result Session::create(const juce::File& folder, double sampleRate, std::unique_ptr<Session>& out) {
  if (mainFile(folder).exists()) return juce::Result::fail("There is already a session in " + folder.getFileName() + ".");
  if (const auto made = folder.getChildFile("Audio").createDirectory(); made.failed())
    return juce::Result::fail("Could not create the session folder: " + made.getErrorMessage());
  SessionData data;
  data.sampleRate = sampleRate;
  std::unique_ptr<Session> session(new Session(folder, std::move(data), 1));
  if (const auto written = rec::writeAtomically(mainFile(folder), session->serialise()); written.failed()) return written;
  out = std::move(session);
  return juce::Result::ok();
}

juce::Result Session::open(const juce::File& folder, std::unique_ptr<Session>& out, const juce::File& from) {
  SessionData data;
  std::int64_t revision = 0;
  const bool other = from != juce::File();
  if (const auto loaded = load(other ? from : mainFile(folder), data, revision); loaded.failed()) return loaded;
  if (const auto made = folder.getChildFile("Audio").createDirectory(); made.failed()) return made;
  out.reset(new Session(folder, std::move(data), revision));
  if (other) {
    // Later than both files, whichever of them is read next time.
    SessionData unused;
    std::int64_t main = 0;
    if (load(mainFile(folder), unused, main).wasOk()) out->revision = std::max(main, revision);
    ++out->revision;
  }
  return juce::Result::ok();
}

juce::File Session::newerAutosave(const juce::File& folder) {
  SessionData saved, autosaved;
  std::int64_t savedRevision = -1, autosavedRevision = -1;
  if (load(autosaveFile(folder), autosaved, autosavedRevision).failed()) return {};
  if (load(mainFile(folder), saved, savedRevision).failed()) savedRevision = -1;
  return autosavedRevision > savedRevision ? autosaveFile(folder) : juce::File();
}

juce::Array<juce::File> Session::backups(const juce::File& folder) {
  auto files = backupFolder(folder).findChildFiles(juce::File::findFiles, false, "session-*.json");
  std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.getFileName() > b.getFileName(); });
  return files;
}

juce::StringArray Session::missingAudio() const {
  juce::StringArray missing;
  for (const auto& track : current->tracks)
    for (const auto& clip : track.clips)
      for (const auto& take : clip.takes)
        for (const auto& name : {take.di.file, take.wet.file})
          if (name.isNotEmpty() && !audioFolder().getChildFile(name).existsAsFile()) missing.addIfNotAlreadyThere(name);
  return missing;
}

bool Session::perform(const juce::String& name, const std::function<bool(SessionData&)>& edit, const juce::String& gesture) {
  auto next = *current;
  if (!edit(next)) return false;
  const bool sameGesture = gesture.isNotEmpty() && !past.empty() && future.empty() && past.back().gesture == gesture;
  if (!sameGesture) past.push_back({name, gesture, current});
  if (past.size() > kUndoSteps) past.erase(past.begin());
  future.clear();
  current = std::make_shared<const SessionData>(std::move(next));
  changed();
  return true;
}

bool Session::undo() {
  if (past.empty()) return false;
  std::swap(past.back().data, current);
  future.push_back(std::move(past.back()));
  past.pop_back();
  changed();
  return true;
}

bool Session::redo() {
  if (future.empty()) return false;
  std::swap(future.back().data, current);
  past.push_back(std::move(future.back()));
  past.back().gesture = {};  // what comes next is a new gesture
  future.pop_back();
  changed();
  return true;
}

void Session::changed() {
  ++revision;
  if (onChange) onChange();
}

juce::String Session::serialise() const {
  auto json = toVar(*current);
  json.getDynamicObject()->setProperty("version", kVersion);
  json.getDynamicObject()->setProperty("revision", static_cast<juce::int64>(revision));
  return rec::toJson(json);
}

juce::Result Session::save() {
  const auto file = mainFile(directory);
  if (!isDirty() && file.exists()) return juce::Result::ok();
  // A backup that cannot be made must not stand in the way of the save.
  if (file.existsAsFile() && backupFolder(directory).createDirectory().wasOk()) {
    const auto now = juce::Time::getCurrentTime();
    const auto name = "session-" + now.formatted("%Y%m%d-%H%M%S-") +
                      juce::String(now.getMilliseconds()).paddedLeft('0', 3) + ".json";
    rec::writeAtomically(backupFolder(directory).getChildFile(name), file.loadFileAsString());
  }
  if (const auto written = rec::writeAtomically(file, serialise()); written.failed()) return written;
  savedRevision = autosavedRevision = revision;
  autosaveFile(directory).deleteFile();
  const auto old = backups(directory);
  for (int i = backupsToKeep; i < old.size(); ++i) old[i].deleteFile();
  return juce::Result::ok();
}

juce::Result Session::autosave() {
  if (!isDirty() || autosavedRevision == revision) return juce::Result::ok();
  const auto written = rec::writeAtomically(autosaveFile(directory), serialise());
  if (written.wasOk()) autosavedRevision = revision;
  return written;
}

}  // namespace resoniq
