#include "TestSession.h"
#include "studio/recording/SafeFile.h"
#include "studio/recording/SessionCapsule.h"
#include "studio/recording/StoredZip.h"

using namespace resoniq;

namespace {

using Files = std::vector<std::pair<juce::String, juce::String>>;

// A zip with any names and contents, however wrong.
void zipUp(const juce::File& target, const Files& files, juce::int64 zip64From = 0xffffffff) {
  target.deleteFile();
  juce::FileOutputStream out(target);
  rec::ZipWriter zip(out, zip64From);
  for (const auto& [name, text] : files) {
    juce::MemoryInputStream in(text.toRawUTF8(), text.getNumBytesAsUTF8(), false);
    juce::String sha;
    ASSERT_TRUE(zip.add(name, in, in.getTotalLength(), sha).wasOk());
  }
  ASSERT_TRUE(zip.finish().wasOk());
}

// The files of a capsule, to be changed and packed again.
Files unpack(const juce::File& capsule) {
  Files files;
  rec::ZipReader zip;
  EXPECT_TRUE(zip.open(capsule, 100, 1 << 30).wasOk());
  for (const auto& e : zip.entries()) {
    juce::String text;
    EXPECT_TRUE(zip.read(e, 1 << 30, text).wasOk());
    files.emplace_back(e.name, text);
  }
  return files;
}

struct Packed {
  TempFolder temp;
  std::unique_ptr<Session> session = makeSession(temp / "Song");
  juce::File audio = session->audioFolder(), capsule = temp / "Song.capsule", copy = temp / "Copy";
  std::vector<CapsuleAsset> assets;
  CapsuleReport report;

  Packed() {
    writeAudio(audio.getChildFile("di.wav"), 48000, 1, 30000, [](int, int i) { return noiseAt(i); });
    writeAudio(audio.getChildFile("wet.wav"), 48000, 2, 30000, [](int c, int i) { return noiseAt(i, c + 1); });
    writeAudio(audio.getChildFile("unused.wav"), 48000, 1, 100, [](int, int i) { return noiseAt(i); });
    session->perform("Set up", [](SessionData& d) {
      const auto clip = placeFile(d, addTrack(d, TrackKind::guitar, "Lead"), "wet.wav", 0, 30000);
      findClip(d, clip).second->takes[0].di = {"di.wav", 0};
      return true;
    });
    for (const char* name : {"one/Amp.nam", "two/Amp.nam", "Paid.nam"}) {
      temp.path.getChildFile(name).create();
      temp.path.getChildFile(name).replaceWithText(name);
    }
    assets = {{temp / "one/Amp.nam", "Free amp", "src:1", true}, {temp / "two/Amp.nam", "Other amp", "src:2", true}, {temp / "Paid.nam", "Bought amp", "src:3", false}};
  }
  // Audio that survives being handled as text, for taking a capsule apart.
  void useTextAudio() {
    for (const char* name : {"di.wav", "wet.wav"}) {
      audio.getChildFile(name).deleteFile();
      audio.getChildFile(name).replaceWithText(name);
    }
  }
  juce::Result pack(const Progress& progress = {}) { return exportCapsule(*session->data(), audio, assets, capsule, report, progress); }
  juce::Result unpackInto(const juce::File& folder, CapsuleLimits limits = {}) { return importCapsule(capsule, folder, report, {}, limits); }
  int visible() const { return temp.path.getNumberOfChildFiles(juce::File::findFilesAndDirectories); }
};

}  // namespace

