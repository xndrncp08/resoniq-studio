#include <juce_audio_formats/juce_audio_formats.h>

#include <chrono>
#include <memory>
#include <random>
#include <thread>

#include "PracticeTest.h"
#include "studio/practice/BackingPlayer.h"

using namespace practice_test;
using resoniq::BackingPlayer;
using resoniq::Segment;
using resoniq::Transport;

namespace {
constexpr double kTurn = 6.283185307179586;
using Samples = std::vector<float>;
constexpr int kFaded = 250;  // a little over the 5 ms every start and stop takes

Samples sine(double hz, double rate, double seconds, double level = 0.5) {
  Samples x(static_cast<size_t>(rate * seconds));
  for (size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(level * std::sin(kTurn * std::fmod(static_cast<double>(i) * hz / rate, 1.0)));
  return x;
}
Samples noise(size_t length) {
  std::mt19937 random(7);
  Samples x(length);
  for (auto& v : x) v = static_cast<float>(random() % 20001) / 20000.0f - 0.5f;
  return x;
}
// A drum hit every half second over a held chord, the first after a quarter.
Samples drumsAndChord(double rate, double seconds) {
  auto x = sine(110, rate, seconds, 0.08);
  const auto third = sine(138.6, rate, seconds, 0.08), fifth = sine(164.8, rate, seconds, 0.08);
  std::mt19937 random(3);
  float envelope = 0.0f;
  for (size_t i = 0; i < x.size(); ++i) {
    if ((i + static_cast<size_t>(rate / 4)) % static_cast<size_t>(rate / 2) == 0) envelope = 0.8f;
    envelope *= 1.0f - static_cast<float>(1.0 / (0.02 * rate));
    x[i] += third[i] + fifth[i] + envelope * (static_cast<float>(random() % 20001) / 10000.0f - 1.0f);
  }
  return x;
}

// A sound file that goes away with the test.
struct Song {
  juce::TemporaryFile temp{".wav"};
  explicit Song(const Samples& left, double rate = 48000.0, const Samples* right = nullptr) {
    std::unique_ptr<juce::OutputStream> stream = temp.getFile().createOutputStream();
    using Options = juce::AudioFormatWriterOptions;
    auto writer = juce::WavAudioFormat().createWriterFor(stream, Options{}.withSampleRate(rate).withNumChannels(right ? 2 : 1)
                                                                     .withBitsPerSample(32).withSampleFormat(Options::SampleFormat::floatingPoint));
    const float* channels[2] = {left.data(), right ? right->data() : nullptr};
    writer->writeFromFloatArrays(channels, right ? 2 : 1, static_cast<int>(left.size()));
  }
  juce::File file() const { return temp.getFile(); }
};

struct Rig {
  double rate;
  Transport transport;
  BackingPlayer player;
  bool patient{true};  // gives the worker the time it would have in real life
  explicit Rig(double r = 48000.0) : rate(r) {
    transport.prepare(rate);
    player.prepare(rate, 4096);
    player.setLevel(1.0f);
  }
  void load(const Song& song) {
    const auto result = player.load(song.file());
    ASSERT_TRUE(result.wasOk()) << result.getErrorMessage();
    settle();
  }
  // Time for the worker to take note of a new setting.
  void letWork() {
    run(64);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  // Audio runs, with nothing playing yet, until the new place is ready.
  void settle() {
    for (int i = 0; i < 400; ++i) {
      run(64);
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      if (i > 10 && player.bufferedSeconds() > 1.0) return;
    }
    ADD_FAILURE() << "never became ready";
  }
  Audio run(int total, int block = 512, const std::vector<Event>& events = {}) {
    return host(total, block, events, [&](int n, float* const* out) {
      for (int i = 0; patient && i < 500 && player.bufferedSeconds() < 0.5; ++i) {
        if (player.bufferedSeconds() <= 0.0 && i >= 10) break;  // it waits for this callback to say where
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      transport.process(n, [&](const Segment& s) { player.process(s, out, 2); });
    });
  }
};

double frequency(const Samples& x, size_t from, size_t to, double rate) {
  double first = -1.0, last = 0.0;
  int cycles = -1;
  for (size_t i = from + 1; i < to; ++i)
    if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
      last = static_cast<double>(i) - x[i] / (x[i] - x[i - 1]);
      if (first < 0.0) first = last;
      ++cycles;
    }
  return cycles * rate / (last - first);
}

// Where drum hits begin: the fast movements suddenly get much stronger.
std::vector<double> hits(const Samples& x, double rate) {
  const auto frame = static_cast<size_t>(rate * 0.002);
  std::vector<double> found;
  double past = 1.0e-4;
  for (size_t at = 1; at + frame < x.size(); at += frame) {
    double energy = 0.0;
    for (size_t i = at; i < at + frame; ++i) energy += (x[i] - x[i - 1]) * (x[i] - x[i - 1]);
    const double now = static_cast<double>(at) / rate;
    if (energy > 8.0 * past && energy > 0.05 && (found.empty() || now > found.back() + 0.01)) found.push_back(now);
    past = 0.8 * past + 0.2 * energy + 1.0e-6;
  }
  return found;
}
}  // namespace

TEST(BackingPlayer, PlaysTheFileBitForBitAtEveryBlockSize) {
  const auto left = noise(200000);
  auto right = left;
  std::reverse(right.begin(), right.end());
  const Song song(left, 48000.0, &right);
  for (int block : kBlocks) {
    Rig rig;
    rig.load(song);
    rig.transport.play();
    const auto audio = rig.run(150000, block);
    EXPECT_EQ(audio.heapCalls, 0) << block;
    EXPECT_EQ(rig.player.underruns(), 0) << block;
    EXPECT_TRUE(std::equal(audio.left.begin() + kFaded, audio.left.end(), left.begin() + kFaded)) << block;
    EXPECT_TRUE(std::equal(audio.right.begin() + kFaded, audio.right.end(), right.begin() + kFaded)) << block;
    EXPECT_NEAR(rig.player.positionSeconds(), 150000 / 48000.0, 1.0e-9);
  }
}

TEST(BackingPlayer, StretchedSoundDoesNotDependOnTheBlockSizeEither) {
  const Song song(drumsAndChord(44100, 6), 44100);
  Samples first;
  for (int block : {17, 512, 4096}) {
    Rig rig;
    rig.player.setSpeed(0.8);
    rig.player.setTranspose(-2);
    rig.load(song);
    rig.transport.play();
    const auto audio = rig.run(200000, block);
    EXPECT_EQ(audio.heapCalls, 0);
    if (first.empty()) first = audio.left;
    EXPECT_EQ(audio.left, first) << block;
  }
}

TEST(BackingPlayer, SeeksOffsetsAndRestartsFindTheirPlace) {
  const auto data = noise(480000);
  const Song song(data);
  Rig rig;
  rig.player.setStartOffset(0.5);  // sample 24000 at timeline 0
  rig.load(song);
  rig.transport.play();
  // The transport moves; a stop and a start in the same place lose nothing.
  const auto audio = rig.run(100000, 512, {{30000, [&] { rig.transport.seek(200000); }},
                                           {60000, [&] { rig.transport.stop(); }}, {70000, [&] { rig.transport.play(); }}});
  EXPECT_TRUE(std::equal(audio.left.begin() + kFaded, audio.left.begin() + 30000, data.begin() + 24000 + kFaded));
  const int silent = 20 * 480;  // 200 ms is more than any seek should take here
  EXPECT_TRUE(std::equal(audio.left.begin() + 30000 + silent, audio.left.begin() + 60000, data.begin() + 224000 + silent));
  EXPECT_EQ(peak(audio.left, 60000 + kFaded, 70000), 0.0f);
  EXPECT_TRUE(std::equal(audio.left.begin() + 70000 + kFaded, audio.left.end(), data.begin() + 224000 + 30000 + kFaded));
}

TEST(BackingPlayer, TheTransportsLoopTurnsWithoutAGap) {
  const auto data = noise(480000);
  const Song song(data);
  Rig rig;
  rig.transport.setLoop(20000, 50000);
  rig.player.setTimelineLoop(20000, 50000);
  rig.load(song);
  rig.transport.play();
  const auto audio = rig.run(50000 + 5 * 30000, 512);
  EXPECT_EQ(rig.player.underruns(), 0);
  for (int round = 0; round < 5; ++round) {
    const int start = 50000 + round * 30000;
    EXPECT_TRUE(std::equal(audio.left.begin() + start + kFaded, audio.left.begin() + start + 30000, data.begin() + 20000 + kFaded)) << round;
    EXPECT_GT(peak(audio.left, static_cast<size_t>(start), static_cast<size_t>(start + 240)), 0.3f);
  }
}

TEST(BackingPlayer, ASongLoopRepeatsInBothModes) {
  const auto data = noise(480000);
  const Song song(data);
  for (bool locked : {true, false}) {
    Rig rig;
    rig.player.setLocked(locked);
    rig.player.setLoop(0.25, 0.75);  // 12000 to 36000
    rig.load(song);
    if (locked) rig.transport.play();
    else rig.player.play();
    const auto audio = rig.run(36000 + 4 * 24000, 480);
    for (int round = 0; round < 4; ++round) {
      const int start = 36000 + round * 24000;
      EXPECT_TRUE(std::equal(audio.left.begin() + start + kFaded, audio.left.begin() + start + 24000, data.begin() + 12000 + kFaded)) << locked << round;
    }
    EXPECT_NEAR(rig.player.positionSeconds(), 0.25, 1.0e-6);  // the end is the start
  }
}

TEST(BackingPlayer, ConvertsTheSampleRateCleanly) {
  for (double fileRate : {44100.0, 96000.0}) {
    const Song song(sine(5000, fileRate, 3), fileRate);
    Rig rig;
    rig.load(song);
    rig.transport.play();
    const auto audio = rig.run(96000);
    // Take away the best-fitting 5 kHz: what is left is the converter's error.
    double a = 0.0, b = 0.0, rest = 0.0;
    const int from = 24000, count = 48000;
    for (int i = from; i < from + count; ++i) {
      a += audio.left[static_cast<size_t>(i)] * std::cos(kTurn * i * 5000 / 48000) * 2 / count;
      b += audio.left[static_cast<size_t>(i)] * std::sin(kTurn * i * 5000 / 48000) * 2 / count;
    }
    for (int i = from; i < from + count; ++i)
      rest += std::pow(audio.left[static_cast<size_t>(i)] - a * std::cos(kTurn * i * 5000 / 48000) - b * std::sin(kTurn * i * 5000 / 48000), 2);
    EXPECT_NEAR(std::hypot(a, b), 0.5, 0.001) << fileRate;
    EXPECT_LT(10 * std::log10(rest / count / 0.125), -75.0) << fileRate;
  }
}

TEST(BackingPlayer, RemovesWhatTheDeviceCannotPlay) {
  const Song song(sine(30000, 96000, 2), 96000);  // would fold back to 18 kHz
  Rig rig;
  rig.load(song);
  rig.transport.play();
  EXPECT_LT(peak(rig.run(48000).left, 4800), 0.0005f);
}

TEST(BackingPlayer, SpeedKeepsThePitchAndTransposeKeepsTheSpeed) {
  const Song tone(sine(220, 44100, 12), 44100);
  struct Case { double speed, semitones; };
  for (const auto& c : {Case{0.5, 0}, Case{0.7, 0}, Case{1.3, 0}, Case{1.5, 0}, Case{1, 12}, Case{1, -12}, Case{1, 3}, Case{0.6, -5}}) {
    Rig rig;
    rig.player.setSpeed(c.speed);
    rig.player.setTranspose(c.semitones);
    rig.load(tone);
    rig.transport.play();
    const auto audio = rig.run(48000 * 4);
    const double wanted = 220.0 * std::exp2(c.semitones / 12.0);
    EXPECT_NEAR(1200.0 * std::log2(frequency(audio.left, 4800, audio.left.size(), 48000) / wanted), 0.0, 3.0)  // cents
        << c.speed << " " << c.semitones;
    EXPECT_NEAR(rig.player.positionSeconds(), 4.0 * c.speed, 1.0e-6);
    // A steady tone comes out steady.
    for (size_t at = 4800; at + 960 < audio.left.size(); at += 960) {
      const float most = peak(audio.left, at, at + 960);
      ASSERT_GT(most, 0.46f) << c.speed << " " << c.semitones << " at " << at;
      ASSERT_LT(most, 0.54f) << c.speed << " " << c.semitones << " at " << at;
    }
  }
}

TEST(BackingPlayer, EveryDrumHitPlaysOnceAndInItsPlace) {
  const Song song(drumsAndChord(48000, 16));
  struct Case { double speed, semitones; };
  for (const auto& c : {Case{0.5, 0}, Case{0.6, 0}, Case{0.75, 0}, Case{0.9, 0}, Case{1.2, 0}, Case{1.5, 0}, Case{1, 7}, Case{1, -7}}) {
    Rig rig;
    rig.player.setSpeed(c.speed);
    rig.player.setTranspose(c.semitones);
    rig.load(song);
    rig.transport.play();
    const auto found = hits(rig.run(427200).left, 48000);  // 8.9 s
    ASSERT_EQ(found.size(), static_cast<size_t>(std::ceil((8.9 * c.speed - 0.25) / 0.5))) << c.speed << " " << c.semitones;
    for (size_t n = 0; n < found.size(); ++n)
      EXPECT_NEAR(found[n], (0.25 + 0.5 * static_cast<double>(n)) / c.speed, 0.015) << c.speed << " " << c.semitones << " hit " << n;
  }
}

TEST(BackingPlayer, AHeldChordStaysEven) {
  auto chord = sine(110, 48000, 12, 0.2);
  const auto third = sine(138.6, 48000, 12, 0.2), fifth = sine(164.8, 48000, 12, 0.2);
  for (size_t i = 0; i < chord.size(); ++i) chord[i] += third[i] + fifth[i];
  const Song song(chord);
  for (double speed : {0.5, 0.7, 0.85, 1.25}) {
    Rig rig;
    rig.player.setSpeed(speed);
    rig.load(song);
    rig.transport.play();
    const auto audio = rig.run(48000 * 7);
    for (size_t at = 4800; at + 9600 < audio.left.size(); at += 4800) {  // 200 ms at a time
      double energy = 0.0;
      for (size_t i = at; i < at + 9600; ++i) energy += audio.left[i] * audio.left[i];
      ASSERT_NEAR(10.0 * std::log10(energy / 9600 / 0.06), 0.0, 1.0) << speed << " at " << at;
    }
  }
}

TEST(BackingPlayer, NothingClicks) {
  const Song song(sine(110, 48000, 30));
  for (bool locked : {true, false}) {
    Rig rig;
    rig.player.setLocked(locked);
    rig.load(song);
    const auto play = [&] { locked ? rig.transport.play() : rig.player.play(); };
    const auto stop = [&] { locked ? rig.transport.stop() : rig.player.stop(); };
    play();
    const auto audio = rig.run(300000, 256, {
        {20011, stop}, {25000, play}, {25100, stop}, {25150, play}, {40000, [&] { rig.player.setSpeed(0.7); }},
        {60000, [&] { rig.player.setTranspose(4); }}, {80000, [&] { locked ? rig.transport.seek(400123) : rig.player.seek(7.77); }},
        {100000, [&] { rig.player.setLevel(0.2f); }}, {110000, [&] { rig.player.setLevel(1.0f); }},
        {120000, [&] { rig.player.setLoop(5.0, 5.7003); }}, {200000, [&] { rig.player.setLoop(0, 0); }},
        {220000, [&] { rig.transport.setLoop(200000, 217001); rig.player.setTimelineLoop(200000, 217001); rig.transport.seek(210000); }},
        {280000, [&] { rig.player.unload(); std::this_thread::sleep_for(std::chrono::milliseconds(30)); }}});
    EXPECT_EQ(audio.heapCalls, 0);
    EXPECT_GT(peak(audio.left, 250000, 270000), 0.4f);
    // The tone itself moves by at most 0.0072 a sample, 0.0091 transposed.
    EXPECT_LT(steepest(audio.left), 0.02f) << locked;
    EXPECT_EQ(peak(audio.left, 295000), 0.0f);
  }
}

TEST(BackingPlayer, RunningDryIsSilentCountedAndForgiven) {
  const Song song(sine(110, 44100, 120), 44100);
  Rig rig;
  rig.player.setSpeed(0.6);
  rig.load(song);
  rig.transport.play();
  rig.patient = false;  // a minute of audio, faster than anything could be read
  auto audio = rig.run(48000 * 60, 4096);
  EXPECT_GT(rig.player.underruns(), 0);
  EXPECT_EQ(audio.heapCalls, 0);
  EXPECT_LT(steepest(audio.left), 0.015f);
  rig.patient = true;
  rig.run(48000);
  const int before = rig.player.underruns();
  audio = rig.run(48000);
  EXPECT_EQ(rig.player.underruns(), before);
  EXPECT_GT(peak(audio.left, 0, 4800), 0.4f);
  EXPECT_NEAR(rig.player.positionSeconds(), 62.0 * 0.6, 1.0e-6);
}

TEST(BackingPlayer, FreeModeHasItsOwnTransport) {
  const auto data = noise(96000);
  const Song song(data);
  Rig rig;
  rig.player.setLocked(false);
  rig.load(song);
  EXPECT_EQ(peak(rig.run(10000).left), 0.0f);
  rig.player.play();
  auto audio = rig.run(48000);
  EXPECT_TRUE(rig.player.isPlaying());
  EXPECT_TRUE(std::equal(audio.left.begin() + kFaded, audio.left.end(), data.begin() + kFaded));
  rig.player.stop();
  EXPECT_EQ(peak(rig.run(10000).left, kFaded), 0.0f);
  EXPECT_NEAR(rig.player.positionSeconds(), 1.0, 1.0e-9);
  rig.player.play();
  audio = rig.run(48000 + 5000);  // to the end and beyond
  EXPECT_TRUE(std::equal(audio.left.begin() + kFaded, audio.left.begin() + 48000, data.begin() + 48000 + kFaded));
  EXPECT_FALSE(rig.player.isPlaying());
  rig.player.play();  // from the top
  rig.settle();
  EXPECT_TRUE(rig.player.isPlaying());
  EXPECT_LT(rig.player.positionSeconds(), 1.5);
  rig.player.seek(1.5);
  rig.letWork();
  rig.run(2000);
  EXPECT_NEAR(rig.player.positionSeconds(), 1.5 + 2000 / 48000.0, 0.001);
}

TEST(BackingPlayer, ASettingRightAfterASeekDoesNotUndoIt) {
  const Song song(noise(48000 * 6));
  Rig rig;
  rig.player.setLocked(false);
  rig.load(song);
  // No callback in between: the place it went to is ready, but not taken yet.
  rig.player.seek(4.0);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  rig.player.setLoop(3.5, 5.0);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  rig.settle();
  EXPECT_NEAR(rig.player.positionSeconds(), 4.0, 1e-6);
}

TEST(BackingPlayer, ANewSpeedCarriesOnFromTheSamePlaceWhenFree) {
  const Song song(sine(110, 48000, 30));
  Rig rig;
  rig.player.setLocked(false);
  rig.load(song);
  rig.player.play();
  rig.run(96000);
  rig.player.setSpeed(0.5);
  rig.letWork();
  rig.run(48000);
  EXPECT_NEAR(rig.player.positionSeconds(), 2.5, 0.005);
  // Locked, the timeline alone decides: three seconds in at half speed.
  rig.player.setLocked(true);
  rig.transport.seek(144000);
  rig.settle();
  EXPECT_NEAR(rig.player.positionSeconds(), 1.5, 1.0e-9);
}

TEST(BackingPlayer, ReadsCompressedFiles) {
  for (const char* name : {"tone.mp3", "tone.m4a"}) {
    Rig rig;
    const auto result = rig.player.load(juce::File(STUDIO_TEST_FILES).getSiblingFile("practice").getChildFile(name));
    ASSERT_TRUE(result.wasOk()) << result.getErrorMessage();
    EXPECT_NEAR(rig.player.lengthSeconds(), 2.0, 0.1) << name;
    rig.settle();
    rig.transport.play();
    const auto audio = rig.run(72000);
    EXPECT_NEAR(frequency(audio.left, 9600, 72000, 48000), 440.0, 0.5) << name;
    EXPECT_FALSE(rig.player.readFailed());
  }
}

TEST(BackingPlayer, BadFilesAreReportedAndStaySilent) {
  Rig rig;
  const Song good(sine(110, 48000, 2));
  rig.load(good);
  const juce::TemporaryFile text(".mp3"), empty(".wav"), cut(".wav");
  text.getFile().replaceWithText("This is not music, whatever its name says.");
  empty.getFile().create();
  juce::MemoryBlock bytes;
  good.file().loadFileAsData(bytes);
  cut.getFile().replaceWithData(bytes.getData(), 30);  // ends within the header
  for (const auto& file : {juce::File("/no/such/song.wav"), text.getFile(), empty.getFile(), cut.getFile()}) {
    const auto result = rig.player.load(file);
    EXPECT_TRUE(result.failed()) << file.getFileName();
    EXPECT_TRUE(result.getErrorMessage().isNotEmpty());
    EXPECT_EQ(rig.player.lengthSeconds(), 0.0);
    rig.run(4800);
    rig.transport.play();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_EQ(peak(rig.run(20000).left, 2000), 0.0f);
    rig.transport.stop();
  }
  EXPECT_EQ(rig.player.underruns(), 0);
  // A file that lost its second half plays what is left.
  cut.getFile().replaceWithData(bytes.getData(), bytes.getSize() / 2);
  if (rig.player.load(cut.getFile()).wasOk()) {
    rig.transport.seek(0);
    rig.settle();
    rig.transport.play();
    EXPECT_TRUE(allFinite(rig.run(96000).left));
  }
}

TEST(BackingPlayer, BadSamplesNeverReachTheOutput) {
  auto data = sine(110, 44100, 2);
  for (size_t i = 1000; i < data.size(); i += 997) data[i] = i % 2 ? std::nanf("") : INFINITY;
  const Song song(data, 44100);
  Rig rig;
  rig.player.setSpeed(0.8);
  rig.load(song);
  rig.transport.play();
  const auto audio = rig.run(96000);
  EXPECT_TRUE(allFinite(audio.left));
  EXPECT_LT(peak(audio.left), 10.0f);
  rig.player.setSpeed(std::nan(""));
  rig.player.setTranspose(std::nan(""));
  rig.player.setLoop(std::nan(""), 1.0);
  rig.player.setLevel(std::nanf(""));
  rig.player.seek(std::nan(""));
  EXPECT_TRUE(allFinite(rig.run(48000).left));
}

TEST(BackingPlayer, DrawsTheSong) {
  const auto left = noise(100000), right = sine(110, 44100, 100000 / 44100.0 + 0.01, 0.9);
  const Song song(left, 44100, &right);
  Rig rig;
  rig.load(song);
  for (int i = 0; i < 1000 && rig.player.peaksProgress() < 1.0f; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  const auto peaks = rig.player.peaks();
  ASSERT_EQ(peaks.size(), 227u);  // 100000 / 441, rounded up
  for (size_t p = 0; p < peaks.size(); ++p) {
    float low = 0.0f, high = 0.0f;
    for (size_t i = p * 441; i < std::min<size_t>(100000, (p + 1) * 441); ++i) {
      low = std::min({low, left[i], right[i]});
      high = std::max({high, left[i], right[i]});
    }
    ASSERT_EQ(peaks[p].low, low) << p;
    ASSERT_EQ(peaks[p].high, high) << p;
  }
  rig.player.unload();
  EXPECT_TRUE(rig.player.peaks().empty());
}

TEST(BackingPlayer, SurvivesEverythingAtOnce) {
  const Song one(drumsAndChord(44100, 5), 44100), two(sine(220, 48000, 5));
  Rig rig;
  rig.patient = false;
  rig.load(one);
  rig.transport.play();
  std::atomic<bool> finished{false};
  std::thread hands([&] {
    for (int i = 0; i < 60; ++i) {
      rig.player.setSpeed(0.5 + 0.01 * i);
      rig.player.setLocked(i % 7 < 4);
      rig.player.setTranspose(i % 25 - 12);
      if (i % 3 == 0) rig.player.seek(0.05 * i);
      if (i % 5 == 0) rig.player.play();
      if (i % 11 == 0) EXPECT_TRUE(rig.player.load(i % 2 ? one.file() : two.file()).wasOk());
      if (i % 13 == 0) rig.transport.seek(i * 1000);
      std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    finished = true;
  });
  int heapCalls = 0;
  bool finite = true;
  while (!finished) {
    const auto audio = rig.run(4096, 256);
    heapCalls += audio.heapCalls;
    finite = finite && allFinite(audio.left);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  hands.join();
  EXPECT_EQ(heapCalls, 0);
  EXPECT_TRUE(finite);
  rig.patient = true;
  rig.player.setLocked(true);
  rig.player.setSpeed(1.0);
  rig.transport.seek(0);
  rig.settle();
  EXPECT_GT(peak(rig.run(48000).left), 0.05f);
}
