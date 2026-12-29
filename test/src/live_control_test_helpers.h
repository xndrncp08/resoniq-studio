#pragma once
// Shared by the macro, morph and variation tests: a rig of pedals driven by
// its live controls, and measures of how a sound changes while they move.

#include "chain_test_helpers.h"

#include <juce_events/juce_events.h>

#include <cmath>

struct LiveControlTest : ::testing::Test {
  static constexpr int kBlock = 512;

  LiveControlTest() {
    proc.setPlayConfigDetails(2, 2, kFs, kBlock);
    proc.prepareToPlay(kFs, kBlock);
    drive = proc.addFxBlock("overdrive");
    delay = proc.addFxBlock("delay");
  }

  juce::RangedAudioParameter* param(const juce::String& id) const {
    return const_cast<ChainTestProcessor&>(proc).parameters.getParameter(id);
  }
  float knob(const juce::String& id) const { return param(id)->getValue(); }
  double real(const juce::String& id) const { return param(id)->convertFrom0to1(knob(id)); }

  // Sets a host parameter and, like the host, runs a callback.
  void turn(const juce::String& id, float position) {
    param(id)->setValueNotifyingHost(position);
    run();
  }
  void run(int blocks = 1) {
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    for (int i = 0; i < blocks; ++i) {
      buffer.clear();
      proc.processBlock(buffer, midi);
    }
  }

  static juce::var stateOf(const TONE3000Processor& p) { return p.getChainState(-1); }
  juce::var block(const std::string& id) const { return blockOf(proc, id); }
  static juce::var blockOf(const TONE3000Processor& p, const std::string& id) {
    const juce::var state = stateOf(p);
    for (const char* lane : {"chainHead", "chain", "chainRight", "chainTail"})
      if (const auto* items = state[lane].getArray())
        for (const auto& item : *items)
          if (item["blockId"].toString().toStdString() == id)
            return item;
    return {};
  }
  double fx(const std::string& id, const char* name) const { return block(id)["fx"]["values"][name]; }
  double param(const std::string& id, const char* name) const { return block(id)["params"][name]; }
  juce::var band(const std::string& id, int i) const {
    return block(id)["params"]["eq"]["bands"][i];
  }

  static void pump(int ms = 20) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

  ChainTestProcessor proc;
  std::string drive, delay;
};

// The largest second difference of x[from, to): what a step or a corner in
// the waveform stands out in, and a slow sine hardly has.
inline float roughness(const std::vector<float>& x, size_t from, size_t to) {
  float worst = 0.0f;
  for (size_t i = from + 2; i < to; ++i)
    worst = std::max(worst, std::abs(x[i] - 2.0f * x[i - 1] + x[i - 2]));
  return worst;
}

// How much rougher a low sine gets while `id` moves than it is with the
// parameter at rest anywhere it has been: a slow sweep up, then full jumps.
struct Smoothness {
  float sweep, jump;
};
inline Smoothness smoothnessOf(TONE3000Processor& proc, const juce::String& id, int blockSize) {
  proc.setPlayConfigDetails(2, 2, kFs, blockSize);
  proc.prepareToPlay(kFs, blockSize);
  auto* knob = proc.parameters.getParameter(id);
  const int stage = static_cast<int>(kFs) / blockSize * blockSize;
  const auto in = makeSine(stage * 6, 220.0, 0.1f);
  std::vector<float> out;
  juce::AudioBuffer<float> buffer(2, blockSize);
  juce::MidiBuffer midi;
  for (int off = 0; off < stage * 6; off += blockSize) {
    // At 0, up to 1, at 1, down to 0 at once, up to 1 at once, halfway.
    const float positions[] = {0.0f, static_cast<float>(off % stage) / static_cast<float>(stage),
                               1.0f, 0.0f, 1.0f, 0.5f};
    knob->setValueNotifyingHost(positions[off / stage]);
    for (int ch = 0; ch < 2; ++ch)
      buffer.copyFrom(ch, 0, in.data() + off, blockSize);
    proc.processBlock(buffer, midi);
    out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + blockSize);
  }
  const auto at = [&](double seconds) { return static_cast<size_t>(seconds * stage); };
  const float rest = std::max({roughness(out, at(0.75), at(1)), roughness(out, at(2.75), at(3)),
                               roughness(out, at(5.75), at(6))});
  return {roughness(out, at(1), at(2)) / rest, roughness(out, at(3), at(5.5)) / rest};
}
