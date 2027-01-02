// The Lab's instruments: captures and tests, over the real workstation and the
// synthetic guitar (MockBackend::playAudio is its audio device).

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <set>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"
#include "core/KnobScale.h"
#include "services/RigGenes.h"
#include "services/RigHealth.h"
#include "studio/analysis/EqModel.h"
#include "views/lab/WaveStrip.h"

namespace t3k::ui::testbed {

namespace {

using namespace drive;

constexpr const char* kTabs[] = {"Match", "Scope", "Check", "Passport", "Blind", "Atlas", "Breed"};

// The Lab with one instrument up, by the name of its tab.
void openLab(PluginRoot& root, const char* tab) {
  root.showView(StudioView::lab);
  clickByHelp(root, juce::String(tab) + ":");
  wait(200);
}

// The guitar plays while the screen keeps up with it.
void play(MockBackend& backend, double seconds) {
  for (double t = 0; t < seconds; t += 0.1) {
    backend.playAudio(0.1);
    wait(35);
  }
}

// A guitar that sounds like one: plucked strings, an arpeggio over a few chords.
class Guitar {
public:
  float next() {
    if (time_ % 9600 == 0) pluck();
    ++time_;
    float sum = 0.0f;
    for (auto& s : strings_) {
      if (s.line.empty()) continue;
      const size_t after = (s.at + 1) % s.line.size();
      const float v = s.line[s.at];
      s.line[s.at] = 0.996f * (0.62f * v + 0.38f * s.line[after]);
      s.at = after;
      sum += v;
    }
    return 0.22f * sum;
  }

private:
  void pluck() {
    static constexpr int kChords[4][6] = {{40, 47, 52, 55, 59, 64}, {45, 52, 57, 60, 64, 69}, {43, 50, 55, 59, 62, 67}, {47, 54, 59, 62, 66, 71}};
    const int n = time_ / 9600;
    auto& s = strings_[static_cast<size_t>(n % 6)];
    const double hz = 440.0 * std::pow(2.0, (kChords[n / 12 % 4][n % 6] - 69) / 12.0);
    s.line.resize(static_cast<size_t>(48000.0 / hz));
    for (auto& v : s.line) v = random_.nextFloat() * 2.0f - 1.0f;
    s.at = 0;
  }
  struct String {
    std::vector<float> line;
    size_t at = 0;
  };
  std::array<String, 6> strings_;
  int time_ = 0;
  juce::Random random_{7};
};

// It is played into the workstation, as the audio device would.
void strum(MockBackend& backend, const std::function<float()>& guitar, double seconds) {
  auto& station = *backend.workstation();
  constexpr int kBlock = 480;
  std::array<std::vector<float>, 2> in, out;
  for (auto* side : {&in, &out})
    for (auto& c : *side) c.resize(kBlock);
  for (int blocks = juce::roundToInt(seconds * 100.0); --blocks >= 0;) {
    for (size_t i = 0; i < kBlock; ++i) {
      in[0][i] = in[1][i] = guitar();
      out[0][i] = out[1][i] = 0.4f * std::tanh(4.0f * in[0][i]);
    }
    const float* const played[]{in[0].data(), in[1].data()};
    float* const heard[]{out[0].data(), out[1].data()};
    station.captureInput(played, 2, kBlock);
    station.process(heard, 2, kBlock);
    station.update();
  }
}

void strum(MockBackend& backend, Guitar& guitar, double seconds) {
  strum(backend, [&] { return guitar.next(); }, seconds);
}

// One open string, plucked once.
std::function<float()> openString(int note, float level) {
  juce::Random random(note);
  std::vector<float> line(static_cast<size_t>(48000.0 / (440.0 * std::pow(2.0, (note - 69) / 12.0))));
  for (auto& v : line) v = level * (random.nextFloat() * 2.0f - 1.0f);
  return [line, at = size_t{0}]() mutable {
    const size_t after = (at + 1) % line.size();
    const float v = line[at];
    line[at] = 0.998f * (0.6f * v + 0.4f * line[after]);
    at = after;
    return v;
  };
}

// The part of the passport that is up, played as it asks. `heard` strings of
// the open ones.
void play(PluginRoot& root, MockBackend& backend, Passports::Stage stage, size_t heard = 6) {
  using S = Passports::Stage;
  auto& p = *root.services().lab.passports;
  juce::Random random(3);
  Guitar guitar;
  const auto chunk = [&](const std::function<float()>& next) {
    strum(backend, next, 0.3);
    wait(40);
  };
  if (stage != S::strings) {
    for (int i = 0; i < 60 && p.passport().stage() == stage && p.passport().problem().isEmpty(); ++i)
      chunk([&] { return 0.0004f * (random.nextFloat() - 0.5f) + (stage == S::silence ? 0.0f : stage == S::soft ? 0.09f : 0.75f) * guitar.next(); });
    return;
  }
  for (int i = 0; i < 4; ++i) chunk([] { return 0.0f; });
  const auto notes = p.tuning();
  for (size_t s = 0; s < std::min(heard, notes.size()); ++s) {
    auto string = openString(notes[s], 0.5f);
    for (int i = 0; i < 6 && p.passport().stage() == S::strings; ++i) chunk(string);
  }
}
void meet(PluginRoot& root, MockBackend& backend, const juce::String& name) {
  using S = Passports::Stage;
  auto& p = *root.services().lab.passports;
  p.start(name);
  for (const auto stage : {S::silence, S::soft, S::hard, S::strings}) play(root, backend, stage);
}

void silence(MockBackend& backend, double seconds) {
  constexpr int kBlock = 480;
  std::vector<float> a(kBlock), b(kBlock);
  float* const both[]{a.data(), b.data()};
  for (int blocks = juce::roundToInt(seconds * 100.0); --blocks >= 0;) {
    backend.workstation()->captureInput(both, 2, kBlock);
    backend.workstation()->process(both, 2, kBlock);
  }
}

// The same guitar through someone else's amp, as a file.
juce::File reference(double seconds) {
  const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("Clean verse", ".wav");
  Guitar guitar;
  for (int i = 0; i < 4800; ++i) guitar.next();
  juce::AudioBuffer<float> audio(1, juce::roundToInt(seconds * 48000.0));
  for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample(0, i, 0.5f * std::tanh(5.0f * guitar.next()));
  using T = resoniq::EqBand::Type;
  resoniq::applyEq({{{T::lowShelf, 140.0f, -4.0f, 0.71f}, {T::bell, 420.0f, -5.0f, 1.0f}, {T::bell, 900.0f, 0.0f, 1.0f},
                     {T::bell, 2400.0f, 6.0f, 0.9f}, {T::bell, 3500.0f, 0.0f, 1.4f}, {T::highShelf, 6500.0f, -5.0f, 0.71f}}}, audio, 48000.0);
  juce::WavAudioFormat wav;
  std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
  if (auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(48000.0).withNumChannels(1).withBitsPerSample(24)))
    writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
  return file;
}

void drop(juce::Component& root, const juce::File& file) {
  std::function<bool(juce::Component&)> visit = [&](juce::Component& c) {
    if (!c.isVisible()) return false;
    for (auto* child : c.getChildren())
      if (visit(*child)) return true;
    auto* target = dynamic_cast<juce::FileDragAndDropTarget*>(&c);
    if (target == nullptr || !target->isInterestedInFileDrag({file.getFullPathName()})) return false;
    target->filesDropped({file.getFullPathName()}, 10, 10);
    return true;
  };
  visit(root);
}

juce::Component* findByTitle(juce::Component& root, const juce::String& title) {
  for (auto* child : root.getChildren())
    if (child->isVisible()) {
      const auto* key = dynamic_cast<Clickable*>(child);
      if ((key != nullptr ? key->accessibleName() : child->getTitle()) == title) return child;
      if (auto* found = findByTitle(*child, title)) return found;
    }
  return nullptr;
}

// Until the ivory key at the foot of the column says something else.
bool settle(PluginRoot& root, int ms = 20000) {
  for (int waited = 0; waited < ms; waited += 100) {
    wait(100);
    if (findByTitle(root, "Stop comparing") == nullptr) return true;
  }
  return false;
}

void playIn(PluginRoot& root, MockBackend& backend, double seconds) {
  Guitar guitar;
  clickByHelp(root, "Record:");
  for (double t = 0; t < seconds; t += 0.4) {
    strum(backend, guitar, 0.4);
    wait(45);
  }
}

void matched(PluginRoot& root, MockBackend& backend) {
  backend.playAudio(0.01);
  openLab(root, "Match");
  const auto file = reference(48.0);
  drop(root, file);
  wait(1500);
  playIn(root, backend, 12.0);
  clickByHelp(root, "Record:");
  settle(root);
  file.deleteFile();
}

void scope(PluginRoot& root, MockBackend& backend) {
  openLab(root, "Scope");
  play(backend, 1.2);
  clickByHelp(root, "Freeze:");
  play(backend, 2.1);
}

// The engine's own figures, with a load that goes up and down a little.
void measure(MockBackend& backend, double percent, double peak, int late) {
  backend.setMetrics({});
  const auto m = backend.getPerformanceMetrics().clone();
  const auto callback = m["callback"];
  static int callbacks = 90000;
  callback.getDynamicObject()->setProperty("smoothedPercent", percent);
  callback.getDynamicObject()->setProperty("peakPercent", peak);
  callback.getDynamicObject()->setProperty("callbacks", callbacks += 75);
  callback.getDynamicObject()->setProperty("overBudget", late);
  if (const auto* blocks = m["blocks"].getArray())
    for (int i = 0; i < blocks->size(); ++i) {
      const double us = percent / 100.0 * 2666.7 * (i % 3 == 1 ? 0.55 : 0.16);
      blocks->getReference(i).getDynamicObject()->setProperty("smoothedUs", us);
      blocks->getReference(i).getDynamicObject()->setProperty("peakUs", us * 1.4);
    }
  backend.setMetrics(m);
}

void check(PluginRoot& root, MockBackend& backend) {
  openLab(root, "Check");
  for (int i = 0; i < 40; ++i) {
    measure(backend, 21.0 + 1.6 * std::sin(i * 0.7) + (i % 9 == 0 ? 4.0 : 0.0), 34.0, 0);
    wait(205);
  }
}
void checkBusy(PluginRoot& root, MockBackend& backend) {
  openLab(root, "Check");
  for (int i = 0; i < 20; ++i) {
    measure(backend, 78.0 + 3.0 * std::sin(i * 0.7), 104.0, 3);
    wait(205);
  }
}

void passport(PluginRoot& root, MockBackend& backend) {
  backend.playAudio(0.01);
  openLab(root, "Passport");
  meet(root, backend, "Old faithful");
}

// Four snapshots over one phrase, up to the point where the player listens.
void blind(PluginRoot& root, MockBackend& backend) {
  backend.playAudio(0.01);
  openLab(root, "Blind");
  playIn(root, backend, 6.0);
  clickByHelp(root, "Record:");
  clickByHelp(root, "Start:");
  auto& test = *root.services().lab.blind;
  for (int i = 0; i < 200 && test.stage() == BlindTest::Stage::preparing; ++i) wait(50);
  backend.workstation()->update();
  play(backend, 0.6);
}
// Five rounds, chosen by the number on the cap.
void revealed(PluginRoot& root, MockBackend& backend) {
  blind(root, backend);
  for (const int slot : {1, 0, 2, 1, 1}) {
    click(root, *buttonNamed(root, "Sound " + juce::String(slot + 1)));
    clickByHelp(root, "This one:");
  }
  clickByHelp(root, "Reveal:");
  play(backend, 0.6);
}

void breed(PluginRoot& root, MockBackend&) {
  openLab(root, "Breed");
  clickByHelp(root, "Breed four:");
  wait(300);
  for (const int n : {1, 4, 2}) {
    click(root, *buttonNamed(root, "Variation " + juce::String(n)));
    wait(60);
  }
  wait(300);
}

// The map with everything on it, and one that is not in the rig picked.
void atlas(PluginRoot& root, MockBackend&, const char* pick, bool cabinets = false) {
  openLab(root, "Atlas");
  for (int i = 0; i < 400 && buttonNamed(root, "Stop") != nullptr && buttonNamed(root, "Stop")->isVisible(); ++i) wait(25);
  if (cabinets) clickByHelp(root, "Cabinets:");
  wait(300);
  auto& a = *root.services().lab.atlas;
  for (const auto& place : a.map().places)
    if (a.name(place.id) == pick) {
      a.pick(place.id);
      break;
    }
  wait(300);
}

const StudioScenarios scenarios{{
    {"lab-atlas-empty", "main-empty", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend& backend) { backend.shelf->empty = true; openLab(root, "Atlas"); wait(200); }},
    {"lab-atlas-measuring", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend& backend) { backend.shelf->pauseMs = 60; openLab(root, "Atlas"); wait(700); }},
    {"lab-atlas", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend& backend) { atlas(root, backend, "Lead"); }},
    {"lab-atlas-rig", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend& backend) { atlas(root, backend, ""); }},
    {"lab-atlas-cabinets", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend& backend) { atlas(root, backend, "2 x 12 open back", true); clickByHelp(root, "Hear:"); wait(300); }},
    {"lab-atlas-small", "main-mono", R"({"width": 720, "height": 440})", [](PluginRoot& root, MockBackend& backend) { atlas(root, backend, "Rhythm"); }},
    {"lab-atlas-large", "main-mono", R"({"width": 1920, "height": 1080})", [](PluginRoot& root, MockBackend& backend) { atlas(root, backend, "Rhythm"); }},
    {"lab-breed-rest", "main-pedals", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend&) { openLab(root, "Breed"); }},
    {"lab-breed", "main-pedals", R"({"width": 1280, "height": 800})", breed},
    {"lab-breed-small", "main-pedals", R"({"width": 720, "height": 440})", breed},
    {"lab-breed-large", "main-pedals", R"({"width": 1920, "height": 1080})", breed},
    {"lab-blind-rest", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend&) { openLab(root, "Blind"); }},
    {"lab-blind", "main-mono", R"({"width": 1280, "height": 800})", blind},
    {"lab-blind-small", "main-mono", R"({"width": 720, "height": 440})", blind},
    {"lab-blind-reveal", "main-mono", R"({"width": 1280, "height": 800})", revealed},
    {"lab-blind-reveal-small", "main-mono", R"({"width": 720, "height": 440})", revealed},
    {"lab-blind-large", "main-mono", R"({"width": 1920, "height": 1080})", blind},
    {"lab-scope", "main-mono", R"({"width": 1280, "height": 800})", scope},
    {"lab-scope-small", "main-mono", R"({"width": 720, "height": 440})", scope},
    {"lab-scope-large", "main-mono", R"({"width": 1920, "height": 1080})", scope},
    {"lab-match-rest", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend&) { openLab(root, "Match"); }},
    {"lab-match-record", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend& backend) {
       backend.playAudio(0.01);
       openLab(root, "Match");
       playIn(root, backend, 7.0);
     }},
    {"lab-match", "main-mono", R"({"width": 1280, "height": 800})", matched},
    {"lab-match-small", "main-mono", R"({"width": 720, "height": 440})", matched},
    {"lab-match-applied", "main-mono", R"({"width": 1920, "height": 1080})", [](PluginRoot& root, MockBackend& backend) {
       matched(root, backend);
       clickByHelp(root, "Apply:");
       settle(root);
     }},
    {"lab-check", "main-mono", R"({"width": 1280, "height": 800})", check},
    {"lab-check-found", "main-meters-hot", R"({"width": 1280, "height": 800})", checkBusy},
    {"lab-check-large", "main-stereo-branch-merge", R"({"width": 1920, "height": 1080})", check},
    {"lab-check-small", "main-mono", R"({"width": 720, "height": 440})", check},
    {"lab-passport-rest", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend&) { openLab(root, "Passport"); }},
    {"lab-passport-play", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend& backend) {
       backend.playAudio(0.01);
       openLab(root, "Passport");
       using S = Passports::Stage;
       root.services().lab.passports->start("Old faithful");
       for (const auto stage : {S::silence, S::soft}) play(root, backend, stage);
       Guitar guitar;
       for (int i = 0; i < 10; ++i) {
         strum(backend, [&] { return 0.75f * guitar.next(); }, 0.3);
         wait(40);
       }
     }},
    {"lab-passport-strings", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend& backend) {
       backend.playAudio(0.01);
       openLab(root, "Passport");
       using S = Passports::Stage;
       root.services().lab.passports->start("Old faithful");
       for (const auto stage : {S::silence, S::soft, S::hard}) play(root, backend, stage);
       play(root, backend, S::strings, 3);
       auto string = openString(55, 0.5f);
       for (int i = 0; i < 3; ++i) {
         strum(backend, string, 0.3);
         wait(40);
       }
     }},
    {"lab-passport", "main-mono", R"({"width": 1280, "height": 800})", passport},
    {"lab-passport-small", "main-mono", R"({"width": 720, "height": 440})", passport},
    {"lab-passport-large", "main-mono", R"({"width": 1920, "height": 1080})", passport},
    {"lab-scope-rest", "main-mono", R"({"width": 1280, "height": 800})", [](PluginRoot& root, MockBackend&) { openLab(root, "Scope"); }},
}};

