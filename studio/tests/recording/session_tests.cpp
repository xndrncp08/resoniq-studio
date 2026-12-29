#include "TestSession.h"

using namespace resoniq;

namespace {

Take take(const juce::String& id, std::int64_t length, std::int64_t at = 0) {
  Take t;
  t.id = id;
  t.name = id;
  t.di = {id + "-di.wav", 100};
  t.wet = {id + "-wet.wav", 200};
  t.length = length;
  t.at = at;
  return t;
}

// One guitar track with one clip, [1000, 11000), of a take that is longer at
// both ends: it could cover [0, 20000).
struct Fixture {
  SessionData d;
  juce::String track = addTrack(d, TrackKind::guitar, "Guitar");
  juce::String clip;
  Fixture() {
    Clip c;
    c.id = clip = newId();
    c.position = 1000;
    c.length = 10000;
    c.offset = 1000;
    c.takes = {take("a", 20000), take("b", 20000)};
    c.takeId = "a";
    findTrack(d, track)->clips.push_back(c);
  }
  Clip& at(const juce::String& id) { return *findClip(d, id).second; }
  std::vector<Clip>& clips() { return findTrack(d, track)->clips; }
};

void expectSound(const SessionData& d) {
  SessionData back;
  const auto read = fromVar(toVar(d), back);
  EXPECT_TRUE(read.wasOk()) << read.getErrorMessage();
  EXPECT_EQ(jsonOf(back), jsonOf(d));
}

// File sample of the heard take that sounds at a timeline position.
std::int64_t heardAt(const Clip& c, std::int64_t position) {
  return position - c.origin() - c.take()->at + c.take()->wet.start;
}

}  // namespace

TEST(SessionData, JsonHoldsEverything) {
  Fixture f;
  f.d.tempo = {91.37, 7, 8};
  f.d.loop = {true, 4800, 96000};
  f.d.punch = {true, 1, std::int64_t{1} << 40};  // past 32 bits
  f.d.markers.push_back({newId(), juce::String::fromUTF8("Refrän"), 1234, {}});
  const auto bus = addTrack(f.d, TrackKind::bus, "Bus");
  auto& t = *findTrack(f.d, f.track);
  t.output = bus;
  t.levelDb = -6.1;
  t.pan = 1.0 / 3.0;
  setLane(t, AutomationLane::kLevel, {{0, -6.0f, false}, {500, 0.1f, true}});
  setLane(t, "drive", {{7, 0.5f, false}});
  auto rig = std::make_unique<juce::DynamicObject>();
  rig->setProperty("amp", "clean");
  f.at(f.clip).takes[0].rig = rig.release();
  setFades(f.d, f.clip, {100, FadeCurve::equalPower}, {200, FadeCurve::linear});
  expectSound(f.d);
  SessionData back;
  ASSERT_TRUE(fromVar(juce::JSON::parse(juce::JSON::toString(toVar(f.d))), back).wasOk());
  EXPECT_EQ(back.punch.end, std::int64_t{1} << 40);
  EXPECT_EQ(findTrack(back, f.track)->lanes[0].points[1].value, 0.1f);
  EXPECT_TRUE(findTrack(back, f.track)->lanes[0].points[1].hold);
  EXPECT_EQ(findClip(back, f.clip).second->fadeIn.curve, FadeCurve::equalPower);
}

TEST(SessionData, RefusesWhatNoEditCouldMake) {
  const auto refuses = [](auto&& spoil) {
    Fixture f;
    spoil(f);
    SessionData untouched;
    return fromVar(toVar(f.d), untouched).failed() && untouched.tracks.empty();
  };
  EXPECT_FALSE(refuses([](Fixture&) {}));
  EXPECT_TRUE(refuses([](Fixture& f) { f.at(f.clip).takes[0].wet.file = "../../etc/passwd"; }));
  EXPECT_TRUE(refuses([](Fixture& f) { f.at(f.clip).takes[0].di.file = "/tmp/a.wav"; }));
  EXPECT_TRUE(refuses([](Fixture& f) { f.at(f.clip).length = -5; }));
  EXPECT_TRUE(refuses([](Fixture& f) { f.at(f.clip).position = std::int64_t{1} << 60; }));
  EXPECT_TRUE(refuses([](Fixture& f) { f.at(f.clip).takeId = "gone"; }));
  EXPECT_TRUE(refuses([](Fixture& f) { f.clips().push_back(f.clips()[0]); }));  // same id twice
  EXPECT_TRUE(refuses([](Fixture& f) { f.d.tracks[0].output = f.d.tracks[0].id; }));
  EXPECT_TRUE(refuses([](Fixture& f) { f.d.sampleRate = 0; }));
}

