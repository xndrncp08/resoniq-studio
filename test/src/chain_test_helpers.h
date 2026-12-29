#pragma once
// Chain-level test rig shared by the chain tests (branch, merge, duplicate,
// snapshot migration, ...):
// a processor with state-restore access, block-tree builders with model
// bytes embedded (cache-first loads, no network), and stereo drive/compare
// helpers for asserting on the audible output.

#include "Processor.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <thread>
#include <utility>
#include <vector>

// Tests describe a rig as a bare ChainSnapshot tree (lanes + stereo/branch
// properties). restoreFromTree wraps it in a TONE3000State root and frames it
// exactly like getStateInformation does (T3KB magic + binary ValueTree
// stream), so restoring through it pins the real state format.
struct ChainTestProcessor : TONE3000Processor {
  // `inputMode` is the session-level string the real state carries next to
  // the snapshot ("stereo" / "dual" / "left" / "right"); empty leaves it
  // out, which restores the default (Stereo), as an older project would.
  void restoreFromTree(const juce::ValueTree& snapshot, const juce::String& inputMode = {}) {
    juce::ValueTree state("TONE3000State");
    state.setProperty("schemaVersion", 1, nullptr);
    if (inputMode.isNotEmpty())
      state.setProperty("inputMode", inputMode, nullptr);
    state.appendChild(snapshot.createCopy(), nullptr);

    juce::MemoryBlock data;
    juce::MemoryOutputStream out(data, false);
    out.write("T3KB", 4);
    state.writeToStream(out);
    setStateInformation(data.getData(), static_cast<int>(data.getSize()));
  }
};

// An IR block tree in plugin-state shape, with the IR file's bytes embedded
// as its ModelCache so the background loader never needs the (fake) URL.
// `gear` is the catalog gear tag ("cab", "space", ...); empty = untagged.
inline juce::ValueTree makeIrBlockTree(const juce::String& blockId, int toneId, int modelId,
                                       const char* fileName = "cab-ir-test.wav",
                                       const juce::String& gear = {}) {
  const juce::String toneJson =
      "{\"id\":" + juce::String(toneId) + ",\"title\":\"Test IR\",\"format\":\"ir\"," +
      (gear.isNotEmpty() ? "\"gear\":\"" + gear + "\"," : juce::String()) +
      "\"models\":[{\"id\":" + juce::String(modelId) +
      ",\"name\":\"cab\",\"model_url\":\"https://test.invalid/cab.wav\"}]}";

  juce::ValueTree block("ChainBlock");
  block.setProperty("id", blockId, nullptr);
  block.setProperty("type", "ir", nullptr);
  block.setProperty("enabled", true, nullptr);
  block.setProperty("normalize", true, nullptr);
  block.setProperty("inputGain", 0.5f, nullptr);
  block.setProperty("outputGain", 0.5f, nullptr);
  block.setProperty("mix", 1.0f, nullptr);
  block.setProperty("toneId", toneId, nullptr);
  block.setProperty("toneJson", toneJson, nullptr);
  block.setProperty("activeModelId", modelId, nullptr);

  juce::MemoryBlock bytes;
  EXPECT_TRUE(testFile(fileName).loadFileAsData(bytes));
  juce::ValueTree cached("CachedModel");
  cached.setProperty("modelId", modelId, nullptr);
  cached.setProperty("data", juce::var(bytes), nullptr);
  juce::ValueTree cache("ModelCache");
  cache.appendChild(cached, nullptr);
  block.appendChild(cache, nullptr);
  return block;
}