// The finding with a word in its title.
const RigFinding* finding(const std::vector<RigFinding>& all, const juce::String& word) {
  for (const auto& f : all)
    if (f.title.contains(word)) return &f;
  return nullptr;
}

struct LabTests : juce::UnitTest {
  LabTests() : juce::UnitTest("Lab", "ui") {}

  void runTest() override {
    const auto fixtures = Fixtures::load(fixturesDir().getChildFile("scenarios.json"));
    const auto run = [&](const char* id, const std::function<void(PluginRoot&, MockBackend&, ScaledHost&)>& check) {
      const auto* scenario = fixtures.find(id);
      expect(scenario != nullptr);
      if (scenario == nullptr) return;
      auto app = *scenario;
      app.data = scenario->data.clone();
      app.data["chain"].getDynamicObject()->setProperty("standalone", true);
      MockBackend backend(app.data);
      ScaledHost host(backend, app, fixtures.root);
      host.setSize(1280, 800);
      wait(50);
      backend.playAudio(0.01);  // the device comes up
      check(host.pluginRoot(), backend, host);
    };

    beginTest("every instrument opens at every size, with each control named");
    run("main-mono", [&](PluginRoot& root, MockBackend&, ScaledHost& host) {
      root.showView(StudioView::lab);
      for (const auto size : {juce::Point<int>(720, 440), juce::Point<int>(1280, 800), juce::Point<int>(2560, 1400)}) {
        host.setSize(size.x, size.y);
        for (const char* tab : kTabs) {
          clickByHelp(root, juce::String(tab) + ":");
          wait(20);
          expect(unnamedFocusables(root).isEmpty(), juce::String(tab) + ": " + unnamedFocusables(root).joinIntoString(", "));
        }
      }
    });

    beginTest("the Lab comes back to the instrument it was left at");
    run("main-mono", [&](PluginRoot& root, MockBackend&, ScaledHost&) {
      openLab(root, "Check");
      root.showView(StudioView::rig);
      root.showView(StudioView::lab);
      wait(20);
      expect(findByTitle(root, "Load") != nullptr);
    });

    beginTest("the scope looks only while it is open, freezes, and compares");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      auto& station = root.services().studio.workstation();
      openLab(root, "Scope");
      auto* compare = byHelpPrefix(root, "Compare:");
      expect(compare != nullptr && !compare->isEnabled());
      clickByHelp(root, "Freeze:");
      expect(root.services().lab.frozen == nullptr, "silence was frozen");
      play(backend, 1.2);
      expect(station.microscope.reading().hasSignal);
      clickByHelp(root, "Freeze:");
      expect(root.services().lab.frozen != nullptr && compare->isEnabled());
      clickByHelp(root, "Compare:");
      clickByHelp(root, "Input:");
      expect(station.isWatchingInput());
      auto* change = byHelpPrefix(root, "Change:");
      expect(change != nullptr && !change->isEnabled());
      clickByHelp(root, "Freeze:");
      expect(root.services().lab.frozen == nullptr && !compare->isEnabled());
      root.showView(StudioView::rig);
      const auto before = station.microscope.reading().rmsDb;
      play(backend, 0.3);
      expect(station.microscope.reading().rmsDb == before, "the scope went on after it was closed");
    });

    checkTests(run);
    matchTests(run);
    passportTests(run);
    blindTests(run);
    breedTests(run);
    atlasTests(run);
  }

  using Run = std::function<void(const char*, const std::function<void(PluginRoot&, MockBackend&, ScaledHost&)>&)>;

  void checkTests(const Run& run) {
    beginTest("a healthy rig has no findings, a sick one the right ones");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      const auto& chain = root.services().chain.state();
      const auto blocks = chain.toneBlocks();
      expect(blocks.size() >= 2);
      if (blocks.size() < 2) return;
      RigPeaks peaks;
      peaks.input = -12.0f;
      peaks.output = -6.0f;
      for (const auto* b : blocks) peaks.into[b->blockId] = -12.0f;
      const auto load = RigLoad::parse(backend.getPerformanceMetrics(), chain);
      expectEquals(static_cast<int>(load.blocks.size()), static_cast<int>(blocks.size()));
      expectEquals(load.blocks.front().us, 180.0);
      expect(findingsFor(load, chain, peaks).empty());

      peaks.output = 2.0f;
      peaks.into[blocks[1]->blockId] = 6.0f;
      auto sick = load;
      sick.overBudget = 3;
      sick.percent = 95.0;
      sick.runaway = true;
      const auto found = findingsFor(sick, chain, peaks);
      const auto* output = finding(found, "output is clipping");
      expect(output != nullptr && output->act == RigFinding::Act::turnOutputDown);
      expectWithinAbsoluteError(output->db, 3.0, 0.01);
      const auto* hot = finding(found, "driven past its capture");
      expect(hot != nullptr && hot->act == RigFinding::Act::turnBlockDown && hot->block == blocks[1]->blockId);
      expect(finding(found, "dropping out") != nullptr);
      const auto* cut = finding(found, "was cut");
      expect(cut != nullptr && cut->severity == RigFinding::Severity::problem);
      for (const auto& f : found) expect((f.act == RigFinding::Act::none) == f.label.isEmpty(), f.title);

      // Nobody played: no verdict on levels.
      peaks = {};
      expect(findingsFor(load, chain, peaks).empty());
    });

    beginTest("the keys on the findings do what they say");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      auto& services = root.services();
      const auto id = services.chain.state().toneBlocks()[1]->blockId;
      RigFinding down;
      down.act = RigFinding::Act::turnBlockDown;
      down.block = id;
      down.db = 6.0;
      backend.asOneEdit([&] { expect(remedy(down, services)); });
      services.chain.refresh(true);
      expectWithinAbsoluteError(services.chain.state().findBlock(id)->params.inputGain, 0.375, 0.001);

      auto* level = backend.parameter("outputLevel");
      const float before = level->getValue();
      RigFinding output;
      output.act = RigFinding::Act::turnOutputDown;
      output.db = 4.8;
      expect(remedy(output, services));
      expectWithinAbsoluteError(level->getValue(), before - 0.1f, 0.002f);

      backend.setRunaway();
      RigFinding cut;
      cut.act = RigFinding::Act::letThrough;
      expect(remedy(cut, services));
      expect(!static_cast<bool>(backend.getPerformanceMetrics()["output"]["runaway"]));

      RigFinding gone;
      gone.act = RigFinding::Act::turnBlockDown;
      gone.block = "no such block";
      expect(!remedy(gone, services));

      openLab(root, "Check");
      const int resets = backend.metricsResets();
      clickByHelp(root, "Check again:");
      expectEquals(backend.metricsResets(), resets + 1);
    });

    beginTest("a cabinet ahead of its amp is moved behind it");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      auto& services = root.services();
      auto order = std::vector<std::string>();
      const auto idOf = [&](const char* gear) {
        for (const auto* b : services.chain.state().toneBlocks())
          if (b->tone.gear == gear) return b->blockId;
        return std::string();
      };
      const auto amp = idOf("amp"), cab = idOf("cab");
      expect(!amp.empty() && !cab.empty());
      for (const auto& item : services.chain.state().chain) {
        if (item.blockId == cab) continue;
        if (item.blockId == amp) order.push_back(cab);
        order.push_back(item.blockId);
      }
      services.chain.reorderBlocks(order);
      const auto load = RigLoad::parse(backend.getPerformanceMetrics(), services.chain.state());
      const auto found = findingsFor(load, services.chain.state(), {});
      const auto* wrong = finding(found, "before the amp");
      expect(wrong != nullptr && wrong->act == RigFinding::Act::moveAfter);
      if (wrong == nullptr) return;
      expect(remedy(*wrong, services));
      expect(findingsFor(load, services.chain.state(), {}).empty());
    });
  }

  void matchTests(const Run& run) {
    beginTest("a match is recorded, compared, applied, heard both ways and kept");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      auto& services = root.services();
      openLab(root, "Match");
      auto* apply = byHelpPrefix(root, "Apply:");
      expect(apply != nullptr && !apply->isEnabled());
      matched(root, backend);
      auto& match = *services.lab.match;
      expect(match.result() && match.result()->enoughSignal, match.problem());
      expect(match.apart() && *match.apart() > 2.0f);
      expect(!match.moves().empty());
      expect(apply->isEnabled());
      if (!match.apart() || match.moves().empty()) return;
      const float apart = *match.apart();
      const auto eqOf = [&] { return services.chain.state().toneBlocks().back()->params.eq; };
      expect(eqOf().isFlat() || !eqOf().enabled);

      const auto moves = match.moves();
      const bool first = moves[0].on;
      match.choose(0, !first);
      expect(match.moves()[0].on != first);
      match.choose(0, first);

      clickByHelp(root, "Apply:");
      expect(match.applied() && match.hearingAfter());
      expect(eqOf().enabled && !eqOf().isFlat());
      expect(settle(root));
      expect(match.apart() && *match.apart() < 0.5f * apart, "measured " + juce::String(match.apart().value_or(-1.0f)) + " after " + juce::String(apart));
      expect(match.otherwise() == apart);

      clickByHelp(root, "Before:");
      expect(!match.hearingAfter() && (eqOf().isFlat() || !eqOf().enabled));
      expect(settle(root));
      expectWithinAbsoluteError(match.apart().value_or(-1.0f), apart, 0.05f);
      clickByHelp(root, "After:");
      expect(match.hearingAfter() && !eqOf().isFlat());
      expect(settle(root));
      clickByHelp(root, "Keep:");
      expect(!match.applied() && !eqOf().isFlat());
      expect(settle(root));
      expect(match.result().has_value());
    });

    beginTest("a change elsewhere ends before and after, and is measured");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      matched(root, backend);
      auto& match = *root.services().lab.match;
      clickByHelp(root, "Apply:");
      expect(match.applied());
      settle(root);
      auto band = root.services().chain.state().toneBlocks().back()->params.eq.bands[1];
      band.gainDb = -14.0;
      const auto id = root.services().chain.state().toneBlocks().back()->blockId;
      backend.asOneEdit([&] { backend.setBlockEqBand(id, 1, band.toVar()); });
      const float before = match.apart().value_or(0.0f);
      wait(1300);
      expect(!match.applied());
      expect(settle(root));
      expect(match.apart().value_or(0.0f) > before + 0.5f, "the change was not measured");
    });

    beginTest("leaving while it works, or stopping it, leaves nothing behind");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      openLab(root, "Match");
      const auto file = reference(20.0);
      drop(root, file);
      root.showView(StudioView::rig);
      wait(600);
      root.showView(StudioView::lab);
      wait(400);
      auto& match = *root.services().lab.match;
      expect(match.reference().has_value(), "the reference was lost with the view");
      playIn(root, backend, 4.0);
      expect(root.services().studio.workstation().tap.isEnabled());
      root.showView(StudioView::rig);  // in the middle of the recording
      expect(!root.services().studio.workstation().tap.isEnabled());
      expect(match.phrase().empty());
      openLab(root, "Match");
      playIn(root, backend, 4.0);
      clickByHelp(root, "Record:");
      match.cancel();
      expect(!match.busy() && !match.canApply());
      file.deleteFile();
      match.setPart({2.0, 9.0});
      for (int i = 0; i < 40 && match.busy(); ++i) wait(50);
      expect(match.problem().contains("gone"), match.problem());
    });

    beginTest("what is no recording is refused in words");
    run("main-mono", [&](PluginRoot& root, MockBackend&, ScaledHost&) {
      openLab(root, "Match");
      const auto file = juce::File::createTempFile(".wav");
      file.replaceWithText("not audio");
      drop(root, file);
      auto& match = *root.services().lab.match;
      for (int i = 0; i < 40 && match.busy(); ++i) wait(50);
      expect(match.problem().isNotEmpty() && !match.reference());
      file.deleteFile();
    });

    beginTest("a phrase waits for the first note, and silence is no phrase");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      auto& station = root.services().studio.workstation();
      PhraseCapture capture(station);
      juce::String problem;
      Phrase got;
      capture.onProblem = [&](const juce::String& p) { problem = p; };
      capture.onDone = [&](Phrase p) { got = std::move(p); };
      capture.start();
      silence(backend, 1.0);
      wait(80);
      expect(capture.state() == PhraseCapture::State::waiting);
      capture.stop();
      expect(problem.isNotEmpty() && got.empty());
      problem.clear();
      capture.start();
      silence(backend, 1.0);
      wait(80);
      Guitar guitar;
      for (int i = 0; i < 10; ++i) {
        strum(backend, guitar, 0.3);
        wait(40);
      }
      capture.stop();
      expect(problem.isEmpty(), problem);
      expectWithinAbsoluteError(got.seconds(), 3.1, 0.12);  // with a tenth of what came before
      expect(capture.state() == PhraseCapture::State::idle);
    });

    beginTest("the part of a recording moves by keyboard and stays inside it");
    {
      lab::WaveStrip strip("Part");
      juce::Range<double> chosen;
      strip.onPart = [&](juce::Range<double> r, bool) { chosen = r; };
      strip.setWave(std::vector<float>(100, 0.5f), 100.0);
      strip.setPart({10.0, 30.0});
      expect(strip.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
      expect(chosen == juce::Range<double>(11.0, 31.0));
      expect(strip.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0)));
      expect(chosen == juce::Range<double>(11.0, 32.0));
      for (int i = 0; i < 90; ++i) strip.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
      expect(chosen == juce::Range<double>(79.0, 100.0));
      for (int i = 0; i < 40; ++i) strip.keyPressed(juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier, 0));
      expectWithinAbsoluteError(chosen.getLength(), 2.0, 0.001);
    }
  }

  void passportTests(const Run& run) {
    beginTest("a guitar is measured, kept, used, put back and brought back");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      auto& station = root.services().studio.workstation();
      openLab(root, "Passport");
      auto& p = *root.services().lab.passports;
      expect(p.guitars().empty() && p.inHand() == nullptr);
      meet(root, backend, "Old faithful");
      expect(!p.measuring() && p.inHand() != nullptr, p.problem());
      if (p.inHand() == nullptr) return;
      expectEquals(p.inHand()->name, juce::String("Old faithful"));
      expect(p.inHand()->strings.size() >= 5, juce::String(static_cast<int>(p.inHand()->strings.size())) + " strings");
      expect(!station.tap.isEnabled());
      const auto file = backend.labFolder().getChildFile("Guitars.json");
      expect(file.existsAsFile());

      auto* input = backend.parameter("inputLevel");
      const float before = input->getValue();
      const auto settings = p.settings();
      expect(settings && !settings->set);
      clickByHelp(root, "Use:");
      expect(p.settings()->set && p.canPutBack());
      expectWithinAbsoluteError(static_cast<double>(input->getValue()), scales::gainDb().fromDisplay(settings->wanted.inputGainDb), 0.002);
      p.putBack();
      expectWithinAbsoluteError(input->getValue(), before, 0.002f);

      p.rename("Older faithful");
      p.remove();
      expect(p.guitars().empty() && p.lost() == "Older faithful");
      p.bringBack();
      expect(p.guitars().size() == 1 && p.inHand() != nullptr);
      // What a new app finds is what this one left.
      Passports again(root.services());
      expect(again.inHand() != nullptr && again.inHand()->name == "Older faithful");
    });

    beginTest("leaving in the middle of a passport leaves nothing running or written");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      auto& station = root.services().studio.workstation();
      openLab(root, "Passport");
      auto& p = *root.services().lab.passports;
      p.start("");
      play(root, backend, Passports::Stage::silence);
      expect(p.measuring() && station.tap.isEnabled());
      clickByHelp(root, "Scope:");
      expect(!p.measuring() && !station.tap.isEnabled() && p.guitars().empty());
    });

    beginTest("a damaged book of guitars is put aside, never written over");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      const auto file = backend.labFolder().getChildFile("Guitars.json");
      file.getParentDirectory().createDirectory();
      file.replaceWithText("{ half a gui");
      openLab(root, "Passport");
      expect(root.services().lab.passports->problem().contains("put aside"));
      expect(!file.existsAsFile());
      expectEquals(file.getNonexistentSibling().getParentDirectory().getNumberOfChildFiles(juce::File::findFiles, "Guitars*"), 1);
    });
  }

  void blindTests(const Run& run) {
    beginTest("a blind test hides who is who until the end, then uses the winner");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      openLab(root, "Blind");
      auto* start = byHelpPrefix(root, "Start:");
      expect(start != nullptr && !start->isEnabled(), "nothing to play it with yet");
      blind(root, backend);
      auto& test = *root.services().lab.blind;
      expect(test.stage() == BlindTest::Stage::listening, test.problem());
      if (test.stage() != BlindTest::Stage::listening) return;
      expectEquals(test.slots(), 4);
      expect(test.scores().empty());
      // Nothing on the screen gives a name away.
      std::function<bool(juce::Component&)> tells = [&](juce::Component& c) {
        for (auto* child : c.getChildren())
          if (child->isVisible() && (child->getTitle().contains("dB") || tells(*child))) return true;
        return false;
      };
      auto* glass = findByTitle(root, "Sound 1");
      expect(glass != nullptr && !tells(*glass->getParentComponent()));
      for (int round = 0; round < 3; ++round) {
        click(root, *buttonNamed(root, "Sound 2"));
        expectEquals(test.selected(), 1);
        expect(test.isPlaying());
        clickByHelp(root, "This one:");
      }
      expectEquals(test.rounds(), 3);
      clickByHelp(root, "Reveal:");
      expect(test.stage() == BlindTest::Stage::revealed);
      int votes = 0;
      float quietest = 100.0f;
      for (const auto& s : test.scores()) {
        votes += s.votes;
        quietest = std::min(quietest, s.louderDb);
      }
      expectEquals(votes, 3);
      expectWithinAbsoluteError(quietest, 0.0f, 0.001f);
      expect(test.scores().front().votes >= test.scores().back().votes);
      const auto winner = test.scores().front().candidate;
      clickByHelp(root, "Use:");
      expectEquals(root.services().chain.state().activeSnapshot, static_cast<int>(winner));
      clickByHelp(root, "Again:");
      expect(test.stage() == BlindTest::Stage::choosing);
    });

    beginTest("the same sound twice is left out of a blind test, and said so");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      openLab(root, "Blind");
      auto& test = *root.services().lab.blind;
      Phrase phrase;
      Guitar guitar;
      phrase.sampleRate = 48000.0;
      // So soft that no amp drives: every rig is the same but for its level.
      auto audio = std::make_shared<juce::AudioBuffer<float>>(1, 96000);
      for (int i = 0; i < audio->getNumSamples(); ++i) audio->setSample(0, i, 0.003f * guitar.next());
      phrase.peaks = peaksOf(*audio, 200);
      phrase.dry = audio;
      test.setPhrase(phrase);
      test.start();
      for (int i = 0; i < 200 && test.stage() == BlindTest::Stage::preparing; ++i) wait(50);
      expect(test.stage() == BlindTest::Stage::choosing && test.problem().contains("same sound"), test.problem());
      juce::ignoreUnused(backend);
    });

    beginTest("leaving while a blind test is made stops it");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      backend.playAudio(0.01);
      openLab(root, "Blind");
      playIn(root, backend, 6.0);
      clickByHelp(root, "Record:");
      backend.slowRigs(4000);
      clickByHelp(root, "Start:");
      auto& test = *root.services().lab.blind;
      expect(test.stage() == BlindTest::Stage::preparing);
      root.showView(StudioView::rig);
      expect(test.stage() == BlindTest::Stage::choosing);
      wait(500);
      expect(test.stage() == BlindTest::Stage::choosing && !test.isPlaying());
      expect(!test.phrase().empty(), "the phrase went with the view");
    });
  }

  void breedTests(const Run& run) {
    beginTest("the difference between two rigs, setting by setting");
    run("main-pedals", [&](PluginRoot& root, MockBackend&, ScaledHost&) {
      const auto state = root.services().chain.state();
      const auto genes = genesOf(state);
      expect(genes.size() > 10 && changesBetween(genes, genesOf(state)).empty());
      auto other = state;
      auto it = std::find_if(other.chain.begin(), other.chain.end(), [](const ChainItem& b) { return b.isTone() && b.params.inputGain == 0.5; });
      expect(it != other.chain.end());
      if (it == other.chain.end()) return;
      it->params.inputGain = 0.6;
      it->params.enabled = !it->params.enabled;
      const auto changes = changesBetween(genes, genesOf(other));
      expectEquals(static_cast<int>(changes.size()), 2);
      const auto gain = std::find_if(changes.begin(), changes.end(), [](const RigChange& c) { return c.name == "Input"; });
      expect(gain != changes.end() && gain->to.startsWith("+") && gain->owner == it->tone.title);
      expectWithinAbsoluteError(gain->by, 0.1, 0.0001);
    });

    beginTest("variations are bred, heard, kept as a snapshot and left behind");
    run("main-pedals", [&](PluginRoot& root, MockBackend&, ScaledHost&) {
      auto& chain = root.services().chain;
      openLab(root, "Breed");
      const auto own = genesOf(chain.state());
      auto* keep = byHelpPrefix(root, "Keep:");
      expect(keep != nullptr && !keep->isEnabled());
      clickByHelp(root, "Breed four:");
      expectEquals(static_cast<int>(chain.state().variations.size()), 4);
      expect(chain.state().variationHeard == -1);
      click(root, *buttonNamed(root, "Variation 3"));
      expectEquals(chain.state().variationHeard, 2);
      expect(!changesBetween(own, genesOf(chain.state())).empty() && keep->isEnabled());
      // The number keys do the same from anywhere on the bench.
      auto* bench = keep->getParentComponent()->getParentComponent();
      expect(bench->keyPressed(juce::KeyPress('1', {}, '1')));
      expectEquals(chain.state().variationHeard, 0);
      expect(bench->keyPressed(juce::KeyPress('0', {}, '0')));
      expect(chain.state().variationHeard == -1 && changesBetween(own, genesOf(chain.state())).empty());
      bench->keyPressed(juce::KeyPress('2', {}, '2'));
      root.showView(StudioView::rig);
      expect(chain.state().variationHeard == -1 && changesBetween(own, genesOf(chain.state())).empty(), "the rig stayed changed");
      openLab(root, "Breed");
      expect(buttonNamed(root, "Variation 4") != nullptr, "the litter was lost with the view");
    });
  }

  void atlasTests(const Run& run) {
    const auto charted = [&](PluginRoot& root) -> Atlas& {
      openLab(root, "Atlas");
      auto& a = *root.services().lab.atlas;
      for (int i = 0; i < 400 && (a.looking() || a.measuring()); ++i) wait(25);
      return a;
    };
    const auto idOf = [](const Atlas& a, const char* name) {
      for (const auto& place : a.map().places)
        if (a.name(place.id) == name) return place.id;
      return juce::String();
    };

    beginTest("the map holds what is here, and measures each only once");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      auto& a = charted(root);
      expect(a.map().places.size() == 13, juce::String(static_cast<int>(a.map().places.size())));
      expect(a.inRig(a.picked()) == Atlas::InRig::part, "it starts at what is playing");
      expect(backend.labFolder().getChildFile("Captures.json").existsAsFile());
      const auto lead = idOf(a, "Lead");
      a.pick(lead);
      expect(a.near(lead, 4).size() == 4 && a.character(lead).isNotEmpty());
      expect(a.near(lead, 4).front().distance <= a.near(lead, 4).back().distance);
      expect(!a.cabinetsFor(lead, 4).empty() && a.cabinetsFor(idOf(a, "Fuzz"), 4).empty(), "a pedal needs no cabinet");
      // A second app finds them all measured.
      Atlas other(root.services());
      other.attend(nullptr);
      for (int i = 0; i < 100 && other.looking(); ++i) wait(20);
      expect(!other.looking() && other.toMeasure() == 0 && other.map().places.size() == 13);
    });

    beginTest("one from the map is tried, kept, undone, and put back on leaving");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      auto& a = charted(root);
      auto& chain = root.services().chain;
      const auto ampOf = [&] {
        for (const auto* b : chain.state().toneBlocks())
          if (b->tone.gear == "amp") return b->tone.title;
        return juce::String();
      };
      const auto own = ampOf();
      const auto blocks = chain.state().toneBlocks().size();
      a.pick(idOf(a, "Hundred watt stack"));
      clickByHelp(root, "Hear:");
      for (int i = 0; i < 100 && a.inRig(a.picked()) == Atlas::InRig::coming; ++i) wait(20);
      expect(a.inRig(a.picked()) == Atlas::InRig::trying && ampOf() == "Hundred watt stack" && chain.state().toneBlocks().size() == blocks, a.problem());
      clickByHelp(root, "Back:");
      expect(ampOf() == own && a.inRig(a.picked()) == Atlas::InRig::no);

      clickByHelp(root, "Hear:");
      for (int i = 0; i < 100 && a.inRig(a.picked()) == Atlas::InRig::coming; ++i) wait(20);
      clickByHelp(root, "Hear:");  // the same key, now Keep
      expect(a.inRig(a.picked()) == Atlas::InRig::part && ampOf() == "Hundred watt stack" && chain.state().auditionBlock() == nullptr);
      chain.undo();
      expect(ampOf() == own);

      // A cabinet does not take the place of an amp under trial.
      a.hear(idOf(a, "Lead"));
      for (int i = 0; i < 100 && a.inRig(idOf(a, "Lead")) == Atlas::InRig::coming; ++i) wait(20);
      a.setKind(Atlas::Kind::cabinets);
      a.hear(idOf(a, "1 x 10"));
      for (int i = 0; i < 100 && a.inRig(idOf(a, "1 x 10")) == Atlas::InRig::coming; ++i) wait(20);
      expect(ampOf() == own && a.inRig(idOf(a, "1 x 10")) == Atlas::InRig::trying, a.problem());
      root.showView(StudioView::rig);
      expect(chain.state().auditionBlock() == nullptr && ampOf() == own, "the trial outlived the view");
      juce::ignoreUnused(backend);
    });

    beginTest("measuring stops when told and when the view goes, and goes on from there");
    run("main-mono", [&](PluginRoot& root, MockBackend& backend, ScaledHost&) {
      backend.shelf->pauseMs = 80;
      openLab(root, "Atlas");
      auto& a = *root.services().lab.atlas;
      for (int i = 0; i < 200 && a.measured() < 2; ++i) wait(20);
      auto* stop = findByTitle(root, "Stop");
      expect(stop != nullptr);
      if (stop == nullptr) return;
      click(root, *stop);
      const int done = a.measured();
      wait(300);
      expect(a.measured() == done && !a.measuring() && a.toMeasure() > done);
      auto* resume = findByTitle(root, "Go on");
      expect(resume != nullptr);
      if (resume == nullptr) return;
      click(root, *resume);
      expect(a.measuring() || a.measured() > done, "the resume button starts the worker");
      for (int i = 0; i < 15 && a.measured() == done; ++i) wait(20);
      expect(a.measured() > done, "the resumed worker finishes a capture");
      root.showView(StudioView::rig);
      expect(!a.measuring());
      backend.shelf->pauseMs = 0;
      expect(charted(root).map().places.size() == 13);
    });

    beginTest("the map is walked with the arrow keys and a folder can be added and left out");
    run("main-mono", [&](PluginRoot& root, MockBackend&, ScaledHost&) {
      auto& a = charted(root);
      auto* map = findByTitle(root, "The map");
      expect(map != nullptr);
      if (map == nullptr) return;
      const auto xOf = [&](const juce::String& id) {
        for (const auto& p : a.map().places)
          if (p.id == id) return p.x;
        return 0.0f;
      };
      auto leftmost = a.map().places.front();
      for (const auto& p : a.map().places)
        if (p.x < leftmost.x) leftmost = p;
      a.pick(leftmost.id);
      std::set<juce::String> seen{leftmost.id};
      for (int i = 0; i < 12; ++i) {
        const float before = xOf(a.picked());
        map->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
        expect(xOf(a.picked()) >= before);
        seen.insert(a.picked());
      }
      expect(seen.size() > 3, "the right arrow went nowhere");

      const auto folder = juce::File::createTempFile("My cabinets");
      folder.createDirectory();
      folder.getChildFile("Old one.wav").replaceWithText("x");
      a.setKind(Atlas::Kind::cabinets);
      const auto cabinets = a.map().places.size();
      a.addFolder(folder);
      for (int i = 0; i < 200 && (a.looking() || a.measuring()); ++i) wait(20);
      expect(a.map().places.size() == cabinets + 1 && idOf(a, "Old one").isNotEmpty());
      a.removeFolder(folder.getFullPathName());
      for (int i = 0; i < 200 && (a.looking() || a.measuring()); ++i) wait(20);
      expect(a.map().places.size() == cabinets);
      expect(folder.getChildFile("Old one.wav").existsAsFile(), "leaving a folder out is not deleting it");
      folder.deleteRecursively();
    });
  }
};

LabTests labTests;

}  // namespace

}  // namespace t3k::ui::testbed