TEST(SessionEdits, TrimStopsAtTheTakeAndKeepsAudioInPlace) {
  Fixture f;
  const auto before = heardAt(f.at(f.clip), 5000);
  ASSERT_TRUE(trimClip(f.d, f.clip, 3000, 9000));
  EXPECT_EQ(heardAt(f.at(f.clip), 5000), before);
  ASSERT_TRUE(trimClip(f.d, f.clip, -500, 900000));
  EXPECT_EQ(f.at(f.clip).position, 0);
  EXPECT_EQ(f.at(f.clip).end(), 20000);
  EXPECT_EQ(heardAt(f.at(f.clip), 5000), before);
  EXPECT_FALSE(trimClip(f.d, f.clip, 9000, 9000));
}

TEST(SessionEdits, SplitIsSeamlessAndKeepsOuterFades) {
  Fixture f;
  setFades(f.d, f.clip, {500, {}}, {700, {}});
  EXPECT_TRUE(splitClip(f.d, f.clip, 1000).isEmpty());
  const auto right = splitClip(f.d, f.clip, 4000);
  ASSERT_TRUE(right.isNotEmpty());
  EXPECT_EQ(f.at(f.clip).end(), 4000);
  EXPECT_EQ(f.at(right).position, 4000);
  EXPECT_EQ(heardAt(f.at(right), 4000), heardAt(f.at(f.clip), 3999) + 1);
  EXPECT_EQ(f.at(f.clip).fadeIn.length, 500);
  EXPECT_EQ(f.at(f.clip).fadeOut.length, 0);
  EXPECT_EQ(f.at(right).fadeIn.length, 0);
  EXPECT_EQ(f.at(right).fadeOut.length, 700);
  expectSound(f.d);
}

TEST(SessionEdits, FadesNeverOutgrowTheClip) {
  Fixture f;
  setFades(f.d, f.clip, {8000, {}}, {8000, {}});
  EXPECT_EQ(f.at(f.clip).fadeOut.length, 2000);
  trimClip(f.d, f.clip, 1000, 1100);
  EXPECT_EQ(f.at(f.clip).fadeIn.length, 100);
  EXPECT_EQ(f.at(f.clip).fadeOut.length, 0);
}

TEST(SessionEdits, FadesMakeCompleteCrossfades) {
  const Fade linear{480, FadeCurve::linear}, power{480, FadeCurve::equalPower};
  for (int i = 0; i <= 480; ++i) {
    EXPECT_NEAR(linear.gainAt(i) + linear.gainAt(480 - i), 1.0f, 1e-6f);
    EXPECT_NEAR(std::pow(power.gainAt(i), 2.0f) + std::pow(power.gainAt(480 - i), 2.0f), 1.0f, 1e-6f);
  }
}

TEST(SessionEdits, CrossfadeUsesWhatTheTakesHave) {
  Fixture f;
  const auto right = splitClip(f.d, f.clip, 4000);
  const auto heard = heardAt(f.at(right), 5000);
  ASSERT_TRUE(crossfade(f.d, f.clip, right, 300, FadeCurve::linear));
  EXPECT_EQ(f.at(f.clip).end() - f.at(right).position, 300);
  EXPECT_EQ(f.at(f.clip).fadeOut.length, 300);
  EXPECT_EQ(f.at(right).fadeIn.length, 300);
  EXPECT_EQ(heardAt(f.at(right), 5000), heard);
  // The left take now ends 50 past the cut, so the right clip gives the rest.
  Fixture g;
  const auto r = splitClip(g.d, g.clip, 4000);
  g.at(g.clip).takes[0].length = 4050;
  ASSERT_TRUE(crossfade(g.d, g.clip, r, 300, FadeCurve::linear));
  EXPECT_EQ(g.at(g.clip).end(), 4050);
  EXPECT_EQ(g.at(r).position, 3750);
  EXPECT_FALSE(crossfade(g.d, r, g.clip, 300, FadeCurve::linear));  // wrong way round
  expectSound(g.d);
}

