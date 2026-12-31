// A second engine beside the one being played, for reamping: the same amps,
// pedals and cabinets, run from a file as fast as the machine can.
#pragma once

#include <atomic>
#include <memory>

#include "studio/recording/Reamp.h"

class TONE3000Processor;

class LiveRig final : public resoniq::RigRenderer {
public:
  LiveRig();  // message thread, like every engine; the rest runs on any one thread
  ~LiveRig() override;

  // Waits for the rig's captures to load, 30 s at most.
  bool prepare(const juce::var& rig, double sampleRate, int blockSize, juce::String& error) override;
  int latencySamples() const override;
  double tailSeconds() const override;
  void process(juce::AudioBuffer<float>&) override;
  void cancel() override { cancelled = true; }

private:
  std::unique_ptr<TONE3000Processor> engine;
  juce::MidiBuffer noMidi;
  std::atomic<bool> cancelled{false};
};
