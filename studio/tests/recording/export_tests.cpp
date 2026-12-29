#include <thread>

#include "TestSession.h"
#include "studio/recording/Exporter.h"
#include "studio/recording/Player.h"
#include "studio/recording/Resampler.h"

using namespace resoniq;

namespace {

// Two tracks, a bus, fades, a crossfade, gains, pans and automation.
struct Song {
  TempFolder temp;
  std::unique_ptr<Session> session = makeSession(temp / "s");
  juce::File audio = session->audioFolder();
  juce::String a, b, bus;
  SessionData d;

  Song() {
    writeAudio(audio.getChildFile("a.wav"), 48000, 2, 60000, [](int c, int i) { return noiseAt(i, c); });
    writeAudio(audio.getChildFile("b.wav"), 48000, 1, 60000, [](int, int i) { return noiseAt(i, 9); });
    a = addTrack(d, TrackKind::guitar, "Lead");
    b = addTrack(d, TrackKind::audio, "Lead");
    bus = addTrack(d, TrackKind::bus, "Bus");
    const auto one = placeFile(d, a, "a.wav", 100, 60000);
    crossfade(d, one, splitClip(d, one, 30011), 700, FadeCurve::equalPower);
    setFades(d, placeFile(d, b, "b.wav", 7000, 40000), {3000, FadeCurve::equalPower}, {900, FadeCurve::linear});
    auto& track = *findTrack(d, a);
    track.levelDb = -3.3;
    track.pan = 0.4;
    track.output = bus;
    setLane(*findTrack(d, b), AutomationLane::kLevel, {{0, -12.0f, false}, {20000, 0.0f, true}, {31000, -6.0f, false}});
    setLane(*findTrack(d, bus), AutomationLane::kPan, {{0, -1.0f, false}, {60000, 1.0f, false}});
    d.masterDb = 1.0;
  }
  juce::File out(const char* name) const { return temp / name; }
};

ExportSettings floats() {
  ExportSettings s;
  s.bits = 32;
  return s;
}

double levelDb(const float* x, int n) {
  double sum = 0.0;
  for (int i = 0; i < n; ++i) sum += static_cast<double>(x[i]) * x[i];
  return 10.0 * std::log10(sum / n + 1e-30);
}

}  // namespace