TEST(SessionEdits, MoveAcrossTracksButNotOntoABus) {
  Fixture f;
  const auto other = addTrack(f.d, TrackKind::audio, "Other");
  const auto bus = addTrack(f.d, TrackKind::bus, "Bus");
  EXPECT_FALSE(moveClip(f.d, f.clip, 0, bus));
  ASSERT_TRUE(moveClip(f.d, f.clip, -40, other));
  EXPECT_EQ(findClip(f.d, f.clip).first->id, other);
  EXPECT_EQ(f.at(f.clip).position, 0);
  EXPECT_TRUE(f.clips().empty());
  findTrack(f.d, other)->output = bus;
  ASSERT_TRUE(removeTrack(f.d, bus));
  EXPECT_TRUE(findTrack(f.d, other)->output.isEmpty());
}

TEST(SessionEdits, CompingHearsOneTakeInsideTheRange) {
  Fixture f;
  const auto middle = compTake(f.d, f.clip, "b", 3000, 6000, 200);
  ASSERT_TRUE(middle.isNotEmpty());
  EXPECT_EQ(f.clips().size(), 3u);
  EXPECT_EQ(f.at(middle).takeId, "b");
  EXPECT_EQ(f.at(f.clip).takeId, "a");
  EXPECT_EQ(f.at(f.clip).fadeOut.length, 200);
  EXPECT_EQ(f.at(f.clip).fadeOut.curve, FadeCurve::equalPower);
  EXPECT_EQ(f.at(middle).origin(), f.at(f.clip).origin());
  // Back to the first take: the same signal on both sides has to fade linearly.
  const auto again = compTake(f.d, middle, "a", 0, 1 << 20, 200);
  EXPECT_EQ(again, middle);
  const auto inside = compTake(f.d, middle, "a", 4000, 5000, 100);
  EXPECT_EQ(f.at(inside).fadeIn.curve, FadeCurve::linear);
  expectSound(f.d);
}

TEST(SessionEdits, PunchingInKeepsTheOldTakeUnderneath) {
  Fixture f;
  const auto id = placeTakes(f.d, f.track, 4000, 6000, {take("new", 2000)}, 240);
  ASSERT_TRUE(id.isNotEmpty());
  EXPECT_EQ(f.clips().size(), 3u);
  auto& fresh = f.at(id);
  ASSERT_EQ(fresh.takes.size(), 3u);
  EXPECT_EQ(fresh.takeId, "new");
  const auto& left = f.at(f.clip);
  EXPECT_EQ(left.end() - fresh.position, 240);  // the old take runs on under the fade
  const auto heard = heardAt(left, 4100);
  chooseTake(f.d, id, "a");
  EXPECT_EQ(heardAt(f.at(id), 4100), heard);  // the old take, where it always was
  expectSound(f.d);
}

TEST(SessionEdits, LoopTakesSkipAScrapAtTheEnd) {
  SessionData d;
  const auto track = addTrack(d, TrackKind::guitar, "G");
  const auto id = placeTakes(d, track, 0, 1000, {take("1", 1000), take("2", 1000), take("3", 12)}, 5);
  EXPECT_EQ(findClip(d, id).second->takeId, "2");
  EXPECT_EQ(findClip(d, id).second->takes.size(), 3u);
}

TEST(SessionEdits, LanesStaySortedAndSlideOrHold) {
  Track t;
  setLane(t, AutomationLane::kPan, {{200, 1.0f, false}, {100, 0.0f, false}, {200, 0.5f, true}, {300, -1.0f, false}, {-5, 9.0f, false}});
  const auto& lane = *t.lane(AutomationLane::kPan);
  ASSERT_EQ(lane.points.size(), 3u);
  EXPECT_FLOAT_EQ(lane.valueAt(0), 0.0f);
  EXPECT_FLOAT_EQ(lane.valueAt(150), 0.25f);
  EXPECT_FLOAT_EQ(lane.valueAt(299), 0.5f);
  EXPECT_FLOAT_EQ(lane.valueAt(300), -1.0f);
  EXPECT_FLOAT_EQ(lane.valueAt(99999), -1.0f);
  setLane(t, AutomationLane::kPan, {});
  EXPECT_TRUE(t.lanes.empty());
}

