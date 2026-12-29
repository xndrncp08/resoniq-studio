#include "studio/recording/SessionCapsule.h"

#include <cstdio>

#include "studio/recording/SafeFile.h"
#include "studio/recording/Session.h"
#include "studio/recording/StoredZip.h"

namespace resoniq {

namespace {

constexpr int kVersion = 1;
constexpr const char* kKind = "resoniq-session-capsule";
constexpr const char* kManifest = "manifest.json";
constexpr const char* kSession = "session.json";
constexpr juce::int64 kMostJson = 256 << 20;

juce::var describe(const CapsuleAsset& asset, const juce::String& file) {
  auto* o = new juce::DynamicObject();
  o->setProperty("name", asset.name);
  o->setProperty("sourceId", asset.sourceId);
  if (file.isNotEmpty()) o->setProperty("file", file);
  return o;
}

// Only these places exist in a capsule, so no name can lead out of the folder.
bool belongsInCapsule(const juce::String& name) {
  if (name == kManifest || name == kSession) return true;
  for (const char* folder : {"Audio/", "Assets/"})
    if (name.startsWith(folder)) return rec::isPlainName(name.fromFirstOccurrenceOf("/", false, false));
  return false;
}

struct FolderGuard {
  juce::File folder;
  ~FolderGuard() {
    if (folder != juce::File()) folder.deleteRecursively();
  }
};

}  // namespace

juce::Result exportCapsule(const SessionData& data, const juce::File& audioFolder, const std::vector<CapsuleAsset>& assets,
                           const juce::File& target, CapsuleReport& report, const Progress& progress) {
  report = {};
  struct Item {
    juce::String name;
    juce::File file;
  };
  std::vector<Item> items;
  juce::StringArray audio;
  for (const auto& track : data.tracks)
    for (const auto& clip : track.clips)
      for (const auto& take : clip.takes)
        for (const auto& name : {take.di.file, take.wet.file})
          if (name.isNotEmpty()) audio.addIfNotAlreadyThere(name, true);
  for (const auto& name : audio) {
    if (!rec::isPlainName(name)) return juce::Result::fail(name + " is not a file of this session.");
    if (const auto file = audioFolder.getChildFile(name); file.existsAsFile()) items.push_back({"Audio/" + name, file});
    else report.missingAudio.add(name);
  }
  juce::Array<juce::var> included, leftOut;
  juce::StringArray names;
  for (const auto& asset : assets) {
    if (!asset.redistributable) {
      report.leftOut.push_back(asset);
      leftOut.add(describe(asset, {}));
      continue;
    }
    if (!asset.file.existsAsFile()) return juce::Result::fail(asset.name + " could not be found.");
    const auto stem = rec::fileNameFrom(asset.file.getFileNameWithoutExtension(), "Asset");
    const auto extension = juce::File::createLegalFileName(asset.file.getFileExtension()).substring(0, 20);
    auto name = stem + extension;
    for (int n = 2; names.contains(name, true); ++n) name = stem + " " + juce::String(n) + extension;
    names.add(name);
    items.push_back({"Assets/" + name, asset.file});
    report.assets.push_back(asset);
    included.add(describe(asset, name));
  }

  auto session = toVar(data);
  session.getDynamicObject()->setProperty("version", Session::kVersion);
  session.getDynamicObject()->setProperty("revision", 1);
  const auto sessionText = rec::toJson(session);

  double total = 1.0, done = 0.0;
  for (const auto& item : items) total += static_cast<double>(item.file.getSize());
  const auto advance = [&](juce::int64 bytes) {
    done += static_cast<double>(bytes);
    report.cancelled = progress && !progress(std::min(1.0, done / total));
    return !report.cancelled;
  };

  const juce::TemporaryFile temporary(target, juce::TemporaryFile::useHiddenFile);
  {
    juce::FileOutputStream out(temporary.getFile(), 1 << 18);
    if (out.failedToOpen()) return juce::Result::fail("Could not write " + target.getFileName() + ": " + out.getStatus().getErrorMessage());
    rec::ZipWriter zip(out);
    juce::Array<juce::var> files;
    const auto add = [&](const juce::String& name, juce::InputStream& in, juce::int64 size) {
      juce::String sha;
      const auto added = zip.add(name, in, size, sha, advance);
      auto* o = new juce::DynamicObject();
      files.add(o);
      o->setProperty("name", name);
      o->setProperty("size", size);
      o->setProperty("sha256", sha);
      return added;
    };
    juce::MemoryInputStream sessionStream(sessionText.toRawUTF8(), sessionText.getNumBytesAsUTF8(), false);
    if (const auto r = add(kSession, sessionStream, sessionStream.getTotalLength()); r.failed()) return r;
    for (const auto& item : items) {
      juce::FileInputStream in(item.file);
      if (in.failedToOpen()) return juce::Result::fail(item.file.getFileName() + " could not be read.");
      if (const auto r = add(item.name, in, in.getTotalLength()); r.failed()) return r;
    }
    auto* manifest = new juce::DynamicObject();
    const juce::var json(manifest);
    manifest->setProperty("kind", kKind);
    manifest->setProperty("version", kVersion);
    manifest->setProperty("files", files);
    manifest->setProperty("assets", included);
    manifest->setProperty("leftOut", leftOut);
    juce::Array<juce::var> missing;
    for (const auto& name : report.missingAudio) missing.add(name);
    manifest->setProperty("missingAudio", missing);
    const auto text = rec::toJson(json);
    juce::MemoryInputStream manifestStream(text.toRawUTF8(), text.getNumBytesAsUTF8(), false);
    juce::String unused;
    if (const auto r = zip.add(kManifest, manifestStream, manifestStream.getTotalLength(), unused); r.failed()) return r;
    if (const auto r = zip.finish(); r.failed()) return r;
    out.flush();
    if (out.getStatus().failed()) return juce::Result::fail("Could not write " + target.getFileName() + ": " + out.getStatus().getErrorMessage());
  }
  if (!temporary.overwriteTargetFileWithTemporary()) return juce::Result::fail("Could not write " + target.getFileName() + ": the folder cannot be written to.");
  report.result = target;
  if (progress) progress(1.0);
  return juce::Result::ok();
}

juce::Result importCapsule(const juce::File& capsule, const juce::File& newFolder, CapsuleReport& report, const Progress& progress,
                           CapsuleLimits limits) {
  report = {};
  if (newFolder.exists()) return juce::Result::fail("There is already something called " + newFolder.getFileName() + ".");
  const auto damaged = [&](const juce::String& why) { return juce::Result::fail(capsule.getFileName() + " cannot be imported: " + why); };
  rec::ZipReader zip;
  if (const auto r = zip.open(capsule, limits.files, limits.bytes); r.failed()) return r;
  for (const auto& e : zip.entries())
    if (!belongsInCapsule(e.name)) return damaged("it holds a file with a name that is not allowed.");

  const auto* entry = zip.find(kManifest);
  juce::String text;
  juce::var manifest;
  if (entry == nullptr || zip.read(*entry, kMostJson, text).failed() || juce::JSON::parse(text, manifest).failed() || manifest["kind"].toString() != kKind)
    return damaged("it is not a session capsule.");
  if (static_cast<int>(manifest["version"]) > kVersion) return damaged("it was made with a newer version of Studio.");
  const auto* files = manifest["files"].getArray();
  if (files == nullptr || files->size() + 1 != static_cast<int>(zip.entries().size())) return damaged("its list of files is wrong.");

  FolderGuard work{newFolder.getSiblingFile("." + newFolder.getFileName() + ".import-" + juce::Uuid().toString())};
  for (const char* part : {"Audio", "Assets"})
    if (const auto made = work.folder.getChildFile(part).createDirectory(); made.failed())
      return juce::Result::fail("Could not create the session folder: " + made.getErrorMessage());
  double total = 1.0, done = 0.0;
  for (const auto& e : zip.entries()) total += static_cast<double>(e.size);
  for (const auto& listed : *files) {
    const auto* e = zip.find(listed["name"].toString());
    if (e == nullptr || e->name == kManifest || e->size != static_cast<juce::int64>(listed["size"])) return damaged("its list of files is wrong.");
    if (e->name == kSession && e->size > kMostJson) return damaged("its session file is too large.");
    juce::String sha;
    const auto r = zip.extract(*e, work.folder.getChildFile(e->name), sha, [&](juce::int64 bytes) {
      done += static_cast<double>(bytes);
      report.cancelled = progress && !progress(std::min(1.0, done / total));
      return !report.cancelled;
    });
    if (r.failed()) return r;
    if (!sha.equalsIgnoreCase(listed["sha256"].toString())) return damaged(e->name + " has been changed or damaged.");
  }

  {
    std::unique_ptr<Session> session;
    if (const auto opened = Session::open(work.folder, session); opened.failed()) return damaged(opened.getErrorMessage());
    report.missingAudio = session->missingAudio();
  }
  const auto read = [&](const char* list, std::vector<CapsuleAsset>& out) {
    if (const auto* entries = manifest[list].getArray())
      for (const auto& a : *entries) {
        const auto name = a["file"].toString();
        const auto file = rec::isPlainName(name) ? newFolder.getChildFile("Assets").getChildFile(name) : juce::File();
        out.push_back({file, a["name"].toString(), a["sourceId"].toString(), file != juce::File()});
      }
  };
  read("assets", report.assets);
  read("leftOut", report.leftOut);
  for (const auto& a : report.assets)
    if (!work.folder.getChildFile("Assets").getChildFile(a.file.getFileName()).existsAsFile()) return damaged("one of its captures or cabinets is not there.");

  // Unlike File::moveFileTo this cannot replace a session made in the meantime.
  if (std::rename(work.folder.getFullPathName().toRawUTF8(), newFolder.getFullPathName().toRawUTF8()) != 0)
    return juce::Result::fail("Could not create " + newFolder.getFileName() + ".");
  work.folder = juce::File();
  report.result = newFolder;
  if (progress) progress(1.0);
  return juce::Result::ok();
}

}  // namespace resoniq