TEST(Exporter, EqualsPlaybackBitForBit) {
  Song song;
  for (const std::int64_t from : {0, 12345}) {  // the second one starts inside three clips
    auto settings = floats();
    settings.start = from;
    settings.end = 60000;
    ExportReport report;
    const auto file = song.out("mix.wav");
    ASSERT_TRUE(exportMix(song.d, song.audio, settings, file, report).wasOk());
    const auto offline = readAudio(file);
    const int frames = static_cast<int>(settings.end - from);
    ASSERT_EQ(offline.getNumSamples(), frames);
    ASSERT_GT(offline.getRMSLevel(1, 0, frames), 0.1f);

    Transport transport;
    Player player;
    player.prepare(48000, 512);
    ASSERT_TRUE(player.setSession(std::make_shared<const SessionData>(song.d), song.audio).wasOk());
    std::vector<float> l(static_cast<std::size_t>(frames)), r(l.size()), unused(512);
    transport.seek(from);
    for (int i = 0; i < 2000 && !player.isReady(from); ++i) {
      transport.process(1, [&](const Segment& s) { player.process(s, unused.data(), unused.data()); });
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    transport.play();
    for (int at = 0, n; at < frames; at += n) {
      n = std::min(at % 3 == 0 ? 479 : 64, frames - at);  // any mix of block sizes
      transport.process(n, [&](const Segment& s) { player.process(s, l.data() + at + s.offset, r.data() + at + s.offset); });
      while (player.bufferedSamples() < 24000) std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    int wrong = 0;
    for (int i = 0; i < frames; ++i) {
      wrong += !same(l[static_cast<std::size_t>(i)], offline.getSample(0, i));
      wrong += !same(r[static_cast<std::size_t>(i)], offline.getSample(1, i));
    }
    EXPECT_EQ(wrong, 0) << "from " << from;
  }
}

TEST(Exporter, WritesEveryFormatWithinItsPrecision) {
  Song song;
  ExportReport report;
  ASSERT_TRUE(exportMix(song.d, song.audio, floats(), song.out("ref.wav"), report).wasOk());
  const auto reference = readAudio(song.out("ref.wav"));
  using Type = ExportSettings::Type;
  for (const auto [type, name] : {std::pair{Type::wav, "x.wav"}, {Type::aiff, "x.aiff"}, {Type::flac, "x.flac"}}) {
    for (const int bits : {16, 24}) {
      for (const bool dither : {false, true}) {
        ExportSettings s;
        s.type = type;
        s.bits = bits;
        s.dither = dither;
        const auto result = exportMix(song.d, song.audio, s, song.out(name), report);
        ASSERT_TRUE(result.wasOk()) << name << bits << result.getErrorMessage();
        const auto file = readAudio(song.out(name));
        ASSERT_EQ(file.getNumSamples(), reference.getNumSamples());
        float worst = 0.0f;
        for (int i = 0; i < file.getNumSamples(); ++i) {
          const float wanted = reference.getSample(0, i);
          if (std::abs(wanted) < 0.99f) worst = std::max(worst, std::abs(file.getSample(0, i) - wanted));
        }
        // Rounding is off by half a step at most, and the dither by one more.
        EXPECT_LE(worst, (dither ? 1.51f : 0.51f) * std::ldexp(1.0f, 1 - bits) + 1e-7f) << name << bits;
        EXPECT_GT(worst, 0.0f);
      }
    }
  }
  ExportSettings s = floats();
  s.type = Type::aiff;
  s.bits = 24;
  s.end = std::int64_t{1} << 30;
  EXPECT_TRUE(exportMix(song.d, song.audio, s, song.out("long.aiff"), report).getErrorMessage().contains("4 GB"));
  s.end = -1;
  s.bits = 32;
  s.type = Type::flac;
  EXPECT_TRUE(exportMix(song.d, song.audio, s, song.out("no.flac"), report).failed());
}

TEST(Exporter, DitherKeepsWhatRoundingWouldLose) {
  TempFolder temp;
  const auto session = makeSession(temp / "s");
  // A tone a third of a 16-bit step high: rounded, it is gone.
  writeAudio(session->audioFolder().getChildFile("q.wav"), 48000, 1, 48000,
             [](int, int i) { return static_cast<float>(std::sin(i * 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0) / 3.0 / 32768.0); });
  SessionData d;
  placeFile(d, addTrack(d, TrackKind::audio, "T"), "q.wav", 0, 48000);
  const auto toneAt = [&](bool dither) {
    ExportSettings s;
    s.bits = 16;
    s.dither = dither;
    ExportReport report;
    EXPECT_TRUE(exportMix(d, session->audioFolder(), s, temp / "o.wav", report).wasOk());
    const auto file = readAudio(temp / "o.wav");
    double re = 0.0;
    for (int i = 0; i < 48000; ++i) re += static_cast<double>(file.getSample(0, i)) * std::sin(i * 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0);
    return re * 2.0 / 48000.0 * 32768.0;
  };
  EXPECT_EQ(toneAt(false), 0.0);
  EXPECT_NEAR(toneAt(true), 1.0 / 3.0, 0.02);
}

TEST(Exporter, StemsAddUpToTheMix) {
  Song song;
  auto settings = floats();
  ExportReport mix, stems;
  ASSERT_TRUE(exportMix(song.d, song.audio, settings, song.out("mix.wav"), mix).wasOk());
  ASSERT_TRUE(exportStems(song.d, song.audio, settings, song.out("stems"), stems).wasOk());
  ASSERT_EQ(stems.files.size(), 2u);
  EXPECT_EQ(stems.files[0].file.getFileName(), "Lead.wav");
  EXPECT_EQ(stems.files[1].file.getFileName(), "Lead 2.wav");
  auto sum = readAudio(stems.files[0].file);
  const auto second = readAudio(stems.files[1].file), whole = readAudio(song.out("mix.wav"));
  float worst = 0.0f;
  for (int i = 0; i < whole.getNumSamples(); ++i)
    worst = std::max(worst, std::abs(sum.getSample(1, i) + second.getSample(1, i) - whole.getSample(1, i)));
  EXPECT_LT(worst, 1e-6f);
}

TEST(Exporter, NormalisesToThePeak) {
  Song song;
  auto settings = floats();
  settings.normalise = true;
  settings.peakDb = -3.0;
  ExportReport report;
  ASSERT_TRUE(exportMix(song.d, song.audio, settings, song.out("n.wav"), report).wasOk());
  const auto file = readAudio(song.out("n.wav"));
  EXPECT_NEAR(juce::Decibels::gainToDecibels(file.getMagnitude(0, file.getNumSamples())), -3.0f, 0.001f);
  EXPECT_NEAR(report.files[0].peakDb, -3.0f, 0.001f);
}

TEST(Exporter, ReportsProgressAndCancelsCleanly) {
  Song song;
  std::vector<double> seen;
  ExportReport report;
  ExportSettings settings;
  settings.normalise = true;
  ASSERT_TRUE(exportMix(song.d, song.audio, settings, song.out("p.wav"), report, [&](double p) { seen.push_back(p); return true; }).wasOk());
  ASSERT_GT(seen.size(), 10u);
  EXPECT_TRUE(std::is_sorted(seen.begin(), seen.end()));
  EXPECT_DOUBLE_EQ(seen.back(), 1.0);
  const auto before = song.out("p.wav").loadFileAsString().hashCode64();
  const int files = song.temp.path.getNumberOfChildFiles(juce::File::findFiles);
  EXPECT_TRUE(exportMix(song.d, song.audio, settings, song.out("p.wav"), report, [](double p) { return p < 0.7; }).failed());
  EXPECT_TRUE(report.cancelled);
  EXPECT_EQ(song.out("p.wav").loadFileAsString().hashCode64(), before);  // the old file is still there
  EXPECT_EQ(song.temp.path.getNumberOfChildFiles(juce::File::findFiles), files);
}

TEST(Exporter, SaysWhatIsMissingOrCannotBeWritten) {
  Song song;
  ExportReport report;
  song.audio.getChildFile("b.wav").deleteFile();
  EXPECT_TRUE(exportMix(song.d, song.audio, {}, song.out("m.wav"), report).wasOk());
  EXPECT_TRUE(report.problems.joinIntoString(" ").contains("b.wav"));
  const auto locked = song.out("locked");
  locked.createDirectory();
  locked.setReadOnly(true);
  EXPECT_TRUE(exportMix(song.d, song.audio, {}, locked.getChildFile("m.wav"), report).failed());
  locked.setReadOnly(false);
  EXPECT_TRUE(exportMix(SessionData(), song.audio, {}, song.out("e.wav"), report).failed());
}

TEST(Exporter, AFullDiskIsAnErrorAndKeepsTheOldFile) {
  Song song;
  ExportReport report;
  using Type = ExportSettings::Type;
  for (const auto [type, name] : {std::pair{Type::wav, "x.wav"}, {Type::aiff, "x.aiff"}, {Type::flac, "x.flac"}}) {
    ExportSettings s;
    s.type = type;
    const auto target = song.out(name);
    target.replaceWithText("old");
    // Too small by a lot, and by the last few bytes only.
    ASSERT_TRUE(exportMix(song.d, song.audio, s, song.out("whole"), report).wasOk());
    for (const juce::int64 room : {juce::int64{50000}, song.out("whole").getSize() - 10}) {
      const FullDisk disk(static_cast<rlim_t>(room));
      EXPECT_TRUE(exportMix(song.d, song.audio, s, target, report).failed()) << name << room;
      EXPECT_TRUE(report.files.empty());
    }
    EXPECT_EQ(target.loadFileAsString(), "old");
    // Stems made before the one that failed do not stay behind either.
    const FullDisk disk(50000);
    EXPECT_TRUE(exportStems(song.d, song.audio, s, song.out("stems"), report).failed());
    EXPECT_EQ(song.out("stems").getNumberOfChildFiles(juce::File::findFiles), 0);
  }
}

TEST(Exporter, ResamplesTheMix) {
  Song song;
  for (const double rate : {44100.0, 88200.0, 96000.0}) {
    auto settings = floats();
    settings.sampleRate = rate;
    ExportReport report;
    ASSERT_TRUE(exportMix(song.d, song.audio, settings, song.out("r.wav"), report).wasOk());
    EXPECT_EQ(readAudio(song.out("r.wav")).getNumSamples(), static_cast<int>(std::ceil(60100 * rate / 48000.0)));
  }
}

TEST(Resampler, KeepsTonesAndDropsWhatWouldFoldBack) {
  const auto convert = [](double from, double to, double hz, int n) {
    std::vector<float> in(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) in[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * hz * i / from));
    std::vector<std::vector<float>> out(1);
    rec::Resampler r(from, to, 1);
    for (int at = 0; at < n; at += 777) {
      const float* block = in.data() + at;
      r.process(&block, std::min(777, n - at), out);
    }
    r.finish(out);
    EXPECT_EQ(static_cast<long long>(out[0].size()), rec::Resampler::lengthAfter(n, from, to));
    return out[0];
  };
  for (const auto [from, to] : {std::pair{48000.0, 44100.0}, {44100.0, 48000.0}, {96000.0, 44100.0}, {44100.0, 96000.0}, {192000.0, 44100.0}}) {
    for (const double hz : {100.0, 997.0, 15000.0, 19500.0}) {
      auto out = convert(from, to, hz, static_cast<int>(from / 4));
      // Away from the ends it is the same tone at the same time.
      for (std::size_t i = 0; i < out.size(); ++i) out[i] -= static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * hz * static_cast<double>(i) / to));
      EXPECT_LT(levelDb(out.data() + 1000, static_cast<int>(out.size()) - 2000), -100.0) << from << " to " << to << " at " << hz;
    }
  }
  for (const double hz : {22500.0, 30000.0, 44000.0}) {
    const auto out = convert(96000.0, 44100.0, hz, 24000);
    EXPECT_LT(levelDb(out.data() + 1000, static_cast<int>(out.size()) - 2000), -100.0) << hz;
  }
}