TEST(Session, UndoReturnsTheExactJson) {
  TempFolder temp;
  auto session = makeSession(temp / "s");
  Fixture f;
  session->perform("Start", [&](SessionData& d) { d = f.d; return true; });
  std::vector<juce::String> states{jsonOf(*session->data())};
  const auto edit = [&](auto&& fn) {
    ASSERT_TRUE(session->perform("Edit", fn));
    states.push_back(jsonOf(*session->data()));
  };
  edit([&](SessionData& d) { return moveClip(d, f.clip, 77); });
  edit([&](SessionData& d) { return trimClip(d, f.clip, 500, 5000); });
  edit([&](SessionData& d) { return splitClip(d, f.clip, 2000).isNotEmpty(); });
  edit([&](SessionData& d) { return compTake(d, f.clip, "b", 600, 700, 10).isNotEmpty(); });
  edit([&](SessionData& d) { return duplicateClip(d, f.clip, 40000).isNotEmpty(); });
  edit([&](SessionData& d) { return setFades(d, f.clip, {10, {}}, {20, {}}); });
  edit([&](SessionData& d) { return placeTakes(d, f.track, 100, 45000, {take("n", 44900)}, 50).isNotEmpty(); });
  edit([&](SessionData& d) { setLane(d.tracks[0], "x", {{1, 2.0f, false}}); return true; });
  edit([&](SessionData& d) { return removeTrack(d, f.track); });
  for (auto i = states.size() - 1; i-- > 0;) {
    ASSERT_TRUE(session->undo());
    EXPECT_EQ(jsonOf(*session->data()), states[i]);
  }
  for (std::size_t i = 1; i < states.size(); ++i) {
    ASSERT_TRUE(session->redo());
    EXPECT_EQ(jsonOf(*session->data()), states[i]);
  }
  EXPECT_FALSE(session->redo());
}

TEST(Session, AGestureUndoesAsOneAndAFailedEditIsNoStep) {
  TempFolder temp;
  auto session = makeSession(temp / "s");
  for (int i = 1; i <= 5; ++i)
    session->perform("Master", [&](SessionData& d) { d.masterDb = -i; return true; }, "drag 1");
  EXPECT_FALSE(session->perform("Nothing", [](SessionData& d) { d.masterDb = 99; return false; }));
  EXPECT_EQ(session->data()->masterDb, -5);
  ASSERT_TRUE(session->undo());
  EXPECT_EQ(session->data()->masterDb, 0);
  EXPECT_FALSE(session->undo());
}

TEST(Session, UnknownFieldsSurviveALoadAndSave) {
  TempFolder temp;
  Fixture f;
  makeSession(temp / "s")->perform("", [](SessionData&) { return true; });
  auto json = toVar(f.d);
  json.getDynamicObject()->setProperty("future", "kept");
  json["tracks"][0].getDynamicObject()->setProperty("colour", 7);
  json["tracks"][0]["clips"][0].getDynamicObject()->setProperty("tint", 8);
  json["tracks"][0]["clips"][0]["takes"][0].getDynamicObject()->setProperty("rating", 5);
  (temp / "s/session.json").replaceWithText(juce::JSON::toString(json));
  std::unique_ptr<Session> session;
  ASSERT_TRUE(Session::open(temp / "s", session).wasOk());
  session->perform("Rename", [](SessionData& d) { d.tracks[0].name = "Lead"; return true; });
  ASSERT_TRUE(session->save().wasOk());
  const auto back = juce::JSON::parse(temp / "s/session.json");
  EXPECT_EQ(back["future"].toString(), "kept");
  EXPECT_EQ(static_cast<int>(back["tracks"][0]["colour"]), 7);
  EXPECT_EQ(back["tracks"][0]["name"].toString(), "Lead");
  EXPECT_EQ(static_cast<int>(back["tracks"][0]["clips"][0]["tint"]), 8);
  EXPECT_EQ(static_cast<int>(back["tracks"][0]["clips"][0]["takes"][0]["rating"]), 5);
}