// A NAM block tree in plugin-state shape, with the amp capture's bytes
// embedded as its ModelCache (same cache-first loading as makeIrBlockTree).
inline juce::ValueTree makeNamBlockTree(const juce::String& blockId, int toneId, int modelId,
                                        const char* fileName = "a2-amp-test.nam") {
  const juce::String toneJson =
      "{\"id\":" + juce::String(toneId) + ",\"title\":\"Test Amp\",\"format\":\"nam\","
      "\"models\":[{\"id\":" + juce::String(modelId) +
      ",\"name\":\"amp\",\"model_url\":\"https://test.invalid/amp.nam\"}]}";

  juce::ValueTree block("ChainBlock");
  block.setProperty("id", blockId, nullptr);
  block.setProperty("type", "nam", nullptr);
  block.setProperty("enabled", true, nullptr);
  block.setProperty("normalize", true, nullptr);
  block.setProperty("inputGain", 0.5f, nullptr);
  block.setProperty("outputGain", 0.5f, nullptr);
  block.setProperty("mix", 1.0f, nullptr);
  block.setProperty("toneId", toneId, nullptr);
  block.setProperty("toneJson", toneJson, nullptr);
  block.setProperty("activeModelId", modelId, nullptr);

  juce::MemoryBlock bytes;
  EXPECT_TRUE(testFile(fileName).loadFileAsData(bytes));
  juce::ValueTree cached("CachedModel");
  cached.setProperty("modelId", modelId, nullptr);
  cached.setProperty("data", juce::var(bytes), nullptr);
  juce::ValueTree cache("ModelCache");
  cache.appendChild(cached, nullptr);
  block.appendChild(cache, nullptr);
  return block;
}

// The { name, data } file entries loadLocalTone takes: one entry per file,
// base64 payload.
inline juce::String base64Of(const juce::File& file) {
  juce::MemoryBlock bytes;
  EXPECT_TRUE(file.loadFileAsData(bytes));
  return juce::Base64::toBase64(bytes.getData(), bytes.getSize());
}

inline juce::var fileEntry(const juce::String& name, const juce::String& base64) {
  juce::DynamicObject::Ptr entry = new juce::DynamicObject();
  entry->setProperty("name", name);
  entry->setProperty("data", base64);
  return juce::var(entry.get());
}

inline juce::var testFileEntry(const char* name) {
  return fileEntry(name, base64Of(testFile(name)));
}

inline juce::var filesOf(const juce::Array<juce::var>& entries) { return juce::var(entries); }

// A { type, freqHz, gainDb, q } band object, the shape setBlockEqBand takes
// from the UI.
inline juce::var eqBandVar(const char* type, double freqHz, double gainDb, double q) {
  juce::DynamicObject::Ptr band = new juce::DynamicObject();
  band->setProperty("type", type);
  band->setProperty("freqHz", freqHz);
  band->setProperty("gainDb", gainDb);
  band->setProperty("q", q);
  return juce::var(band.get());
}

// Seed stereo mode with the given IR blocks per lane (ids only; tones/models
// are synthesized). Restores through the real state path, so lanes come back
// normalized (insert slots padded) and loads are queued cache-first.
inline void seedStereoChains(ChainTestProcessor& proc, const std::vector<juce::String>& leftIds,
                             const std::vector<juce::String>& rightIds) {
  juce::ValueTree state("ChainSnapshot");
  state.setProperty("stereoEnabled", true, nullptr);

  int toneId = 1, modelId = 100;
  juce::ValueTree left("ChainBlocks");
  for (const auto& id : leftIds)
    left.appendChild(makeIrBlockTree(id, toneId++, modelId++), nullptr);
  state.appendChild(left, nullptr);

  juce::ValueTree right("RightChainBlocks");
  for (const auto& id : rightIds)
    right.appendChild(makeIrBlockTree(id, toneId++, modelId++), nullptr);
  state.appendChild(right, nullptr);

  proc.restoreFromTree(state);
}

// A lane of the UI-facing chain state ("chainHead", "chain", "chainRight",
// "chainTail") as block ids, empty slots written "+": {"blk-a", "+"}.
using LaneIds = std::vector<std::string>;
inline LaneIds laneOf(const juce::var& state, const char* key) {
  LaneIds out;
  if (const auto* items = state[key].getArray())
    for (const auto& item : *items)
      out.push_back(item["kind"].toString() == "insert" ? "+"
                                                        : item["blockId"].toString().toStdString());
  return out;
}

// Wait until every tone block in every lane reports loaded AND the chain-edit
// mute has released. Restores hold the mute until their loads settle (plus a
// grace period) on a *wall-clock* waiter; tests pump audio much faster than
// realtime, so without this second condition a test can burn through seconds
// of "audio" while the rig is still (correctly) muted.
inline bool waitForChainLoaded(TONE3000Processor& proc, int timeoutMs = 20000) {
  const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(timeoutMs);
  while (juce::Time::getMillisecondCounter() < deadline) {
    const juce::var state = proc.getChainState(-1);
    bool allLoaded = true;
    for (const auto* lane : {state["chain"].getArray(), state["chainRight"].getArray()}) {
      if (lane == nullptr)
        continue;
      for (const auto& item : *lane)
        if (item["kind"].toString() == "tone" && !static_cast<bool>(item["loaded"]))
          allLoaded = false;
    }
    if (allLoaded && !proc.isChainEditFadeHeld())
      return true;
    juce::Thread::sleep(20);
  }
  return false;
}