TEST(SessionCapsule, ComesBackTheSameWithoutWhatIsNotOursToGive) {
  Packed p;
  ASSERT_TRUE(p.pack().wasOk());
  ASSERT_EQ(p.report.leftOut.size(), 1u);
  EXPECT_FALSE(p.capsule.loadFileAsString().contains("unused.wav"));
  const auto imported = p.unpackInto(p.copy);
  ASSERT_TRUE(imported.wasOk()) << imported.getErrorMessage();
  std::unique_ptr<Session> copy;
  ASSERT_TRUE(Session::open(p.copy, copy).wasOk());
  EXPECT_EQ(jsonOf(*copy->data()), jsonOf(*p.session->data()));
  for (const char* name : {"di.wav", "wet.wav"})
    EXPECT_TRUE(copy->audioFolder().getChildFile(name).hasIdenticalContentTo(p.audio.getChildFile(name)));
  EXPECT_FALSE(copy->audioFolder().getChildFile("unused.wav").exists());
  ASSERT_EQ(p.report.assets.size(), 2u);
  EXPECT_EQ(p.report.assets[0].file.loadFileAsString(), "one/Amp.nam");
  EXPECT_EQ(p.report.assets[1].file.loadFileAsString(), "two/Amp.nam");
  EXPECT_EQ(p.report.assets[1].sourceId, "src:2");
  ASSERT_EQ(p.report.leftOut.size(), 1u);
  EXPECT_EQ(p.report.leftOut[0].name, "Bought amp");
  EXPECT_EQ(p.report.leftOut[0].sourceId, "src:3");
  EXPECT_FALSE(p.copy.getChildFile("Assets/Paid.nam").exists());
}

TEST(SessionCapsule, IsAnOrdinaryZip) {
  Packed p;
  ASSERT_TRUE(p.pack().wasOk());
  juce::ZipFile other(p.capsule);  // written by someone else, so it checks the format
  EXPECT_EQ(other.getNumEntries(), 6);
  const auto* entry = other.getEntry("Audio/wet.wav");
  ASSERT_NE(entry, nullptr);
  const std::unique_ptr<juce::InputStream> stream(other.createStreamForEntry(*entry));
  juce::MemoryBlock there, here;
  stream->readIntoMemoryBlock(there);
  p.audio.getChildFile("wet.wav").loadFileAsData(here);
  EXPECT_EQ(there, here);
  juce::ChildProcess unzip;
  ASSERT_TRUE(unzip.start(juce::StringArray{"/usr/bin/unzip", "-tq", p.capsule.getFullPathName()}));
  EXPECT_TRUE(unzip.readAllProcessOutput().contains("No errors"));
  EXPECT_EQ(unzip.getExitCode(), 0u);
}

TEST(SessionCapsule, NeverTouchesAnExistingSession) {
  Packed p;
  ASSERT_TRUE(p.pack().wasOk());
  const auto before = p.session->folder().getChildFile("session.json").loadFileAsString();
  EXPECT_TRUE(p.unpackInto(p.session->folder()).failed());
  EXPECT_EQ(p.session->folder().getChildFile("session.json").loadFileAsString(), before);
}

