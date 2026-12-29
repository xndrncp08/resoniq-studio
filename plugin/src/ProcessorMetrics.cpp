// Live performance figures (LoadMeter.h) and output safety (OutputGuard.h).
#include "Processor.h"

namespace {

void addLoad(juce::DynamicObject& o, const LoadMeter& meter) {
  o.setProperty("smoothedUs", meter.getSmoothedMicros());
  o.setProperty("peakUs", meter.getPeakMicros());
  o.setProperty("smoothedPercent", 100.0f * meter.getSmoothedLoad());
  o.setProperty("peakPercent", 100.0f * meter.getPeakLoad());
}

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
  addLoad(*callback, callbackLoad.time);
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

  juce::Array<juce::var> blocks;
  {
    juce::ScopedLock lock(chainMutex);
    for (const ChainSide side : kChainSides)
      for (const auto& block : lane(side)) {
        if (block->type == ChainBlockType::INSERT)
          continue;
        juce::DynamicObject::Ptr row = new juce::DynamicObject();
        row->setProperty("blockId", juce::String(block->id));
        row->setProperty("lane", chainSideName(side));
        addLoad(*row, block->load.time);
        row->setProperty("inputClips", static_cast<juce::int64>(block->load.inputClips.load()));
        row->setProperty("outputClips", static_cast<juce::int64>(block->load.outputClips.load()));
        row->setProperty("faults", static_cast<juce::int64>(block->load.faults.load()));
        blocks.add(juce::var(row.get()));
      }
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
  bassFilter.reset();
  midFilter.reset();
  trebleFilter.reset();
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