// Make isAudioActive() false so the next mutation skips its (bounded) fade
// wait, keeping the tests deterministic and fast.
inline void letAudioGoIdle() { juce::Thread::sleep(200); }

// Drives the processor like a host with distinct audio on the two channels
// (a real stereo source: two takes, or one jack of a stereo pair with the
// other silent); returns both output channels. Inputs must be equal length.
inline std::pair<std::vector<float>, std::vector<float>>
processStereoLR(TONE3000Processor& proc, const std::vector<float>& inL,
                const std::vector<float>& inR, int blockSize = 512) {
  EXPECT_EQ(inL.size(), inR.size());
  const int total = static_cast<int>(std::min(inL.size(), inR.size()));
  std::vector<float> outL(inL.size(), 0.0f), outR(inL.size(), 0.0f);
  juce::AudioBuffer<float> buffer(2, blockSize);
  juce::MidiBuffer midi;
  for (int off = 0; off + blockSize <= total; off += blockSize) {
    buffer.copyFrom(0, 0, inL.data() + off, blockSize);
    buffer.copyFrom(1, 0, inR.data() + off, blockSize);
    proc.processBlock(buffer, midi);
    std::copy(buffer.getReadPointer(0), buffer.getReadPointer(0) + blockSize,
              outL.begin() + off);
    std::copy(buffer.getReadPointer(1), buffer.getReadPointer(1) + blockSize,
              outR.begin() + off);
  }
  return {std::move(outL), std::move(outR)};
}

// Drives the processor like a host with identical audio on both channels;
// returns both output channels.
inline std::pair<std::vector<float>, std::vector<float>>
processStereo(TONE3000Processor& proc, const std::vector<float>& in, int blockSize = 512) {
  return processStereoLR(proc, in, in, blockSize);
}

// Largest |L - R| over the settled region (skips the first second: block
// wet-fades, smoothers and per-channel filter states converging).
inline float settledMaxChannelDiff(const std::vector<float>& l, const std::vector<float>& r,
                                   size_t skip = 48000) {
  float maxDiff = 0.0f;
  for (size_t i = skip; i < l.size(); ++i)
    maxDiff = std::max(maxDiff, std::abs(l[i] - r[i]));
  return maxDiff;
}

// Plays a seamless 250 Hz loop into the processor from a thread of its own,
// faster than realtime, and watches the output for steps: edits under signal
// may dip to silence but must not jump.
struct ClickWatch {
  static constexpr int kBlock = 512;

  explicit ClickWatch(TONE3000Processor& p) : proc(p), pump([this] { run(); }) {
    juce::Thread::sleep(400);  // past the fade-in
    steady = during([] { juce::Thread::sleep(200); });
    EXPECT_GT(steady, 1.0e-5f) << "the rig should be sounding";
  }
  ~ClickWatch() {
    stop.store(true);
    pump.join();
  }

  // Largest sample-to-sample step from the start of `edit` to well after it.
  template <typename Fn>
  float during(Fn&& edit) {
    step.store(0.0f);
    edit();
    juce::Thread::sleep(200);
    return step.load();
  }

  float steady = 0.0f;

private:
  void run() {
    const auto sine = makeSine(93 * kBlock, 250.0, 0.4f);
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    float last[2] = {};
    for (int at = 0; !stop.load(); at = (at + kBlock) % static_cast<int>(sine.size())) {
      for (int ch = 0; ch < 2; ++ch)
        buffer.copyFrom(ch, 0, sine.data() + at, kBlock);
      proc.processBlock(buffer, midi);
      float largest = 0.0f;
      for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < kBlock; ++i) {
          const float x = buffer.getSample(ch, i);
          largest = std::max(largest, std::abs(x - last[ch]));
          last[ch] = x;
        }
      step.store(std::max(step.load(), largest));
      juce::Thread::sleep(1);
    }
  }

  TONE3000Processor& proc;
  std::atomic<bool> stop{false};
  std::atomic<float> step{0.0f};
  std::thread pump;
};