TEST(SessionCapsule, RefusesHostileFiles) {
  Packed p;
  p.useTextAudio();
  ASSERT_TRUE(p.pack().wasOk());
  const auto good = unpack(p.capsule);
  const int before = p.visible();
  const auto refused = [&](const char* what, Files files) {
    zipUp(p.capsule, files);
    EXPECT_TRUE(p.unpackInto(p.copy).failed()) << what;
    EXPECT_FALSE(p.copy.exists()) << what;
    EXPECT_EQ(p.visible(), before) << what;
  };
  const auto manifestOf = [](Files& files) -> juce::String& { return files.back().second; };
  // Adds a file the way a careful attacker would: listed, with the right size and hash.
  const auto with = [&](const juce::String& name) {
    auto files = good;
    auto json = juce::JSON::parse(manifestOf(files));
    auto* entry = new juce::DynamicObject();
    entry->setProperty("name", name);
    entry->setProperty("size", static_cast<juce::int64>(good[0].second.getNumBytesAsUTF8()));
    entry->setProperty("sha256", json["files"][0]["sha256"]);
    json["files"].getArray()->add(entry);
    manifestOf(files) = juce::JSON::toString(json);
    files.insert(files.begin(), {name, good[0].second});
    return files;
  };
  // With a decent name that very file gets in, so below the name is what is refused.
  zipUp(p.capsule, with("Audio/extra.wav"));
  ASSERT_TRUE(p.unpackInto(p.copy).wasOk());
  EXPECT_TRUE(p.copy.getChildFile("Audio/extra.wav").existsAsFile());
  p.copy.deleteRecursively();
  for (const char* name : {"../evil.wav", "/tmp/evil.wav", "Audio/../../evil.wav", "Audio/a/b.wav", "Audio/..", "Audio/", "Audio\\..\\evil.wav",
                           "C:\\evil.wav", "Audio/.hidden", "Backups/session-1.json", "Audio/x\n.wav", "session.json/x", "extra.wav"})
    refused(name, with(name));
  auto files = good;
  files[0].second = files[0].second.replace("Lead", "Lend");
  refused("changed contents", files);
  files = good;
  files.insert(files.begin(), {"Audio/more.wav", "x"});
  refused("a file that is not listed", files);
  files = good;
  files.insert(files.begin() + 1, files[0]);
  refused("a file twice", files);
  files = good;
  files.erase(files.begin() + 1);
  refused("a file that is listed but gone", files);
  files = good;
  manifestOf(files) = manifestOf(files).replace("\"version\": 1", "\"version\": 2");
  refused("a newer version", files);
  files = good;
  manifestOf(files) = juce::String::repeatedString("[", 200000);
  refused("nesting without end", files);
  files = good;
  files.pop_back();
  refused("no manifest", files);
}

TEST(SessionCapsule, RefusesHostileSessionsInsideAGoodZip) {
  Packed p;
  p.useTextAudio();
  auto data = *p.session->data();
  data.tracks[0].clips[0].takes[0].wet.file = "../../outside.wav";
  EXPECT_TRUE(exportCapsule(data, p.audio, {}, p.capsule, p.report).failed());
  // Listed and hashed correctly, with a path in the session itself.
  data = *p.session->data();
  data.tracks[0].clips[0].takes[0].wet.file = "gone.wav";
  ASSERT_TRUE(exportCapsule(data, p.audio, {}, p.capsule, p.report).wasOk());
  EXPECT_EQ(p.report.missingAudio.joinIntoString(","), "gone.wav");
  ASSERT_TRUE(p.unpackInto(p.copy).wasOk());
  EXPECT_EQ(p.report.missingAudio.joinIntoString(","), "gone.wav");
  p.copy.deleteRecursively();
  auto files = unpack(p.capsule);
  files[0].second = files[0].second.replace("gone.wav", "../x.wav");  // the same length
  const auto session = files[0].second;
  juce::MemoryOutputStream sink;
  rec::ZipWriter hasher(sink);
  juce::MemoryInputStream in(session.toRawUTF8(), session.getNumBytesAsUTF8(), false);
  juce::String sha;
  ASSERT_TRUE(hasher.add("x", in, in.getTotalLength(), sha).wasOk());
  auto json = juce::JSON::parse(files.back().second);
  json["files"][0].getDynamicObject()->setProperty("sha256", sha);
  files.back().second = juce::JSON::toString(json);
  zipUp(p.capsule, files);
  const auto result = p.unpackInto(p.copy);
  EXPECT_TRUE(result.failed());
  EXPECT_FALSE(result.getErrorMessage().contains("changed or damaged"));  // the hash was right
  EXPECT_FALSE(p.copy.exists());
}

TEST(SessionCapsule, KeepsToItsLimits) {
  Packed p;
  ASSERT_TRUE(p.pack().wasOk());
  EXPECT_TRUE(p.unpackInto(p.copy, {5, 1 << 30}).failed());
  EXPECT_TRUE(p.unpackInto(p.copy, {100, 100000}).failed());
  EXPECT_FALSE(p.copy.exists());
  EXPECT_TRUE(p.unpackInto(p.copy, {6, 1 << 30}).wasOk());
}

