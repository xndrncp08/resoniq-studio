// Live performance figures for the interface (see LoadMeter.h and
// getPerformanceMetrics in Processor.h).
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
