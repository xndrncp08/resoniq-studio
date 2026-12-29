// The branch's mode: both chains hear everything, or each hears its band
// (FrequencySplit.h, chain-merge-spec.md).
#include "Processor.h"

bool TONE3000Processor::setBranchMode(const juce::String& mode) {
  const bool split = mode == "split";
  const auto wouldChange = [&] {
    return (split || mode == "full") && branchNeedsMonoInput() && chainBranch.split != split;
  };
  {
    juce::ScopedLock lock(chainMutex);
    if (!wouldChange())
      return false;  // no fade, no history entry
  }

  ChainEditFade editFade(*this);
  juce::ScopedLock lock(chainMutex);
  if (!wouldChange())
    return false;
  pushChainHistory();
  chainBranch.split = split;
  bumpChainRevision();
  return true;
}

bool TONE3000Processor::setBranchCrossover(double hz) {
  juce::ScopedLock lock(chainMutex);
  if (!chainBranch.active || !std::isfinite(hz))
    return false;
  pushChainHistory("branch:crossover");
  chainBranch.crossoverHz = FrequencySplit::sanitize(hz);
  deferredRevisionBump();
  return true;
}