TEST(SessionCapsule, SurvivesEveryKindOfDamage) {
  Packed p;
  p.session->perform("Shorter", [](SessionData& d) { return trimClip(d, d.tracks[0].clips[0].id, 0, 1000); });
  p.useTextAudio();
  ASSERT_TRUE(p.pack().wasOk());
  juce::MemoryBlock good;
  p.capsule.loadFileAsData(good);
  const int before = p.visible();
  juce::Random random(7);
  int refused = 0;
  for (int i = 0; i < 800; ++i) {
    auto bad = good;
    // Half of them near the end, where the zip's own lists are.
    const int size = static_cast<int>(bad.getSize());
    const int at = i % 2 == 0 ? random.nextInt(size) : size - 1 - random.nextInt(600);
    if (i % 5 == 0) bad.setSize(static_cast<std::size_t>(at));
    else bad[at] = static_cast<char>(bad[at] ^ (1 + random.nextInt(255)));
    p.capsule.replaceWithData(bad.getData(), bad.getSize());
    if (p.unpackInto(p.copy).failed()) {
      ++refused;
      ASSERT_FALSE(p.copy.exists());
    } else {
      // Whatever got through (a date, a checksum nobody needs) changed nothing.
      ASSERT_EQ(p.copy.getChildFile("Audio/wet.wav").loadFileAsString(), "wet.wav");
      p.copy.deleteRecursively();
    }
    ASSERT_EQ(p.visible(), before);
  }
  EXPECT_GT(refused, 500);
}

TEST(SessionCapsule, CancellingAndFailingLeaveNothing) {
  Packed p;
  ASSERT_TRUE(p.pack().wasOk());
  const auto size = p.capsule.getSize();
  const int before = p.visible();
  EXPECT_TRUE(p.pack([](double) { return false; }).failed());
  EXPECT_TRUE(p.report.cancelled);
  EXPECT_EQ(p.capsule.getSize(), size);
  EXPECT_TRUE(importCapsule(p.capsule, p.copy, p.report, [](double done) { return done < 0.5; }).failed());
  EXPECT_TRUE(p.report.cancelled);
  EXPECT_FALSE(p.copy.exists());
  EXPECT_EQ(p.visible(), before);
  const auto largest = p.audio.getChildFile("wet.wav").getSize();
  for (const auto room : {juce::int64{100000}, largest - 10}) {
    const FullDisk disk(static_cast<rlim_t>(room));
    EXPECT_TRUE(p.unpackInto(p.copy).failed()) << room;
  }
  for (const auto room : {juce::int64{100000}, size - 10}) {
    const FullDisk disk(static_cast<rlim_t>(room));
    EXPECT_TRUE(p.pack().failed()) << room;
  }
  EXPECT_EQ(p.capsule.getSize(), size);
  EXPECT_EQ(p.visible(), before);
  const auto locked = p.temp / "locked";
  locked.createDirectory();
  locked.setReadOnly(true);
  EXPECT_TRUE(p.unpackInto(locked.getChildFile("x")).failed());
  EXPECT_TRUE(exportCapsule(*p.session->data(), p.audio, {}, locked.getChildFile("x"), p.report).failed());
}

TEST(StoredZip, WideFieldsReadBack) {
  TempFolder temp;
  const Files files{{"a", "first"}, {"b", ""}, {"c", juce::String::repeatedString("x", 5000)}};
  for (const juce::int64 from : {0, 10, 1000}) {  // everything wide, or only some of it
    zipUp(temp / "z.zip", files, from);
    EXPECT_EQ(unpack(temp / "z.zip"), files) << from;
    juce::ChildProcess unzip;
    ASSERT_TRUE(unzip.start(juce::StringArray{"/usr/bin/unzip", "-tq", (temp / "z.zip").getFullPathName()}));
    EXPECT_TRUE(unzip.readAllProcessOutput().contains("No errors")) << from;
  }
}
