#include "LiveRig.h"

#include "Processor.h"

namespace {

constexpr juce::uint32 kLongestLoadMs = 30000;

enum class Loading { done, busy, failed };

// Where the rig's captures and cabinets have got to; `who` is the one that failed.
Loading loadingOf(const TONE3000Processor& engine, juce::String& who) {
  if (engine.isChainEditFadeHeld()) return Loading::busy;
  const auto state = engine.getChainState(-1);
  auto all = Loading::done;
  for (const char* lane : {"chainHead", "chain", "chainRight", "chainTail"})
    if (const auto* items = state[lane].getArray())
      for (const auto& item : *items) {
        if (item["kind"].toString() != "tone") continue;
        if (item["loadFailed"]) {
          who = item["tone"]["title"].toString();
          return Loading::failed;
        }
        if (!item["loaded"] || item["modelLoading"] || item["micsBuilding"]) all = Loading::busy;
      }
  return all;
}

}  // namespace

LiveRig::LiveRig() : engine(std::make_unique<TONE3000Processor>()) {
  engine->setNonRealtime(true);
  // The one being played has first call on the cores.
  engine->setMultiCoreEnabled(false, /*persist=*/false);
}

LiveRig::~LiveRig() {
  auto* messages = juce::MessageManager::getInstanceWithoutCreating();
  if (messages == nullptr || messages->isThisTheMessageThread()) return;
  // Its timers run on the message thread, so it has to go there.
  std::shared_ptr<TONE3000Processor> last(std::move(engine));
  juce::MessageManager::callAsync([last] {});
}

bool LiveRig::prepare(const juce::var& rig, double sampleRate, int blockSize, juce::String& error) {
  engine->setPlayConfigDetails(2, 2, sampleRate, blockSize);
  engine->prepareToPlay(sampleRate, blockSize);
  if (const auto r = engine->becomeRig(rig); r.failed()) {
    error = r.getErrorMessage();
    return false;
  }
  const auto deadline = juce::Time::getMillisecondCounter() + kLongestLoadMs;
  for (bool settled = false;;) {
    juce::String who;
    const auto loading = loadingOf(*engine, who);
    if (loading == Loading::failed) {
      error = who + " is not here any more.";
      return false;
    }
    if (loading == Loading::done) {
      if (settled) return true;
      // Once more with the rig in: its oversampling is settled here, which can
      // send a capture back to be loaded, and no fade is left under way.
      engine->prepareToPlay(sampleRate, blockSize);
      settled = true;
      continue;
    }
    if (cancelled) {
      error = "Cancelled.";
      return false;
    }
    if (juce::Time::getMillisecondCounter() > deadline) {
      error = "It took too long to load.";
      return false;
    }
    juce::Thread::sleep(10);
  }
}

int LiveRig::latencySamples() const { return engine->getLatencySamples(); }
double LiveRig::tailSeconds() const { return engine->getTailLengthSeconds(); }

void LiveRig::process(juce::AudioBuffer<float>& block) {
  noMidi.clear();
  engine->processBlock(block, noMidi);
}

juce::var rigAfter(const juce::var& rig, const std::function<bool(TONE3000Processor&)>& change, juce::String& error) {
  TONE3000Processor engine;
  engine.setNonRealtime(true);
  engine.setMultiCoreEnabled(false, /*persist=*/false);
  if (const auto r = engine.becomeRig(rig); r.failed()) {
    error = r.getErrorMessage();
    return {};
  }
  if (!change(engine)) {
    error = "It could not be loaded.";
    return {};
  }
  return engine.captureRig(error);
}
