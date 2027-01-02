// Live performance figures (LoadMeter.h) and output safety (OutputGuard.h).
#include "Processor.h"

namespace {

struct LoadReading {
  explicit LoadReading(const LoadMeter& meter)
      : average(meter.getSmoothedMicros()), peak(meter.getPeakMicros()),
        load(meter.getSmoothedLoad()), peakLoad(meter.getPeakLoad()) {}

  void write(juce::DynamicObject& o) const {
    o.setProperty("smoothedUs", average);
    o.setProperty("peakUs", peak);
    o.setProperty("smoothedPercent", 100.0f * load);
    o.setProperty("peakPercent", 100.0f * peakLoad);
  }
  float average, peak, load, peakLoad;
};

}  // namespace

// Audio thread, end of the chain stage, under chainMutex: every lane has been
// joined, so a block timed on a worker is safe to read here.
void TONE3000Processor::publishBlockLoads(double budgetMicros) noexcept {
  for (auto& l : lanes)
    for (auto& block : l)
      if (block->type != ChainBlockType::INSERT)
        block->load.publish(budgetMicros);
}

juce::var TONE3000Processor::getPerformanceMetrics() const {
  juce::DynamicObject::Ptr root = new juce::DynamicObject();
  root->setProperty("sampleRate", hostSampleRate);
  root->setProperty("bufferSize", maxBlockSize);
  root->setProperty("budgetUs", 1.0e6 * maxBlockSize / hostSampleRate);

  juce::DynamicObject::Ptr callback = new juce::DynamicObject();
  LoadReading(callbackLoad.time).write(*callback);
  callback->setProperty("callbacks", static_cast<juce::int64>(callbackLoad.callbacks.load()));
  callback->setProperty("overBudget", static_cast<juce::int64>(callbackLoad.overBudget.load()));
  root->setProperty("callback", juce::var(callback.get()));

  const int latencySamples = getLatencySamples();
  juce::DynamicObject::Ptr latency = new juce::DynamicObject();
  latency->setProperty("samples", latencySamples);
  latency->setProperty("ms", 1000.0 * latencySamples / hostSampleRate);
  latency->setProperty("resamplerSamples", chainBoundaryLatency);
  latency->setProperty("pitchShiftSamples", latencySamples - chainBoundaryLatency);
  root->setProperty("latency", juce::var(latency.get()));

  juce::DynamicObject::Ptr output = new juce::DynamicObject();
  output->setProperty("runaway", isOutputRunaway());
  output->setProperty("runawayEvents", static_cast<juce::int64>(outputGuard.getRunawayEvents()));
  output->setProperty("nonFiniteEvents", static_cast<juce::int64>(outputGuard.getNonFiniteEvents()));
  root->setProperty("output", juce::var(output.get()));

  // Build the UI payload after releasing the lock shared with the audio thread.
  struct Reading {
    std::string id;
    ChainSide side;
    LoadReading time;
    juce::int64 inputClips, outputClips, faults;
  };
  std::vector<Reading> readings;
  readings.reserve(32);
  {
    juce::ScopedLock lock(chainMutex);
    for (const ChainSide side : kChainSides)
      for (const auto& block : lane(side)) {
        if (block->type == ChainBlockType::INSERT) continue;
        const auto& load = block->load;
        readings.push_back({block->id, side, LoadReading(load.time), load.inputClips.load(),
                            load.outputClips.load(), load.faults.load()});
      }
  }
  juce::Array<juce::var> blocks;
  for (const auto& reading : readings) {
    juce::DynamicObject::Ptr row = new juce::DynamicObject();
    row->setProperty("blockId", juce::String(reading.id));
    row->setProperty("lane", chainSideName(reading.side));
    reading.time.write(*row);
    row->setProperty("inputClips", reading.inputClips);
    row->setProperty("outputClips", reading.outputClips);
    row->setProperty("faults", reading.faults);
    blocks.add(juce::var(row.get()));
  }
  root->setProperty("blocks", blocks);
  return root.get();
}

void TONE3000Processor::resetPerformanceMetrics() {
  {
    juce::ScopedLock lock(chainMutex);
    for (auto& l : lanes)
      for (auto& block : l)
        block->load.reset();
  }
  // Cleared here for a stopped engine, and again by the next callback in case
  // one was mid-update.
  callbackLoad.reset();
  callbackLoad.resetRequested.store(true, std::memory_order_release);
}

// Audio thread (or the worker running this lane), under chainMutex: `block`
// left a non-finite sample in `buffer`. Silencing it here keeps the blocks
// after it clean, so only the one at fault loses its state.
void TONE3000Processor::silenceFaultyBlock(ChainBlock& block, juce::AudioBuffer<float>& buffer) {
  buffer.clear();
  block.resetHistory();
  block.swapWetMuteGain.setCurrentAndTargetValue(0.0f);  // back in over the switch ramp
  block.load.faults.fetch_add(1, std::memory_order_relaxed);
  outputGuard.reportFault();

  // A capture forgets the bad samples within its receptive field, all but a
  // recurrent one. That one goes the way of a capture that throws.
  block.faultySamples += buffer.getNumSamples();
  if (block.type == ChainBlockType::NAM && block.faultySamples > chainSampleRate()) {
    block.loaded = false;
    block.rtProcessingFailed.store(true);
    bumpChainRevision();
  }
}

// Audio thread, the very end of the callback.
void TONE3000Processor::guardOutput(juce::AudioBuffer<float>& buffer) {
  const bool finite = outputGuard.process(buffer.getArrayOfWritePointers(), buffer.getNumChannels(),
                                          buffer.getNumSamples(), rtChainReady);
  if (outputGuard.isSilent()) {
    outputMeterLevelL.store(-60.0f);
    outputMeterLevelR.store(-60.0f);
  }
  if (finite)
    return;

  // Every block checked out, so it is one of the stages after them.
  dcBlocker.reset();
  for (auto& filter : toneFilters)
    filter.resetState();
  spread.forceIdle();
  stereoOffset.forceIdle();
  juce::ScopedTryLock lock(chainMutex);  // held: the next callback tries again
  if (lock.isLocked()) {
    chainOversampler.reset();
    mergeMixerSnapPending = true;
    frequencySplitSnapPending = true;
  }
}

void TONE3000Processor::clearOutputRunaway() {
  {
    juce::ScopedLock lock(chainMutex);
    for (auto& l : lanes)
      for (auto& block : l)
        block->resetHistory();
  }
  outputGuard.clear();
}
