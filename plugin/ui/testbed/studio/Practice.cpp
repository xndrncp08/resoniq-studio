// The practice tray: captures and tests, over the real workstation
// (MockBackend::playAudio is its audio device).

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../Drive.h"
#include "../Host.h"
#include "../MockBackend.h"
#include "../Scenarios.h"

namespace t3k::ui::testbed {

namespace {

using namespace drive;
using LoopState = Practice::LoopState;

// A song of its own making: chords that swell and fade, with a beat on them.
juce::File makeSong(const juce::File& file, double seconds = 90.0) {
  constexpr double kRate = 24000.0;
  file.deleteFile();
  std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
  auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(kRate).withNumChannels(1).withBitsPerSample(16));
  juce::AudioBuffer<float> block(1, static_cast<int>(kRate));
  for (int second = 0; second < static_cast<int>(seconds); ++second) {
    const double loud = 0.25 + 0.55 * std::abs(std::sin(second * 0.23)) * (second / 16 % 2 == 0 ? 0.6 : 1.0);
    for (int i = 0; i < block.getNumSamples(); ++i) {
      const double t = i / kRate, beat = std::fmod(t * 2.0, 1.0);
      block.setSample(0, i, static_cast<float>(loud * (0.5 * std::exp(-4.0 * beat) + 0.3) * std::sin(juce::MathConstants<double>::twoPi * 220.0 * t)));
    }
    writer->writeFromAudioSampleBuffer(block, 0, block.getNumSamples());
  }
  return file;
}

juce::File song() {
  static const juce::TemporaryFile folder;
  static const auto file = [] {
    folder.getFile().createDirectory();
    return makeSong(folder.getFile().getChildFile("Slow blues in A.wav"));
  }();
  return file;
}

void openTray(PluginRoot& root) {
  root.services().panels.setOpen(Panels::Id::tray, true);
  wait(260);
}

// As much of the audio as one frame of the interface is apart, so that both see
// the same moments.
void playAlong(MockBackend& backend, double seconds) {
  for (double done = 0.0; done < seconds; done += 0.04) {
    backend.playAudio(0.04);
    wait(34);
  }
}

// Everything in use at once.
void perform(PluginRoot& root, MockBackend& backend) {
  auto& services = root.services();
  auto& practice = services.practice;
  practice.openSong(song());
  openTray(root);
  wait(300);
  auto marked = practice.song();
  marked.loopStart = 32.0;
  marked.loopEnd = 48.0;
  marked.loopOn = true;
  marked.speed = 0.8;
  practice.setSong(marked);
  practice.seekSong(32.0);
  services.studio.workstation().metronome.setOn(true);
  services.studio.workstation().drums.setOn(true);
  practice.setBarQuantise(true);
  services.studio.togglePlay();
  practice.playSong();
  practice.stomp();
  playAlong(backend, 2.1);
  practice.stomp();
  playAlong(backend, 0.4);
  practice.selectLoop(1);
  practice.stomp();
  playAlong(backend, 2.2);
  practice.stomp();
  playAlong(backend, 0.6);
  practice.selectLoop(0);
  playAlong(backend, 0.3);
}

const StudioScenarios scenarios{{
    {"practice", "main-mono", R"({"hints": true})", [](PluginRoot& root, MockBackend& backend) { perform(root, backend); }},
    {"practice-new", "main-mono", R"({"hints": true})", [](PluginRoot& root, MockBackend&) { openTray(root); }},
    {"practice-1920", "main-mono", R"({"width": 1920, "height": 1080})", [](PluginRoot& root, MockBackend& backend) { perform(root, backend); }},
    {"practice-3840", "main-mono", R"({"width": 3840, "height": 1400})", [](PluginRoot& root, MockBackend& backend) { perform(root, backend); }},
    {"practice-narrow", "main-mono", R"({"width": 720, "height": 440})", [](PluginRoot& root, MockBackend& backend) { perform(root, backend); }},
}};

}  // namespace

}  // namespace t3k::ui::testbed