TEST(Session, RefusesDamagedNewerAndExistingSessions) {
  TempFolder temp;
  const auto folder = temp / "s";
  makeSession(folder);
  std::unique_ptr<Session> session;
  EXPECT_TRUE(Session::create(folder, 48000, session).failed());
  const auto file = folder.getChildFile("session.json");
  const auto good = file.loadFileAsString();
  file.replaceWithText(good.substring(0, good.length() / 2));
  EXPECT_TRUE(Session::open(folder, session).failed());
  file.replaceWithText(good.replace("\"version\": 1", "\"version\": 2"));
  EXPECT_TRUE(Session::open(folder, session).getErrorMessage().contains("newer"));
  EXPECT_EQ(session, nullptr);
}

TEST(Session, ReportsANewerAutosaveUntilItIsSaved) {
  TempFolder temp;
  const auto folder = temp / "s";
  auto session = makeSession(folder);
  EXPECT_EQ(Session::newerAutosave(folder), juce::File());
  session->perform("Level", [](SessionData& d) { d.masterDb = -3; return true; });
  ASSERT_TRUE(session->autosave().wasOk());
  session.reset();  // the app dies here
  const auto autosave = Session::newerAutosave(folder);
  ASSERT_TRUE(autosave.existsAsFile());
  ASSERT_TRUE(Session::open(folder, session, autosave).wasOk());
  EXPECT_EQ(session->data()->masterDb, -3);
  EXPECT_TRUE(session->isDirty());
  ASSERT_TRUE(session->save().wasOk());
  EXPECT_FALSE(session->isDirty());
  EXPECT_EQ(Session::newerAutosave(folder), juce::File());
  ASSERT_TRUE(Session::open(folder, session).wasOk());
  EXPECT_EQ(session->data()->masterDb, -3);
}

TEST(Session, KeepsTheLastBackups) {
  TempFolder temp;
  auto session = makeSession(temp / "s");
  session->backupsToKeep = 3;
  for (int i = 1; i <= 6; ++i) {
    session->perform("Level", [&](SessionData& d) { d.masterDb = -i; return true; });
    ASSERT_TRUE(session->save().wasOk());
    juce::Thread::sleep(2);
  }
  const auto backups = Session::backups(temp / "s");
  ASSERT_EQ(backups.size(), 3);
  std::unique_ptr<Session> old;
  ASSERT_TRUE(Session::open(temp / "s", old, backups[0]).wasOk());
  EXPECT_EQ(old->data()->masterDb, -5);
}

TEST(Session, AFailedSaveKeepsTheOldFileAndTheWork) {
  TempFolder temp;
  const auto folder = temp / "s";
  auto session = makeSession(folder);
  const auto before = folder.getChildFile("session.json").loadFileAsString();
  session->perform("Level", [](SessionData& d) { d.masterDb = -3; return true; });
  folder.setReadOnly(true);
  EXPECT_TRUE(session->save().failed());
  EXPECT_TRUE(session->autosave().failed());
  folder.setReadOnly(false);
  EXPECT_EQ(folder.getChildFile("session.json").loadFileAsString(), before);
  EXPECT_TRUE(session->isDirty());
  EXPECT_TRUE(session->save().wasOk());
}

TEST(Session, AFullDiskKeepsTheOldFileAndTheWork) {
  TempFolder temp;
  const auto session = makeSession(temp / "s");
  const auto file = temp / "s/session.json";
  const auto before = file.loadFileAsString();
  session->perform("Add", [](SessionData& d) { return addTrack(d, TrackKind::audio, juce::String::repeatedString("x", 5000)).isNotEmpty(); });
  {
    const FullDisk disk(2000);
    EXPECT_TRUE(session->save().failed());
    EXPECT_TRUE(session->autosave().failed());
  }
  EXPECT_EQ(file.loadFileAsString(), before);
  EXPECT_TRUE(session->isDirty());
  EXPECT_TRUE(session->save().wasOk());
  EXPECT_NE(file.loadFileAsString(), before);
}
